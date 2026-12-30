// The WhatsApp listener, as tests, with another program's name in WhatsApp's place: Windows PowerShell's, which every
// Windows has. The notifications are made here, silent and without a pop-up, and removed again, also after a failure.
// Nothing is shown, opened or brought to the front. Prints counts and times only.
#include "../src/whatsapp.h"
#include <windows.h>
#include <appmodel.h>
#include <psapi.h>
#include <shellapi.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.UI.Notifications.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace {

using namespace winrt::Windows::UI::Notifications;

const wchar_t* const kApp = L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\\WindowsPowerShell\\v1.0\\powershell.exe";
const wchar_t* const kOther = L"{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}\\WindowsPowerShell\\v1.0\\powershell.exe";   // the 32-bit one
const wchar_t* const kGroup = L"island_whatsapp_test";

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    fflush(stdout);
    failures += !ok;
}
std::string num(double v, int places = 0) {
    char text[32];
    snprintf(text, sizeof text, "%.*f", places, v);
    return text;
}
double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// ====================================================================== the notifications the test makes

// heading, text, third: as XML has them
void show(const wchar_t* app, const std::wstring& tag, const std::wstring& heading = L"island test", const std::wstring& text = L"",
          const std::wstring& third = L"") {
    winrt::Windows::Data::Xml::Dom::XmlDocument xml;
    const auto line = [](const std::wstring& of) { return of.empty() ? std::wstring() : L"<text>" + of + L"</text>"; };
    xml.LoadXml(L"<toast><visual><binding template=\"ToastGeneric\"><text>" + heading + L"</text>" + line(text) + line(third) +
                L"</binding></visual><audio silent=\"true\"/></toast>");
    ToastNotification toast(xml);
    toast.SuppressPopup(true);
    toast.Tag(tag);
    toast.Group(kGroup);
    toast.ExpirationTime(winrt::clock::now() + std::chrono::minutes(1));   // should the test be killed
    ToastNotificationManager::CreateToastNotifier(app).Show(toast);
}
void sweep() {
    for (const wchar_t* app : { kApp, kOther })
        try { ToastNotificationManager::History().RemoveGroup(kGroup, app); } catch (const winrt::hresult_error&) {}   // none there
}
struct Sweep {
    Sweep() { sweep(); }
    ~Sweep() { sweep(); }
};

// ====================================================================== the window "in front", made up

// Points this program's imports of a function somewhere else and returns where they pointed before, as claude_test does.
void* redirect(const char* function, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    void* first = nullptr;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++) {
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ||
                strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, function)) continue;
            void* const before = reinterpret_cast<void*>(slot->u1.Function);
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            if (!first) first = before;
        }
    }
    if (!first) check(false, std::string("the part does not ask Windows: ") + function);
    return first;
}

HWND ours;                              // a window of this test that only takes messages: it is never on the screen
std::atomic<bool> appInFront = false;   // the test's answer to "is a window of the app the one in front?"
std::atomic<int> hooks = 0;             // watches on the foreground that the part holds

HWND WINAPI front() { return ours; }
LONG WINAPI familyOf(HANDLE, UINT32* length, PWSTR name) {
    if (!appInFront) return APPMODEL_ERROR_NO_PACKAGE;
    wcscpy_s(name, *length, kApp);
    *length = static_cast<UINT32>(wcslen(kApp)) + 1;
    return ERROR_SUCCESS;
}

// The part's watch is put on an event number that is anyone's, so that the test can say "a window came to the front"
// without telling every other program on this PC so.
constexpr DWORD kCame = 0x01F7;
decltype(&SetWinEventHook) realHook;
decltype(&UnhookWinEvent) realUnhook;
HWINEVENTHOOK WINAPI hook(DWORD from, DWORD to, HMODULE module, WINEVENTPROC proc, DWORD program, DWORD thread, DWORD flags) {
    if (from != EVENT_SYSTEM_FOREGROUND || to != from) check(false, "the part watches something else than the foreground");
    const HWINEVENTHOOK made = realHook(kCame, kCame, module, proc, program, thread, flags);
    hooks += made != nullptr;
    return made;
}
BOOL WINAPI unhook(HWINEVENTHOOK made) {
    --hooks;
    return realUnhook(made);
}
void comesToFront(bool theApps) {
    appInFront = theApps;
    NotifyWinEvent(kCame, ours, OBJID_WINDOW, CHILDID_SELF);
}

std::mutex startedMutex;
std::vector<std::wstring> started;      // what the part asked Windows to start: the asking ends here
BOOL WINAPI start(SHELLEXECUTEINFOW* go) {
    std::lock_guard lock(startedMutex);
    started.push_back(go->lpFile);
    return TRUE;
}
std::vector<std::wstring> wouldStart(int ms) {
    for (const double end = seconds() + ms / 1000.0;; Sleep(5)) {
        std::lock_guard lock(startedMutex);
        if (!started.empty() || seconds() >= end) return started;
    }
}

bool canOpen = false;                   // without the stand-in, open() is not to be called: it would start something

void fake() {
    canOpen = redirect("ShellExecuteExW", reinterpret_cast<void*>(start)) != nullptr;
    ours = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    redirect("GetForegroundWindow", reinterpret_cast<void*>(front));
    redirect("GetPackageFamilyName", reinterpret_cast<void*>(familyOf));
    realHook = reinterpret_cast<decltype(realHook)>(redirect("SetWinEventHook", reinterpret_cast<void*>(hook)));
    realUnhook = reinterpret_cast<decltype(realUnhook)>(redirect("UnhookWinEvent", reinterpret_cast<void*>(unhook)));
}

// ====================================================================== the part under test, watched

struct Watched {
    std::atomic<int> calls = 0;
    std::atomic<double> last = 0;       // when `changed` was last called
    std::unique_ptr<WhatsApp> part;
    explicit Watched(const wchar_t* app = kApp) {
        part = std::make_unique<WhatsApp>([this] { last = seconds(); ++calls; }, app);
        Sleep(700);                     // its first look at what lies there is over
    }
    WhatsApp::News now() const { return part->now(); }
    // true as soon as `wanted` holds, false after `ms`
    template <class F> bool until(F wanted, int ms = 1500) {
        for (const double end = seconds() + ms / 1000.0; seconds() < end; Sleep(2))
            if (wanted(now())) return true;
        return wanted(now());
    }
};

std::string said(const WhatsApp::News& n) { return "arrived " + std::to_string(n.arrived) + (n.unread ? ", unread" : ", read"); }

// This program again, which only makes notifications, so that what it takes to make them stays out of the memory
// measured here. Each is removed as soon as the part has counted it, which is what kSeen says.
const wchar_t* const kSeen = L"Local\\island_whatsapp_test_seen";
void send(int count) {
    const HANDLE seen = OpenEventW(SYNCHRONIZE, FALSE, kSeen);
    for (int i = 0; i < count; ++i) {
        const std::wstring tag = L"m" + std::to_wstring(i);
        show(kApp, tag);
        WaitForSingleObject(seen, 5000);
        ToastNotificationManager::History().Remove(tag, kGroup, kApp);
    }
}
double privateMB() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return counters.PrivateUsage / 1048576.0;
}
double processorMs() {
    FILETIME born, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &born, &ended, &kernel, &user);
    const auto ms = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e4; };
    return ms(kernel) + ms(user);
}

// ====================================================================== the checks

// First, while this program has made no notification yet.
void cost() {
    // the island has asked Windows for its media controls long before this part starts: what that brings is not counted
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get().GetSessions();
    Sleep(1000);
    const HANDLE seen = CreateEventW(nullptr, FALSE, FALSE, kSeen);
    const double before = privateMB();
    Watched w;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --send 30";
    STARTUPINFOW with{ .cb = sizeof with };
    PROCESS_INFORMATION child{};
    const bool sending = CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &with, &child);
    for (unsigned i = 1; sending && i <= 30 && w.until([&](auto n) { return n.arrived >= i; }, 3000); ++i) SetEvent(seen);
    if (sending) {
        if (WaitForSingleObject(child.hProcess, 10000) != WAIT_OBJECT_0) TerminateProcess(child.hProcess, 1);   // our own
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    CloseHandle(seen);
    Sleep(500);
    const double added = privateMB() - before;
    check(w.now().arrived == 30, "30 notifications from another process, one after the other: " + said(w.now()));
    check(added <= 1.5, "private memory added after them: " + num(added, 2) + " MB (1.5 at most)");

    comesToFront(true);   // nothing unread any more: at rest
    w.until([](auto n) { return !n.unread; });
    appInFront = false;
    Sleep(2000);
    const double from = processorMs();
    Sleep(20000);
    const double used = processorMs() - from;
    check(!w.now().unread && used <= 16, "processor time over 20 s at rest: " + num(used) + " ms (nothing measurable)");
}

void arrivals() {
    show(kApp, L"old1");
    show(kApp, L"old2");
    Sleep(300);
    Watched w;
    check(w.now().arrived == 0 && !w.now().unread && w.calls == 0, "two that lay there before the start are no news: " + said(w.now()));
    sweep();
    Sleep(500);

    show(kApp, L"one");
    w.until([](auto n) { return n.arrived == 1; });
    check(w.now().arrived == 1 && w.now().unread && w.calls == 1, "one arrives: " + said(w.now()) + ", changed " + std::to_string(w.calls) + " time(s)");

    int calls = w.calls;
    sweep();   // swept away, as WhatsApp may take its own back
    Sleep(700);
    check(w.now().arrived == 1 && w.now().unread && w.calls == calls, "one that goes away changes nothing: " + said(w.now()));

    for (const wchar_t* tag : { L"a", L"b", L"c" }) show(kApp, tag);
    w.until([](auto n) { return n.arrived == 4; });
    Sleep(400);
    check(w.now().arrived == 4, "three in one go count each: " + said(w.now()) + ", changed " + std::to_string(w.calls - calls) + " time(s)");
    sweep();
    Sleep(500);

    Watched other(kOther);   // shows that the other program's notification did arrive
    calls = w.calls;
    show(kOther, L"other");
    other.until([](auto n) { return n.arrived == 1; });
    Sleep(400);
    check(other.now().arrived == 1 && w.now().arrived == 4 && w.calls == calls,
          "one from another program is not counted: " + said(w.now()) + " (its own listener: " + said(other.now()) + ")");
    sweep();
}

void speed() {
    Watched w;
    std::vector<double> ms;
    for (unsigned i = 1; i <= 7; ++i) {
        const double before = seconds();
        show(kApp, L"s" + std::to_wstring(i));
        ms.push_back(w.until([&](auto n) { return n.arrived == i; }, 3000) ? (w.last - before) * 1000 : 3000);
        sweep();
        Sleep(1500);   // one message at a time: the look that the removal before it asks for is over
    }
    std::sort(ms.begin(), ms.end());
    check(ms.back() < 1000, "from handing over a notification to changed, 7 times: " + num(ms.front()) + " to " + num(ms.back()) + " ms, median " +
                                num(ms[3]) + " (1000 at most)");
}

void opening() {
    if (!canOpen) return;
    {
        Watched w;
        show(kApp, L"o1");
        w.until([](auto n) { return n.unread; });
        const double before = seconds();
        w.part->open();
        const double took = (seconds() - before) * 1000;
        check(!w.now().unread && w.now().arrived == 1 && took < 20, "open(): " + said(w.now()) + " at once, back after " + num(took, 1) + " ms");
        Sleep(300);
        check(hooks == 0 && wouldStart(0).empty(), "and nothing to watch for; a program without a package: nothing to start");
        sweep();
    }
    {   // a package that every Windows has; its start ends in the stand-in above
        Watched w(L"Microsoft.Windows.ShellExperienceHost");
        w.part->open();
        const auto all = wouldStart(2000);
        check(all.size() == 1 && all[0] == L"shell:AppsFolder\\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy!App",
              "open() would start the package's own entry: " + (all.empty() ? std::string("nothing") : winrt::to_string(all[0])));
    }
    {
        { std::lock_guard lock(startedMutex); started.clear(); }
        Watched w(L"Nobody.HasSuchAnApp");
        w.part->open();
        check(wouldStart(500).empty(), "open() for a program that is not installed: nothing is started");
    }
}

void inFront() {
    Watched w;
    check(hooks == 0, "at rest the foreground is not watched: " + std::to_string(hooks) + " watch(es)");
    show(kApp, L"f1");
    w.until([](auto n) { return n.unread; });
    Sleep(100);
    check(hooks == 1, "something unread: the foreground is watched: " + std::to_string(hooks) + " watch(es)");

    int calls = w.calls;
    comesToFront(false);
    Sleep(300);
    check(w.now().unread && w.calls == calls, "another program's window comes to the front: " + said(w.now()));

    const double before = seconds();
    comesToFront(true);
    w.until([](auto n) { return !n.unread; });
    check(!w.now().unread && w.now().arrived == 1 && w.calls == calls + 1,
          "the app's window comes to the front: " + said(w.now()) + " after " + num((w.last - before) * 1000) + " ms");
    Sleep(100);
    check(hooks == 0, "nothing unread: the watch is gone: " + std::to_string(hooks) + " watch(es)");
    sweep();
    Sleep(500);

    calls = w.calls;
    show(kApp, L"f2");   // the app's window is still the one in front
    Sleep(800);
    check(w.now().arrived == 1 && !w.now().unread && w.calls == calls, "one that arrives while the app is in front: " + said(w.now()));
    sweep();
    Sleep(500);
    appInFront = false;
    show(kApp, L"f3");
    w.until([](auto n) { return n.arrived == 2; });
    check(w.now().arrived == 2 && w.now().unread, "and the next one, with another window in front, counts: " + said(w.now()));
    sweep();
}

// Who wrote: the heading of the newest new notification, and nothing else of it. Every name here is made up.
void names() {
    Watched w;
    unsigned sent = 0;
    const auto arrives = [&](const std::wstring& heading, const std::wstring& text = L"") {
        show(kApp, L"n" + std::to_wstring(sent), heading, text);
        ++sent;
        w.until([&](const auto& n) { return n.arrived == sent; });
        check(w.now().arrived == sent, "it is heard of: " + said(w.now()));
        return w.now().who;
    };
    check(arrives(L"Marin Vale", L"the words of the message") == L"Marin Vale", "who wrote: the heading alone");

    // often: about one go in twenty, Windows gives two of them the same time
    int newest = 0;
    for (int go = 0; go < 40; ++go) {
        for (const wchar_t* who : { L"Ada Brook", L"Ben Cole", L"Cora Dunn" }) show(kApp, L"n" + std::to_wstring(sent++), who);
        w.until([&](const auto& n) { return n.arrived == sent; }, 3000);
        newest += w.now().arrived == sent && w.now().who == L"Cora Dunn";
    }
    check(newest == 40, "several in one go: the newest one's, " + std::to_string(newest) + " times of 40");

    // the marks of direction are dropped and a break is a blank; what joins an emoji stays
    check(arrives(L"\x200E\x202AMarin\x202C \x2067Vale\x2069\nGroup \x200F\U0001F469\x200D\U0001F4BB") == L"Marin Vale Group \U0001F469\x200D\U0001F4BB",
          "invisible marks dropped, one line, the emoji whole");
    check(arrives(L"+55 11 90000-0000") == L"+55 11 90000-0000", "a number that is not in the contacts");
    check(arrives(std::wstring(99, L'a') + L"\U0001F600b") == std::wstring(99, L'a'), "100 at most, and no half of a pair");
    check(arrives(std::wstring(200, L'b')) == std::wstring(100, L'b'), "a longer one ends there");
    check(arrives(L"", L"the words of the message").empty(), "an empty heading: no name, and not the text in its place");
    check(arrives(L"Marin Vale") == L"Marin Vale" && arrives(L"\x200E ", L"the words").empty(), "nothing but blanks and marks: no name");

    check(arrives(L"Marin Vale") == L"Marin Vale", "again a name");
    Watched other(kOther);
    show(kOther, L"other", L"Sam Elsewhere");
    other.until([](const auto& n) { return n.arrived == 1; });
    Sleep(400);
    check(w.now().who == L"Marin Vale", "another program's notification changes no name");

    comesToFront(true);
    w.until([](const auto& n) { return !n.unread; });
    check(!w.now().unread && w.now().who.empty(), "the app has been in front: the name is gone");
    show(kApp, L"seen", L"Ada Brook");
    Sleep(800);
    check(w.now().arrived == sent && w.now().who.empty(), "one that arrives while the app is in front leaves none");
    appInFront = false;
    sweep();
    Sleep(500);

    if (!canOpen) return;
    check(arrives(L"Ben Cole") == L"Ben Cole", "and the next one has its name again");
    w.part->open();
    check(!w.now().unread && w.now().who.empty(), "open(): the name is gone at once");
    Sleep(300);
    sweep();
}

// What was written: the text under the heading, and no third. Every word here is made up.
void words() {
    Watched w;
    unsigned sent = 0;
    const auto arrives = [&](const std::wstring& text, const std::wstring& third = L"", const std::wstring& who = L"Marin Vale") {
        show(kApp, L"w" + std::to_wstring(sent), who, text, third);
        ++sent;
        w.until([&](const auto& n) { return n.arrived == sent; });
        return w.now().words;
    };
    check(arrives(L"\x200EI am\ndownstairs \x2764", L"a third line") == L"I am downstairs \x2764",
          "what was written: the second text, one line, and no third");
    check(arrives(std::wstring(499, L'a') + L"\U0001F600b", L"", L"Ada Brook") == std::wstring(499, L'a'), "500 at most, and no half of a pair");
    check(arrives(L"").empty(), "a heading alone: no words");
    check(arrives(L"I am downstairs", L"", L"Ben Cole") == L"I am downstairs", "again words");

    const std::wstring cora = L"Cora Dunn";
    arrives(L"a", L"", cora);
    check(arrives(L"b", L"", cora) == L"a\nb", "two of one writer: both, the oldest first");
    arrives(L"c", L"", cora);
    check(arrives(L"d", L"", cora) == L"b\nc\nd", "after a fourth, the last three");
    check(arrives(L"x", L"", L"Dan Moss") == L"x", "another writer's alone");
    check(arrives(L"e", L"", cora) == L"c\nd\ne", "and the first one's again, with theirs from before");
    for (const wchar_t* text : { L"f", L"g", L"h" }) show(kApp, L"w" + std::to_wstring(sent++), cora, text);
    w.until([&](const auto& n) { return n.arrived == sent; });
    check(w.now().words == L"f\ng\nh" && w.now().who == cora, "three in one go: all three, in their order");
    if (canOpen) {
        w.part->open();
        check(!w.now().unread && w.now().words.empty(), "open(): the words are gone at once");
        check(arrives(L"i", L"", cora) == L"i", "and a new one stands alone");
        Sleep(300);
    }
    sweep();
    Sleep(500);
}

// at every step of a piece of news: not yet said, being gathered, being asked for, counted
void destroyed() {
    const int after[] = { 0, 20, 60, 150, 220, 250, 280, 310, 340, 600 };
    std::atomic<bool> gone[std::size(after)]{};
    std::atomic<int> heard = 0, late = 0;
    double longest = 0;
    for (size_t i = 0; i < std::size(after); ++i) {
        auto part = std::make_unique<WhatsApp>([&, i] { gone[i] ? ++late : ++heard; }, kApp);
        Sleep(400);
        show(kApp, L"d" + std::to_wstring(i));
        Sleep(after[i]);
        const double before = seconds();
        part.reset();
        longest = std::max(longest, seconds() - before);
        gone[i] = true;
        sweep();
        Sleep(100);
    }
    for (int i = 0; i < 20; ++i) WhatsApp([&] { ++late; }, kApp);   // gone before it has looked at all
    Sleep(1000);
    check(late == 0 && heard > 0 && longest < 2, "destroyed in the middle of news at " + std::to_string(std::size(after)) + " moments (" +
                                                     std::to_string(heard) + " heard first) and 20 times at once: changed afterwards " +
                                                     std::to_string(late) + " time(s), the slowest end " + num(longest * 1000) + " ms");
}

// how many of the test's notifications lie in the centre
size_t left() {
    size_t count = 0;
    for (const wchar_t* app : { kApp, kOther })
        try {
            for (const auto& toast : ToastNotificationManager::History().GetHistory(app)) count += toast.Group() == kGroup;
        } catch (const winrt::hresult_error&) {}   // none there
    return count;
}

void nothingLeft() {
    show(kApp, L"last");
    Sleep(300);
    const size_t there = left();    // shows that the count sees them
    sweep();
    Sleep(700);
    check(there == 1 && left() == 0, "of the test's notifications, " + std::to_string(left()) + " left in the centre");
}

}  // namespace

int main(int argc, char** argv) {
    winrt::init_apartment();
    if (argc > 2 && !strcmp(argv[1], "--send")) {
        send(atoi(argv[2]));
        return 0;
    }
    fake();
    try {
        cost();
        const Sweep clean;
        arrivals();
        speed();
        inFront();
        opening();
        names();
        words();
        destroyed();
        nothingLeft();
    } catch (const winrt::hresult_error& e) {
        check(false, "Windows refused the test something: " + winrt::to_string(e.message()));
    }
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
