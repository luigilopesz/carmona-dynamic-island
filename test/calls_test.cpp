// A WhatsApp call that rings (src/calls.*), as tests, against a made-up WhatsApp whose windows lie far outside the desk.
// This program is also the island's helper (--call), the made-up WhatsApp (--standin, run under the name
// calls_standin.exe) and an island that dies (--island). Nothing is shown, no focus, mouse or keys are used, and the
// owner's WhatsApp is not looked into. Exit code 1 on any failure. Everything is in one job (500 MB) that ends with it.
// Run through build_calls.cmd (makepri comes from the build's environment). With an argument, one part only: hears,
// answers, leaves, ringing, breaks, names, again. With --measure: the numbers. joins: the island's own App, made with the
// made-up player on a monitor far outside the desk, in a run of its own. runs: the accepted voice call, in a run of its
// own too. endings: the island's own App as a call leaves its card. minimised: a kept window that was minimised, on a
// desktop of its own that is never shown.
#include "../src/app.h"
#include <windows.h>
#include <initguid.h>   // AutomationId_Property_GUID is to be had from here
#include <appmodel.h>
#include <oleacc.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <uiautomation.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleacc.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "onecore.lib")

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kClass[] = L"island-calls-standin";
constexpr wchar_t kStandin[] = L"calls_standin.exe";
constexpr int kFar = -9000;   // both ways: nothing of the made-up window is ever on a screen
const CallNames kNames{ L"Accept call", L"Decline\u00a0call", L"Open lobby", L"Ignore", L"Unmute microphone" };   // English has the no-break space
constexpr wchar_t kMute[] = L"Mute microphone";
constexpr wchar_t kResources[] = L"WhatsApp.WebView2.LocalizationResources";
enum Ask : WPARAM { Presses, PressedAt, Pressed, PressedWhen, ShownWhen, Asked };

// The made-up monitors, none of them on the desk: one where the made-up window lies, one for the places WhatsApp moves it
// to, and none where it is put off the desk.
MONITORINFO monitor(long left, long right, DWORD flags) {
    return { sizeof(MONITORINFO), { left, -10000, right, -8000 }, { left, -10000, right, -8040 }, flags };
}
std::vector<MONITORINFO> madeScreens() { return { monitor(-10000, -8000, MONITORINFOF_PRIMARY), monitor(0, 2000, 0) }; }
std::vector<MONITORINFO> otherScreens() { return { monitor(-30000, -28000, MONITORINFOF_PRIMARY) }; }   // the first ones unplugged
std::atomic<HWND> fronted = nullptr;   // the window last asked to the front: nothing is really brought there

fs::path self() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return exe;
}

long long ticks() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
double ms(long long from, long long to) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return (to - from) * 1000.0 / f.QuadPart;
}

// ---------------------------------------------------------------- the made-up WhatsApp

struct Made {
    HWND name = nullptr;
    std::vector<HWND> buttons;
    int presses = 0, at = 0, pressed = -1;
    long long when = 0, shown = 0;
    bool closes = false;   // the window goes at a press, as WhatsApp's after Decline
    bool stays = false;    // the window does not go when it is asked to close
    int asked = 0;         // times it was asked to close
};

winrt::com_ptr<IAccPropServices> ids;   // the stand-in's: what gives its controls the AutomationIds WhatsApp's have

void mark(HWND control, const wchar_t* id) {
    ids->SetHwndPropStr(control, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, AutomationId_Property_GUID, id);
}

std::vector<std::wstring> split(const std::wstring& s) {
    std::vector<std::wstring> parts{ L"" };
    for (const wchar_t c : s)
        if (c == L'\t') parts.emplace_back();
        else parts.back() += c;
    return parts;
}

void size(HWND w, int width, int height, bool top) {
    const double s = GetDpiForWindow(w) / 96.0;
    SetWindowPos(w, top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, static_cast<int>(width * s), static_cast<int>(height * s),
                 SWP_NOMOVE | SWP_NOACTIVATE);
}

void buttons(HWND w, Made& m, const std::vector<std::wstring>& names, size_t first) {
    for (const HWND b : m.buttons) DestroyWindow(b);
    m.buttons.clear();
    for (size_t i = first; i < names.size(); ++i)
        m.buttons.push_back(CreateWindowExW(0, L"BUTTON", names[i].c_str(), WS_CHILD | WS_VISIBLE, 10, 40 + 30 * static_cast<int>(i - first), 200, 26,
                                            w, reinterpret_cast<HMENU>(i - first), nullptr, nullptr));
}

void obey(HWND w, Made& m, const std::vector<std::wstring>& c) {
    const auto number = [&](size_t i) { return _wtoi(c[i].c_str()); };
    if (c[0] == L"ring") {   // name, height, buttons: as WhatsApp rings
        SetWindowTextW(m.name, c[1].c_str());
        buttons(w, m, c, 3);
        SetWindowPos(w, nullptr, kFar, kFar, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        size(w, 340, number(2), true);
        m.shown = ticks();
        ShowWindow(w, SW_SHOWNOACTIVATE);
    } else if (c[0] == L"window") size(w, number(1), number(2), number(3) != 0);
    else if (c[0] == L"call") {   // the accepted call: larger, moved back once, and the two buttons of a running one
        size(w, 600, 500, false);
        SetWindowPos(w, nullptr, kFar, kFar, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        buttons(w, m, { c[1], L"End call" }, 0);
        mark(m.buttons[0], L"NewMicMuteButton");
        mark(m.buttons[1], L"NewEndCallButton");
    } else if (c[0] == L"mark") {   // a rating, or the failed call's button
        m.buttons.push_back(CreateWindowExW(0, L"STATIC", L"How was your call?", WS_CHILD | WS_VISIBLE, 10, 200, 200, 24, w, nullptr, nullptr, nullptr));
        mark(m.buttons.back(), c[1].c_str());
    } else if (c[0] == L"stays") m.stays = true;
    else if (c[0] == L"name") SetWindowTextW(m.name, c[1].c_str());
    else if (c[0] == L"buttons") buttons(w, m, c, 1);
    else if (c[0] == L"show") ShowWindow(w, SW_SHOWNOACTIVATE);
    else if (c[0] == L"hide") ShowWindow(w, SW_HIDE);
    else if (c[0] == L"disable") for (const HWND b : m.buttons) EnableWindow(b, FALSE);
    else if (c[0] == L"move") SetWindowPos(w, nullptr, number(1), number(2), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    else if (c[0] == L"closes") m.closes = number(1) != 0;
    else if (c[0] == L"hang") ReplyMessage(1), Sleep(number(1));   // a program that does not answer for a while
    else if (c[0] == L"reset") {
        ShowWindow(w, SW_HIDE);
        SetWindowPos(w, nullptr, kFar, kFar, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        m.presses = 0, m.closes = false, m.stays = false, m.asked = 0;
    }
}

LRESULT CALLBACK made(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    Made* m = reinterpret_cast<Made*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m && message == WM_COPYDATA) {
        obey(w, *m, split(static_cast<const wchar_t*>(reinterpret_cast<COPYDATASTRUCT*>(lp)->lpData)));
        return 1;
    }
    if (m && message == WM_APP)
        return wp == Presses ? m->presses : wp == PressedAt ? m->at : wp == Pressed ? m->pressed : wp == PressedWhen ? m->when
               : wp == Asked ? m->asked : m->shown;
    if (m && message == WM_CLOSE) {
        ++m->asked;
        if (!m->stays) ShowWindow(w, SW_HIDE);
        return 0;
    }
    if (m && message == WM_COMMAND && HIWORD(wp) == BN_CLICKED) {
        RECT r;
        GetWindowRect(w, &r);
        ++m->presses, m->at = r.left, m->pressed = LOWORD(wp), m->when = ticks();
        wchar_t text[64] = L"";
        GetWindowTextW(reinterpret_cast<HWND>(lp), text, 64);
        if (text == std::wstring(kMute) || text == kNames.unmute)   // the microphone's button says which way it goes now
            SetWindowTextW(reinterpret_cast<HWND>(lp), text == kNames.unmute ? kMute : kNames.unmute.c_str());
        if (m->closes) ShowWindow(w, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(w, message, wp, lp);
}

int standin() {
    winrt::init_apartment();
    WNDCLASSW wc{};
    wc.lpfnWndProc = made, wc.hInstance = GetModuleHandleW(nullptr), wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    static Made windows[2];
    ids = winrt::create_instance<IAccPropServices>(CLSID_AccPropServices);
    for (int i = 0; i < 2; ++i) {
        const HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, i ? L"2" : L"1", WS_POPUP, kFar, kFar, 100, 100,
                                       nullptr, nullptr, wc.hInstance, nullptr);
        // who calls, as WhatsApp names it
        windows[i].name = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 10, 10, 300, 24, w, nullptr, nullptr, nullptr);
        mark(windows[i].name, L"ConvoName");
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&windows[i]));
    }
    SetTimer(nullptr, 0, 90000, [](HWND, UINT, UINT_PTR, DWORD) { ExitProcess(0); });
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) TranslateMessage(&m), DispatchMessageW(&m);
    return 0;
}

// ---------------------------------------------------------------- what the tests look and pull with

int failures = 0;
void check(bool ok, const char* what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    failures += !ok;
    fflush(stdout);
}

bool until(const std::function<bool()>& done, DWORD limit = 3000) {
    const ULONGLONG end = GetTickCount64() + limit;
    while (!done()) {
        if (GetTickCount64() > end) return false;
        Sleep(2);
    }
    return true;
}

// A resource file of our own, laid out as WhatsApp's, beside the made-up program: the names are read as from the real one.
void makeNames(const fs::path& folder) {
    const fs::path in = folder / L"pri", out = folder / (std::wstring(kResources) + L".pri"), config = folder / L"priconfig.xml";
    fs::create_directories(in);
    std::ofstream resw(in / L"AppResources.resw", std::ios::binary);
    resw << R"(<?xml version="1.0" encoding="utf-8"?><root>)";
    const auto name = [&](const char* key, const char* value) { resw << "<data name=\"" << key << "\"><value>" << value << "</value></data>"; };
    name("A11yVoipAnswerIncomingCall", "Accept call");
    name("A11yVoipDeclineIncomingCall", "Decline&#160;call");
    name("A11yVoipOpenLobby", "Open lobby");
    name("CallScreenButtonIgnore", "Ignore");
    name("A11yVoipUnmuteMicrophone", "Unmute microphone");
    resw << "</root>";
    resw.close();
    std::ofstream(config) << R"(<?xml version="1.0" encoding="UTF-8"?><resources targetOsVersion="10.0.0" majorVersion="1"><index root="\" startIndexAt="\">)"
                             R"(<default><qualifier name="Language" value="en-US"/></default>)"
                             R"(<indexer-config type="folder" foldernameAsQualifier="true" filenameAsQualifier="true" qualifierDelimiter="."/>)"
                             R"(<indexer-config type="resw" convertDotsToSlashes="true" initialPath="WhatsApp.WebView2.LocalizationResources"/>)"
                             R"(</index></resources>)";
    std::wstring line = L"cmd /c makepri new /o /pr \"" + in.wstring() + L"\" /cf \"" + config.wstring() + L"\" /of \"" + out.wstring() +
                        L"\" /in " + kResources + L" >nul";
    STARTUPINFOW s{ .cb = sizeof s };
    PROCESS_INFORMATION p{};
    DWORD code = 1;
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p)) {
        WaitForSingleObject(p.hProcess, 20000);
        GetExitCodeProcess(p.hProcess, &code);
        CloseHandle(p.hThread), CloseHandle(p.hProcess);
    }
    check(code == 0 && fs::exists(out), "the made-up resource file is there (makepri, from the build's environment)");
}

struct Fake {   // one window of the made-up WhatsApp
    HWND w = nullptr;
    void tell(const std::wstring& command) const {
        COPYDATASTRUCT d{ 0, static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)), const_cast<wchar_t*>(command.c_str()) };
        SendMessageW(w, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&d));
    }
    long long ask(Ask what) const { return SendMessageW(w, WM_APP, what, 0); }
    RECT rect() const {
        RECT r{};
        GetWindowRect(w, &r);
        return r;
    }
    bool at(int x, int y = kFar) const { return rect().left == x && rect().top == y; }
    bool home() const { return at(kFar); }
    bool away() const { return rect().left != kFar && rect().right <= GetSystemMetrics(SM_XVIRTUALSCREEN); }
};

// rings as a voice or video call does: the buttons are devices (0), accept (1), decline (2)
std::wstring ringing(const std::wstring& name, int height = 360) {
    return L"ring\t" + name + L"\t" + std::to_wstring(height) + L"\tDevice settings\t" + kNames.answer + L"\t" + kNames.decline;
}
// as a group call does: open the lobby (0), ignore (1)
std::wstring ringingGroup(const std::wstring& name) { return L"ring\t" + name + L"\t360\t" + kNames.open + L"\t" + kNames.ignore; }

struct Child {   // killed with this object
    PROCESS_INFORMATION p{};
    Child(const fs::path& exe, const std::wstring& args) {
        std::wstring line = L"\"" + exe.wstring() + L"\" " + args;
        STARTUPINFOW s{ .cb = sizeof s };
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p))
            check(false, "the test could not start a program");
    }
    ~Child() {
        TerminateProcess(p.hProcess, 9);
        WaitForSingleObject(p.hProcess, 5000);
        CloseHandle(p.hThread), CloseHandle(p.hProcess);
    }
};

Fake window(const wchar_t* title) {
    Fake f;
    until([&] { return (f.w = FindWindowW(kClass, title)) != nullptr; });
    return f;
}

// ---------------------------------------------------------------- the checks

struct Island {   // Calls as the island holds it
    std::atomic<int> changes = 0;
    std::atomic<long long> changedAt = 0;
    Calls calls;
    explicit Island(DWORD longest = 180000) : calls([this] { changedAt = ticks(), ++changes; }, kStandin, longest) {
        Sleep(200);   // its first look for the program, after which it hears
    }
    bool rings(DWORD limit = 3000) const { return until([&] { return calls.now().id != 0; }, limit); }
    bool quiet(DWORD limit = 3000) const { return until([&] { return calls.now().id == 0; }, limit); }
};

void hears(const Fake& one) {
    Island island;
    one.tell(ringing(L"Maria Jos\u00e9"));
    check(island.rings(), "a voice call rings: the island knows it");
    Call c = island.calls.now();
    check(c.id == 1 && c.app == CallApp::WhatsApp && c.kind == CallKind::Voice && c.name == L"Maria Jos\u00e9", "... number 1, voice, by the caller's name");
    check(one.away(), "... and its window is off the desk");
    one.tell(L"hide");
    check(island.quiet(250), "the window goes: the call goes at once");
    check(one.home(), "... and the window is where it was");

    one.tell(ringing(L"Rui", 460));
    check(island.rings() && island.calls.now().kind == CallKind::Video && island.calls.now().id == 2, "the taller window is a video call, number 2");
    one.tell(L"hide");
    island.quiet();
    one.tell(ringingGroup(L"Fam\u00edlia"));
    c = island.rings() ? island.calls.now() : Call{};
    check(c.kind == CallKind::Group && c.name == L"Fam\u00edlia", "open lobby and ignore: a group call, by the group's name");
    one.tell(L"reset");
}

// the helpers a process has started and that still run
std::vector<DWORD> helpers(DWORD of = GetCurrentProcessId()) {
    std::vector<DWORD> found;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W p{ .dwSize = sizeof p };
    for (BOOL more = Process32FirstW(all, &p); more; more = Process32NextW(all, &p))
        if (p.th32ParentProcessID == of && self().filename() == p.szExeFile) found.push_back(p.th32ProcessID);
    CloseHandle(all);
    return found;
}

void killHelpers() {
    for (const DWORD pid : helpers()) {
        const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        TerminateProcess(h, 9);
        CloseHandle(h);
    }
}

void answers(const Fake& one) {
    Island island;
    const auto ring = [&](const std::wstring& how) {
        one.tell(L"reset");
        island.quiet();
        until([] { return helpers().empty(); });
        one.tell(how);
        return island.rings() ? island.calls.now().id : 0;
    };

    unsigned id = ring(ringing(L"Ana", 460));
    island.calls.press(id + 1, CallDo::Accept);
    Sleep(200);
    check(id && one.ask(Presses) == 0 && island.calls.now().id == id && one.away(), "an answer to another number does nothing");
    island.calls.press(id, CallDo::Accept);
    check(island.calls.now().id == 0, "accept of a video call: the card goes at once");
    check(until([&] { return one.ask(Presses) == 1; }), "... the button is pressed");
    check(one.ask(Pressed) == 1 && one.ask(PressedAt) == kFar, "... accept, with the window back in its place before the press");
    island.calls.press(id, CallDo::Accept);
    island.calls.press(id, CallDo::Decline);
    Sleep(500);
    check(one.ask(Presses) == 1 && one.home(), "... once, and the window stays where it was");
    check(helpers().empty(), "... and the helper has ended");

    ring(ringing(L"Ana"));
    one.tell(L"closes\t1");
    island.calls.press(island.calls.now().id, CallDo::Decline);
    check(until([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 2 && one.ask(PressedAt) != kFar,
          "decline is pressed while the window is still off the desk");
    check(island.calls.now().id == 0 && until([&] { return one.home() && !IsWindowVisible(one.w); }),
          "... and the window WhatsApp closes ends where it was");

    island.calls.press(ring(ringing(L"Ana")), CallDo::Decline);
    until([&] { return one.ask(Presses) == 1; });
    Sleep(300);
    check(one.away(), "a window that does not close at once after decline stays away");
    check(until([&] { return one.home(); }, 2500), "... and comes back if it does not close");

    island.calls.press(ring(ringingGroup(L"Casa")), CallDo::Accept);
    check(until([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 0, "a group call's accept opens the lobby");
    island.calls.press(ring(ringingGroup(L"Casa")), CallDo::Decline);
    check(until([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 1, "... and its decline ignores it");

    id = ring(ringing(L"Ana"));
    one.tell(L"name\tBeto");
    island.calls.press(id, CallDo::Accept);
    Sleep(600);
    check(id && one.ask(Presses) == 0 && one.home(), "a window that by now shows another caller is not pressed, and is back");
    id = ring(ringing(L"Ana"));
    one.tell(L"buttons");
    island.calls.press(id, CallDo::Accept);
    Sleep(600);
    check(id && one.ask(Presses) == 0 && one.home(), "buttons that are no more are not pressed");

    // The caller's name may come after the call is announced, or take a bare number's place: it is the same caller.
    const auto renamed = [&](const wchar_t* was, const wchar_t* is) {
        const unsigned rang = ring(ringing(was));
        one.tell(std::wstring(L"name\t") + is);
        island.calls.press(rang, CallDo::Accept);
        return rang && until([&] { return one.ask(Presses) == 1; }, 600);
    };
    check(renamed(L"", L"Ana"), "a name that comes after the call was announced: the click still presses");
    check(renamed(L"+44 20 7946 0958", L"Ana"), "... and so does a contact's name that takes a number's place");
    check(renamed(L"", L"+44 20 7946 0958"), "... and a number that comes late");
    check(!renamed(L"+44 20 7946 0958", L"+44 20 7946 0000") && one.home(), "another number is another caller: not pressed, and is back");

    const unsigned rang = ring(ringing(L""));
    one.tell(L"name\tAna");
    check(rang && until([&] { const Call c = island.calls.now(); return c.id == rang && c.name == L"Ana"; }, 900),
          "a name that comes after the call was announced is told to the island when it comes");
    one.tell(L"reset");
}

// what one window of another kind is to the island
void leaves(const Fake& one) {
    Island island;
    const auto set = [&](const std::wstring& size, const std::wstring& buttons) {
        one.tell(L"reset");
        until([] { return helpers().empty(); });
        one.tell(L"window\t" + size);
        one.tell(L"buttons\t" + buttons);
    };
    const auto kept = [&] { return !until([&] { return !one.home(); }, 600); };
    const std::wstring both = kNames.answer + L"\t" + kNames.decline;

    // of the ringing size and kind, but with other buttons: taken off the desk, looked into and put back
    const auto back = [&](const std::wstring& buttons, const char* what) {
        set(L"340\t360\t1", buttons);
        const long long shown = ticks();
        one.tell(L"show");
        const bool went = until([&] { return one.away(); }, 500), came = until([&] { return one.home(); }, 1800);
        check(went && came && ms(shown, ticks()) < 1700 && island.calls.now().id == 0, what);
    };
    back(L"Device settings", "no accept and no decline: the window is back within 1.5 s and nothing rings");
    back(kNames.answer, "only an accept: back");
    back(kNames.answer + L"\t" + both, "two accepts: back");
    back(kNames.answer + L"\tDecline call", "a decline with another kind of space: back");
    back(kNames.answer + L"\t" + kNames.ignore, "a call's accept with a group's ignore: back");
    check(island.changes == 0, "... and the island was told of none of them");

    set(L"900\t360\t1", both);
    one.tell(L"show");
    check(kept(), "a window of another width is left where it is");
    set(L"340\t700\t1", both);
    one.tell(L"show");
    check(kept(), "a window of another height is left where it is");
    set(L"340\t360\t0", both);
    one.tell(L"show");
    check(kept(), "a window that does not lie over the others is left where it is");
    set(L"900\t700\t1", both);
    one.tell(L"show");
    Sleep(2100);
    one.tell(L"window\t340\t360\t1");
    check(kept(), "a window long shown that takes the ringing size is left where it is");
    set(L"200\t100\t1", both);
    one.tell(L"show");
    Sleep(200);
    one.tell(L"window\t340\t360\t1");
    check(island.rings(), "a window that takes the ringing size a moment after showing rings");

    one.tell(L"reset");
    island.quiet();
    until([] { return helpers().empty(); });
    one.tell(ringing(L"Ana"));
    one.tell(L"hang\t4000");   // before the helper has read it
    check(until([] { return helpers().empty(); }, 2500) && island.calls.now().id == 0,
          "a program that does not answer: the helper is given up after 1.5 s");
    check(until([&] { return one.home(); }, 4000), "... and its window is back once it answers");
    one.tell(L"reset");
    std::optional<Island> quitting(std::in_place);
    one.tell(ringing(L"Ana"));
    one.tell(L"hang\t3000");
    Sleep(300);
    const long long asked = ticks();
    quitting.reset();
    check(ms(asked, ticks()) < 1000, "... nor does it hold the island up when it goes");
    check(until([&] { return one.home(); }, 4000), "... which still gives it back");
    one.tell(L"reset");
}

// what happens to a call while it rings
void whileRinging(const Fake& one, const Fake& two) {
    Island island;
    const auto ring = [&](const Fake& f, const std::wstring& how) {
        f.tell(how);
        return island.rings() ? island.calls.now().id : 0;
    };
    const auto clear = [&] {
        one.tell(L"reset"), two.tell(L"reset");
        island.quiet();
        until([] { return helpers().empty(); });
    };

    clear();
    ring(one, ringing(L"Ana"));
    one.tell(L"buttons");
    check(island.quiet(900) && until([&] { return one.home(); }, 900), "its buttons go: it stopped ringing, and the window is back");
    check(until([] { return helpers().empty(); }), "... and the helper has ended");

    clear();
    ring(one, ringing(L"Ana"));
    one.tell(L"disable");
    check(island.quiet(900) && until([&] { return one.home(); }, 900), "buttons that are switched off are none: it stopped ringing");

    // moved on the desk by its sides, far above it: a place of WhatsApp's own, and still nothing to be seen
    clear();
    ring(one, ringing(L"Ana"));
    const RECT off = one.rect();
    bool away = true;
    for (int i = 1; i <= 5; ++i) {
        one.tell(L"move\t" + std::to_wstring(100 * i) + L"\t-9000");
        away = away && until([&] { return one.at(off.left); }, 500);
    }
    check(away && island.calls.now().id != 0, "WhatsApp moves it while it rings: moved away again, five times");
    one.tell(L"move\t600\t-9000");
    Sleep(300);
    check(one.at(600), "... and the sixth time it is left");
    one.tell(L"buttons");
    island.quiet(900);
    check(until([&] { return one.at(600); }, 900), "... and afterwards it is where WhatsApp last put it");

    clear();
    const unsigned first = ring(one, ringing(L"Ana"));
    two.tell(ringing(L"Beto", 460));
    Sleep(400);
    check(first && island.calls.now().id == first && island.calls.now().name == L"Ana" && two.home(),
          "a second call while one rings: the first stays, and the other window is left");
    one.tell(L"hide");
    check(until([&] { return island.calls.now().name == L"Beto"; }) && island.calls.now().id == first + 1 && two.away(),
          "... when the first is over the second shows");
    clear();
    ring(one, ringing(L"Ana"));
    two.tell(ringing(L"Beto"));
    Sleep(100);
    two.tell(L"hide");
    one.tell(L"hide");
    island.quiet();
    check(!island.rings(400) && two.home(), "... unless it has stopped by then");

    clear();
    island.calls.press(ring(one, ringing(L"Ana", 460)), CallDo::Accept);
    until([] { return helpers().empty(); });
    one.tell(L"hide");
    check(ring(one, ringing(L"Ana")) != 0, "the same window rings again after it was gone");
    clear();
}

void gives() {   // a helper does not stay for ever: 3 minutes, here 1.2 s
    const Fake one = window(L"1");
    Island island(1200);
    one.tell(ringing(L"Ana"));
    check(island.rings() && island.quiet(2500) && until([&] { return one.home(); }) && until([] { return helpers().empty(); }),
          "a helper stays with a call no longer than it may: the window is back and the card goes");
    one.tell(L"reset");
}

// whether the window lies in the middle of the main one's work area, of made-up monitors
bool middle(const Fake& f, const std::vector<MONITORINFO>& screens) {
    const RECT r = f.rect(), work = screens[0].rcWork;
    return std::abs(r.left + r.right - work.left - work.right) <= 1 && std::abs(r.top + r.bottom - work.top - work.bottom) <= 1;
}

// The accepted voice call stays in the island
void runs(const Fake& one, const Fake& two) {
    Island island(1200);   // a helper gives a ringing up after 1.2 s here, a running call never
    const auto call = [&] { return island.calls.now(); };
    const auto press = [&](CallDo what) { island.calls.press(call().id, what); };
    const auto stage = [&](CallStage s, DWORD limit = 3000) { return until([&] { return call().id && call().stage == s; }, limit); };
    const auto none = [&](DWORD limit) { return until([&] { return call().id == 0; }, limit); };
    const auto back = [&](DWORD limit) { return until([&] { return one.home(); }, limit); };
    const auto move = [&](int x) { one.tell(L"move\t" + std::to_wstring(x) + L"\t-9000"); };
    const auto ring = [&] {
        one.tell(L"reset"), two.tell(L"reset");
        island.quiet();
        until([] { return helpers().empty(); });
        fronted = nullptr;
        one.tell(ringing(L"Ana"));
        return island.rings() ? call().id : 0;
    };
    const auto accept = [&](unsigned id) {
        island.calls.press(id, CallDo::Accept);
        return id && until([&] { return one.ask(Presses) == 1; }) ? id : 0;
    };
    // accepted, and WhatsApp's window has become the running call's
    const auto running = [&] {
        const unsigned id = accept(ring());
        one.tell(std::wstring(L"call\t") + kMute);
        return id && stage(CallStage::Runs) ? id : 0;
    };

    unsigned id = accept(ring());
    check(id && call().id == id && call().stage == CallStage::Connects && one.ask(PressedAt) != kFar && one.away(),
          "a voice call accepted: the same call goes on, connecting, its window never back on the desk");
    const double pressed = seconds();
    one.tell(std::wstring(L"call\t") + kMute);
    check(stage(CallStage::Runs) && call().since >= pressed && call().since <= seconds() && !call().muted,
          "the hang-up button comes: the call runs, from now");
    check(until([&] { return one.away() && one.rect().right - one.rect().left >= 600; }, 500), "... WhatsApp makes it larger and moves it back: away again");
    one.tell(L"window\t1400\t700\t0");
    check(until([&] { return one.away(); }, 500), "... and grown wider than the room it was left, further away");
    Sleep(1500);
    check(stage(CallStage::Runs, 0) && one.away() && helpers().size() == 1, "3 minutes are for the ringing only: longer than that it still runs");

    press(CallDo::Mute);
    check(until([&] { return call().muted; }) && one.ask(Presses) == 2 && one.ask(Pressed) == 0,
          "Mute presses the microphone's button, and the island hears that it is muted");
    press(CallDo::Mute);
    check(until([&] { return one.ask(Presses) == 3 && !call().muted; }), "... and again, the other way round");

    two.tell(ringing(L"Beto"));
    const bool left = !until([&] { return !two.home(); }, 600) && call().id == id;
    one.tell(L"hide");   // the caller hangs up
    check(stage(CallStage::Ended, 900) && call().id == id && back(900), "the caller hangs up, its window goes: the call is over");
    check(left && !until([&] { return !two.home(); }, 600), "... and a second call that rang while it ran was left alone, also then");

    id = running();
    one.tell(L"closes\t1");
    const double hung = seconds();
    press(CallDo::HangUp);
    check(stage(CallStage::Ended) && one.ask(Pressed) == 1 && call().until >= hung - .1 && call().until <= seconds() && back(900),
          "HangUp presses the hang-up button: over, with its time, and the window back");
    check(!none(2500) && none(1000), "... which the island is told of for 3 s");

    id = ring();
    bool away = id != 0;
    for (int i = 1; i <= 8; ++i) {   // three times while it rings, five while it runs: a count of its own
        if (i == 4) away = away && accept(id);
        move(100 * i);
        away = away && until([&] { return one.away(); }, 500);
    }
    move(900);
    Sleep(300);
    check(away && one.at(900), "WhatsApp moves it back during the running call: away again five times, then left");

    id = running();
    const double gone = seconds();
    one.tell(L"buttons");
    one.tell(L"mark\tCallEndRating");
    check(!until([&] { return one.ask(Asked) != 0; }, 1500), "the hang-up button gone: for 2 s nothing is done");
    check(until([&] { return one.ask(Asked) == 1; }, 2500) && stage(CallStage::Ended) && call().until >= gone && call().until <= gone + 1.5 && back(900),
          "... and then, a rating in the window: the call is over, and the window is asked to close");

    id = running();
    one.tell(L"stays");
    one.tell(L"disable");
    one.tell(L"mark\tCallAgainButton");
    check(back(5500) && IsWindowVisible(one.w) && one.ask(Asked) == 1 && stage(CallStage::Ended, 0),
          "the call failed and the window does not close: it comes back all the same");

    id = running();
    one.tell(L"buttons\tSomething else");
    check(id && back(4500) && none(900) && one.ask(Asked) == 0, "what is not known: the window is back, no \"Call ended\", nothing is closed");

    id = accept(ring());
    check(id && !back(9000) && stage(CallStage::Connects, 0), "no hang-up button yet: connecting, for 10 s");
    check(back(2500) && none(900), "... and then the window is back and the card goes");

    id = running();
    press(CallDo::Show);
    check(id && until([&] { return one.home() && fronted == one.w; }, 900), "Show: WhatsApp's window is back in its place and brought to the front");
    move(600);
    Sleep(1300);
    check(one.at(600) && stage(CallStage::Runs, 0), "... is the owner's and is not moved again, and the call is still told of");
    one.tell(L"buttons");
    one.tell(L"mark\tCallEndRating");
    check(stage(CallStage::Ended, 4500) && one.ask(Asked) == 0 && one.at(600), "... until its hang-up button is gone: the rating is not closed");

    id = running();
    island.calls.rest(true);
    check(id && back(900) && none(900) && until([] { return helpers().empty(); }), "paused while it runs: the window is back, and no \"Call ended\"");
    island.calls.rest(false);
    Sleep(200);

    id = running();
    killHelpers();
    check(id && back(900) && none(900), "the helper dies while it runs: the window is back and the card goes");

    // The monitor it lay on is unplugged while the call rings: its place is on none
    callScreens = otherScreens;
    const bool rang = ring() != 0;
    one.tell(L"buttons");
    check(rang && until([&] { return middle(one, otherScreens()); }, 900), "a window put back whose place is on no monitor: into the middle of the main one's work area");
    callScreens = madeScreens;
    one.tell(L"reset");
}

// A kept window that was minimised (Win+D, its taskbar button) is to be restored in its place, not off the desk. Run on a
// desktop that is never shown: on the owner's, a minimised window would be drawn on their screen.
void minimised(const Fake& one) {
    std::optional<Island> island;
    const auto scenario = [&](const std::function<bool()>& how, const char* what) {
        one.tell(L"reset");
        until([] { return helpers().empty(); });
        island.emplace();
        one.tell(ringing(L"Ana"));
        const bool rang = island->rings();
        island->calls.press(island->calls.now().id, CallDo::Accept);
        const bool accepted = until([&] { return one.ask(Presses) == 1; });
        one.tell(std::wstring(L"call\t") + kMute);
        const bool runs = until([&] { return island->calls.now().stage == CallStage::Runs; });
        ShowWindow(one.w, SW_SHOWMINNOACTIVE);
        const bool stub = IsIconic(one.w);
        const bool done = how();
        ShowWindow(one.w, SW_SHOWNOACTIVATE);   // the owner restores it, if it is still minimised
        check(rang && accepted && runs && stub && done && one.home(), what);
    };
    scenario([&] {
        island->calls.press(island->calls.now().id, CallDo::Show);
        return until([&] { return fronted == one.w; }) && !IsIconic(one.w);
    }, "minimised, then Show: it is restored, in its place");
    scenario([&] {
        island->calls.rest(true);
        return island->quiet();
    }, "minimised, then paused: its place again");
    scenario([&] {
        one.tell(L"buttons\tSomething else");
        return island->quiet(4500);
    }, "minimised, then what is not known: its place again");
    scenario([&] {
        island.reset();
        return true;
    }, "minimised, then the island quits: its place again");
    one.tell(L"reset");
}

// Island and helper ended together: the window lies where only they would have put it.
void stranded(const Fake& one) {
    one.tell(L"reset");
    one.tell(L"window\t340\t360\t1");
    const RECT r = one.rect();
    one.tell(L"move\t" + std::to_wstring(GetSystemMetrics(SM_XVIRTUALSCREEN) - (r.right - r.left) - 100) + L"\t-9000");
    one.tell(L"show");
    Island island;
    check(until([&] { return middle(one, madeScreens()); }, 900),
          "a window an island and its helper left off the desk, ending together, is brought back by the next");
    one.tell(L"reset");
}

// the island itself ends while a call runs
void diesRunning(const Fake& one) {
    one.tell(L"reset");
    const HANDLE hooked = CreateEventW(nullptr, TRUE, FALSE, L"island-calls-test-hooked");
    const Child island(self(), L"--island calls_standin.exe accept");
    WaitForSingleObject(hooked, 3000);
    one.tell(ringing(L"Ana"));
    const bool pressed = until([&] { return one.ask(Presses) == 1; });
    one.tell(std::wstring(L"call\t") + kMute);
    Sleep(1300);
    const bool away = one.away();
    TerminateProcess(island.p.hProcess, 9);
    check(pressed && away && until([&] { return one.home(); }, 2000) && until([&] { return helpers(island.p.dwProcessId).empty(); }),
          "the island dies while a call runs: the helper puts the window back, and ends");
    one.tell(L"reset");
    CloseHandle(hooked);
}

// whatever breaks, the window comes back
void breaks(const Fake& one) {
    std::optional<Island> island(std::in_place);
    const auto ring = [&] {
        one.tell(L"reset");
        island->quiet();
        until([] { return helpers().empty(); });
        one.tell(ringing(L"Ana"));
        return island->rings();
    };

    bool rang = ring();
    for (const DWORD pid : helpers()) {
        const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        TerminateProcess(h, 9);
        CloseHandle(h);
    }
    check(rang && island->quiet(900) && until([&] { return one.home(); }, 900), "the helper dies: the window is back and the card goes");

    rang = ring();
    island->calls.rest(true);
    check(rang && island->quiet(900) && until([&] { return one.home(); }, 900) && until([] { return helpers().empty(); }),
          "the island is paused: the window is back and the card goes");
    one.tell(L"reset");
    one.tell(ringing(L"Ana"));
    check(!until([&] { return !one.home(); }, 600) && island->calls.now().id == 0, "... and while it is, a ringing window is left alone");
    island->calls.rest(false);
    Sleep(200);
    check(ring(), "... and afterwards a call rings on the island again");

    island.reset();

    one.tell(L"reset");
    std::atomic<int> changes = 0;
    std::optional<Calls> quitting(std::in_place, [&] { ++changes; }, kStandin);
    Sleep(200);
    one.tell(ringing(L"Ana"));
    rang = until([&] { return quitting->now().id != 0; });
    quitting.reset();
    const int told = changes;
    check(rang && until([&] { return one.home(); }, 900) && until([] { return helpers().empty(); }), "the island quits: the window is back");
    one.tell(L"hide");
    one.tell(L"show");
    Sleep(400);
    check(changes == told && one.home(), "... and nothing is told or touched any more");
    one.tell(L"reset");
}

void dies(const Fake& one) {   // the island itself ends without a word
    one.tell(L"reset");
    const HANDLE hooked = CreateEventW(nullptr, TRUE, FALSE, L"island-calls-test-hooked");
    const HANDLE rang = CreateEventW(nullptr, TRUE, FALSE, L"island-calls-test-rang");
    const Child island(self(), L"--island");
    WaitForSingleObject(hooked, 3000);
    one.tell(ringing(L"Ana"));
    const bool rings = WaitForSingleObject(rang, 3000) == WAIT_OBJECT_0;
    const bool away = one.away();
    const std::vector<DWORD> its = helpers(island.p.dwProcessId);
    TerminateProcess(island.p.hProcess, 9);
    check(rings && away && its.size() == 1 && until([&] { return one.home(); }, 2000), "the island dies: the helper puts the window back");
    check(until([&] { return helpers(island.p.dwProcessId).empty(); }), "... and ends");
    one.tell(L"reset");
    CloseHandle(hooked), CloseHandle(rang);
}

void started(const Fake& one) {   // the helper as it is started, told by --call below
    fs::remove(self().parent_path() / L"helper.txt");
    Island island;
    one.tell(ringing(L"Ana"));
    island.rings();
    std::wifstream file(self().parent_path() / L"helper.txt");
    DWORD flags = 0;
    size_t limit = 0;
    std::wstring line;
    file >> flags >> limit;
    file.ignore();
    std::getline(file, line);
    check((flags & JOB_OBJECT_LIMIT_JOB_MEMORY) && !(flags & JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE) && limit > 0 && limit <= (200u << 20),
          "the helper runs in a job of its own with a memory limit, one that does not kill it with the island");
    check(line == L"\"" + self().wstring() + L"\" --call", "... and its command line says nothing but --call");
    one.tell(L"reset");
}

void keyboard() {   // with made-up windows: nothing real is given or taken
    const HWND pad = reinterpret_cast<HWND>(1), ringing = reinterpret_cast<HWND>(2), other = reinterpret_cast<HWND>(3);
    Keyboard k;
    k.took(pad);
    k.took(ringing);
    check(k.back(ringing) == pad, "a ringing window that took the keyboard hands it back to who had it");
    check(!k.back(nullptr) && !k.back(other), "one that does not have it, or none: nothing is done");
    k.took(nullptr);
    k.took(ringing);
    check(k.back(ringing) == pad, "nothing in between, or the same one twice, changes nothing");
    k.took(other);
    check(!k.back(ringing), "the owner has gone elsewhere: nothing is done");
    k.took(ringing);
    check(k.back(ringing) == other, "... and taken from there, it goes back there");
}

// The real package's names, read from its resource file. WhatsApp itself is not looked at.
void names(const Fake& one) {
    const wchar_t* family = L"5319275A.WhatsAppDesktop_cv1g1gvanyjgm";
    UINT32 count = 0, length = 0;
    wchar_t path[MAX_PATH] = L"";
    if (GetPackagesByPackageFamily(family, &count, nullptr, &length, nullptr) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<PWSTR> full(count);
        std::wstring room(length, L'\0');
        UINT32 n = MAX_PATH;
        GetPackagesByPackageFamily(family, &count, full.data(), &length, room.data());
        GetPackagePathByFullName(full[0], &n, path);
        const std::vector<CallNames> found = callNames(path);   // WhatsApp's own file, only read
        check(found.size() == 2 && found[1].answer == kNames.answer && found[1].decline == kNames.decline && found[1].open == kNames.open &&
                  found[1].ignore == kNames.ignore && found[1].unmute == kNames.unmute,
              "WhatsApp's package: the five names in English, the decline with its no-break space");
        check(found.size() == 2 && !found[0].answer.empty() && !found[0].decline.empty() && !found[0].open.empty() && !found[0].ignore.empty() &&
                  !found[0].unmute.empty(),
              "... and in the owner's language");
    } else puts("skip WhatsApp is not installed: its names are not tried");

    // no names to be had: nothing is taken for certain
    const fs::path file = self().parent_path() / (std::wstring(kResources) + L".pri"), aside = file.wstring() + L".aside";
    one.tell(L"reset");
    fs::rename(file, aside);
    {
        Island island;
        one.tell(ringing(L"Ana"));
        check(until([&] { return one.away(); }, 500) && until([&] { return one.home(); }, 1900) && island.changes == 0,
              "a program without the names: the window is back and nothing rings");
    }
    fs::rename(aside, file);
    one.tell(L"reset");
}

// WhatsApp ends, also while it rings, and is started again
void again(std::optional<Child>& whatsapp, const fs::path& copy) {
    Island island;
    Fake one = window(L"1");
    one.tell(ringing(L"Ana"));
    const bool rang = island.rings();
    whatsapp.reset();
    check(rang && island.quiet(900) && until([] { return helpers().empty(); }), "WhatsApp ends while it rings: the card goes");
    whatsapp.emplace(copy, L"--standin");
    one = window(L"1");
    Sleep(10300);
    one.tell(ringing(L"Rui"));
    check(island.rings() && island.calls.now().name == L"Rui", "... and started again, it is found within 10 s");
    one.tell(L"reset");
}

// ---------------------------------------------------------------- joined with the island (app.cpp)

// What Windows would say, so that nothing of the owner's decides anything: the pointer and where a press comes from are
// made up, no key is down and nothing is in full screen.
POINT cursorAt{ -8000, -4400 };
bool hand = true;
BOOL WINAPI cursorStub(LPPOINT p) { *p = cursorAt; return TRUE; }
SHORT WINAPI keyStub(int) { return 0; }
HRESULT WINAPI stateStub(QUERY_USER_NOTIFICATION_STATE* q) { *q = QUNS_ACCEPTS_NOTIFICATIONS; return S_OK; }
BOOL WINAPI sourceStub(INPUT_MESSAGE_SOURCE* from) { *from = { IMDT_MOUSE, hand ? IMO_HARDWARE : IMO_INJECTED }; return TRUE; }

// Points this program's import of a function somewhere else.
void redirect(const char* function, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++) {
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ||
                strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, function)) continue;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            return;
        }
    }
    check(false, "the program imports what is to be made up");
}

const Screen kAway{ { -9000, -5000, -7400, -4100 }, 96, L"\\\\?\\DISPLAY#AAA#1", true };   // the island's monitor

void joins(const Fake& one, bool endings) {
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const RECT real{ left, top, left + GetSystemMetrics(SM_CXVIRTUALSCREEN), top + GetSystemMetrics(SM_CYVIRTUALSCREEN) };
    RECT both;
    if (IntersectRect(&both, &real, &kAway.area)) return check(false, "the made-up monitor lies off the real desk");
    listScreens = [] { return std::vector<Screen>{ kAway }; };
    redirect("GetCursorPos", cursorStub);
    redirect("GetAsyncKeyState", keyStub);
    redirect("SHQueryUserNotificationState", stateStub);
    redirect("GetCurrentInputMessageSource", sourceStub);

    one.tell(L"reset");
    App app;   // the made-up player and sessions: nothing of the owner's is heard
    const HWND input = app.window.input();
    Calls calls([input] { PostMessageW(input, kNews, 0, 0); }, kStandin);   // goes before the island
    app.calling = [&] { return calls.now(); };
    app.pressCall = [&](unsigned id, CallDo what) { calls.press(id, what); };
    app.restCalls = [&](bool on) { calls.rest(on); };
    Frame last;
    app.drawn = [&](const Frame& f) { last = f; };

    const auto turn = [&](const std::function<bool()>& done, double limit = 3) {
        for (const double end = seconds() + limit; !done(); app.turn(seconds() + .01))
            if (seconds() > end) return false;
        return true;
    };
    const auto rest = [&](double length) { turn([] { return false; }, length); };
    const auto card = [&] { return last.look == Look::Large && last.note == NoteKind::Call; };
    // the pointer onto one of the card's two buttons, or wherever else on the island, pressed and let go: by the hand, or
    // as a program sends it
    const auto click = [&](float x, bool byHand, float y = kNoteCard / 2) {
        hand = byHand;
        cursorAt = { (kAway.area.left + kAway.area.right) / 2 + std::lround(last.left + x),
                     kAway.area.top + std::lround(last.top + y) };
        RECT r;
        GetWindowRect(input, &r);
        const LPARAM at = MAKELPARAM(cursorAt.x - r.left, cursorAt.y - r.top);
        SendMessageW(input, WM_MOUSEMOVE, 0, at);
        rest(.1);
        SendMessageW(input, WM_LBUTTONDOWN, 0, at);
        SendMessageW(input, WM_LBUTTONUP, 0, at);
        rest(.1);
    };
    // a window of our own that lies over the others, where the island is
    const HWND cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -8400, -5000, 400, 100,
                                       nullptr, nullptr, nullptr, nullptr);
    const auto lay = [&] { SetWindowPos(cover, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); };
    const auto covered = [&] {
        for (HWND h = input; (h = GetWindow(h, GW_HWNDPREV)) != nullptr;)
            if (h == cover) return true;
        return false;
    };
    const auto again = [&] {   // the made-up WhatsApp as at first, and no helper left of the call before
        one.tell(L"reset");
        turn([] { return helpers().empty(); });
    };
    const auto away = [&](double length) { cursorAt = { -8000, -4400 }, rest(length); };   // the pointer off the island
    bool other = false;   // a frame showed something that is not the call
    const auto pill = [&](CallStage s) {
        return last.look == Look::Slim && last.front == Front::Note && last.note == NoteKind::Call && app.content.call.stage == s;
    };
    const auto accept = [&] {   // a voice call rings, and the hand accepts it
        again();
        one.tell(ringing(L"Ana"));
        const bool rang = turn(card);
        rest(1);
        other = false, hand = true;
        SendMessageW(input, WM_MOUSEMOVE, 0, 0);   // the hand comes from elsewhere: a pointer that lay there arms nothing
        click(kNoteStop, true);
        return rang && turn([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 1;
    };
    const auto connect = [&] {   // WhatsApp's window becomes the running call's
        one.tell(std::wstring(L"call\t") + kMute);
        return turn([&] { return calls.now().stage == CallStage::Runs && pill(CallStage::Runs); });
    };
    const auto open = [&] {   // the running call's card, from its pill
        click(last.w / 2, true, last.h / 2);
        const bool up = turn(card);
        rest(.8);   // its buttons can be seen, and arm
        return up;
    };

    rest(.5);   // Calls has found the program, and the island lies still
    if (endings) {
        // The call leaves its open card by itself: a hand click on either button's spot, 0.2 and 0.4 s later
        bool grew = false;   // a player or Claude's card was drawn
        app.drawn = [&](const Frame& f) { last = f, grew |= f.look == Look::Large && f.front != Front::Note; };
        double went = 0, told = 0;   // when the buttons went, and when the island was told
        const auto rating = [&] {
            went = seconds();
            one.tell(L"buttons");
            one.tell(L"mark\tCallEndRating");
        };
        const auto ends = [&](const std::function<void()>& how, const char* what) {
            away(.8);
            const bool up = accept() && connect() && open();
            const float cardLeft = last.left, cardTop = last.top;
            const auto spot = [&](float x) { click(cardLeft - last.left + x, true, cardTop - last.top + kNoteCard / 2); };
            const Saved saved = app.extras.saved;
            grew = false;
            how();
            const bool gone = turn([&] { return calls.now().id == 0 || calls.now().stage == CallStage::Ended; }, 5);
            told = seconds();
            rest(.1);
            spot(kNoteMain), spot(kNoteStop);
            check(up && gone && !grew && app.extras.saved == saved && app.demo.music == Music::Playing, what);
        };
        // "Call ended" stands for 2 s from when it comes, with the call's length up to when the button went
        const auto stands = [&] {
            const bool there = turn([&] { return pill(CallStage::Ended); }, 1);
            const Call c = app.content.call;
            const bool length = last.callTime == static_cast<int>(c.until - c.since + 1e-7) && c.until >= went && c.until <= went + 1.5;
            const bool over = turn([&] { return last.front != Front::Note; }, 4);
            return there && length && over && seconds() - told > 1.7 && seconds() - told < 2.5;
        };
        ends(rating, "a rating takes the card: no player grows under the pointer, and no click reaches the song");
        check(stands(), "... and \"Call ended\" stands for 2 s, though WhatsApp said it late");
        ends([&] { one.tell(L"buttons\tSomething else"); }, "what is not known takes the card: nothing to hit for half a second");
        ends(killHelpers, "the helper dies and takes the card: nothing to hit for half a second");

        away(.8);
        const bool hung = accept() && connect() && open();
        click(kNoteStop, true);
        const bool pressed = turn([&] { return one.ask(Presses) == 2; });
        rating();
        const bool gone = turn([&] { return calls.now().stage == CallStage::Ended; }, 5);
        told = seconds();
        check(hung && pressed && gone && stands(), "... and after the island's own hang-up too");
        return one.tell(L"reset");
    }
    lay();
    check(covered(), "a window over the others lies over the island");
    one.tell(ringing(L"Ana", 460));
    check(turn(card) && app.content.call.name == L"Ana" && app.content.call.id == calls.now().id && one.away(),
          "a call rings: the island opens into its card with the caller's name, and WhatsApp's window is off the desk");
    check(!covered(), "... and comes over the windows that lie over the others");
    lay();
    PostMessageW(input, kNews, 0, 0);
    rest(.2);
    check(covered(), "... once: not again for the same call");

    // the card is at rest about a second after it came, and its buttons arm half a second after that
    rest(2);
    click(kNoteStop, false);
    check(one.ask(Presses) == 0 && card(), "a press that a program sends on Accept does nothing");
    click(kNoteStop, true);
    check(turn([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 1 && one.ask(PressedAt) == kFar && one.home(),
          "the hand's press on Accept reaches WhatsApp's button, with its window back in its place");
    check(turn([&] { return !card(); }) && app.content.call.name == L"Ana", "... and the card goes, keeping its words while it does");
    check(calls.now().id == 0 && last.front == Front::Music, "... a video call: that was all, the island keeps nothing of it");

    again();
    one.tell(L"closes\t1");
    one.tell(ringing(L"Ana"));
    check(turn(card), "it rings again");
    rest(2);
    click(kNoteMain, true);
    check(turn([&] { return one.ask(Presses) == 1; }) && one.ask(Pressed) == 2, "the hand's press on Decline reaches WhatsApp's button");
    check(turn([&] { return one.home() && !IsWindowVisible(one.w); }) && !card(), "... and the window WhatsApp closes ends where it was");

    again();
    PostMessageW(input, kChosen, static_cast<WPARAM>(Command::Pause), 0);
    rest(.3);
    one.tell(ringing(L"Ana"));
    check(!turn([&] { return !one.home(); }, .8) && !card(), "the island paused: WhatsApp's window is left where it is, and no card");
    again();
    PostMessageW(input, kChosen, static_cast<WPARAM>(Command::Pause), 0);
    rest(.3);
    one.tell(ringing(L"Ana"));
    check(turn(card) && one.away(), "... and after the pause a call rings on the island again");
    one.tell(L"reset");
    turn([&] { return !card(); });
    DestroyWindow(cover);

    // The accepted voice call stays in the island
    app.drawn = [&](const Frame& f) { last = f, other |= f.front != Front::Note || f.note != NoteKind::Call; };
    away(1);
    const Frame before = last;
    check(accept() && one.away() && !other && pill(CallStage::Connects),
          "a voice call accepted: the call's pill from the click on, connecting, and WhatsApp's window stays away");
    check(connect() && one.away() && turn([&] { return last.callTime >= 1; }, 2), "... then it runs, and its time counts");
    const bool opened = open();
    click(kNoteMain, true);
    check(opened && turn([&] { return app.content.call.muted; }) && one.ask(Pressed) == 0,
          "the card's microphone button presses WhatsApp's, and the island knows it is muted");
    one.tell(L"closes\t1");
    click(kNoteStop, true);
    check(turn([&] { return pill(CallStage::Ended); }) && one.ask(Presses) == 3 && one.ask(Pressed) == 1,
          "the red one hangs up: \"Call ended\" on the pill");
    away(0);
    check(turn([&] { return last.front == before.front && last.look == before.look && std::abs(last.w - before.w) < .5f && last.sign == before.sign; }, 4) &&
              !IsWindowVisible(one.w) && one.home(),
          "... then the island is as before, and WhatsApp's window closed, in its place");

    const bool taken = accept() && connect() && open();
    fronted = nullptr;
    click(44, true);   // the logo
    check(taken && turn([&] { return one.home() && fronted == one.w; }), "a click on the card's logo: WhatsApp's window is back and brought to the front");
    away(1.2);
    check(pill(CallStage::Runs) && one.home() && IsWindowVisible(one.w), "... and the call goes on in the island, its window left where it is");
    one.tell(L"hide");
    check(turn([&] { return pill(CallStage::Ended); }), "... until it is ended there");

    const bool third = accept() && connect();
    PostMessageW(input, kChosen, static_cast<WPARAM>(Command::Pause), 0);
    check(third && turn([&] { return one.home() && calls.now().id == 0 && last.look == Look::Strip; }),
          "paused from the menu while it runs: WhatsApp's window is back, and the island is its line");
    PostMessageW(input, kChosen, static_cast<WPARAM>(Command::Pause), 0);
    away(.8);
    check(last.front == Front::Music, "... and after the pause nothing of the call is left");
    one.tell(L"reset");
}

// ---------------------------------------------------------------- the numbers

size_t privateKB(HANDLE process, size_t* peak = nullptr) {
    PROCESS_MEMORY_COUNTERS_EX m{};
    m.cb = sizeof m;
    GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    if (peak) *peak = m.PeakPagefileUsage / 1024;
    return m.PrivateUsage / 1024;
}

double processorMs(HANDLE process) {
    FILETIME made, ended, kernel, user;
    GetProcessTimes(process, &made, &ended, &kernel, &user);
    const auto of = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000.0; };
    return of(kernel) + of(user);
}

void measure(const Fake& one) {
    std::vector<double> off, known, press;
    size_t helperKB = 0, helperPeak = 0;
    {
        Island island;
        for (int i = 0; i < 7; ++i) {
            one.tell(L"reset");
            island.quiet();
            until([] { return helpers().empty(); });
            one.tell(ringing(L"Ana"));
            while (!one.away() && ms(one.ask(ShownWhen), ticks()) < 2000) Sleep(0);
            off.push_back(ms(one.ask(ShownWhen), ticks()));
            if (!island.rings()) break;
            known.push_back(ms(one.ask(ShownWhen), island.changedAt));
            for (const DWORD pid : helpers()) {
                const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                helperKB = privateKB(h, &helperPeak);
                CloseHandle(h);
            }
            const long long clicked = ticks();
            island.calls.press(island.calls.now().id, i % 2 == 0 ? CallDo::Accept : CallDo::Decline);
            if (until([&] { return one.ask(Presses) == 1; })) press.push_back(ms(clicked, one.ask(PressedWhen)));
        }
        one.tell(L"reset");
    }
    const auto say = [](const char* what, std::vector<double> v) {
        std::sort(v.begin(), v.end());
        if (v.empty()) printf("%s: none\n", what);
        else printf("%s: %.0f ms (middle of %zu, worst %.0f)\n", what, v[v.size() / 2], v.size(), v.back());
    };
    say("from the window showing to its being off the desk", off);
    say("from the window showing to the call known on the island", known);
    say("from the click to the press", press);
    printf("the helper while it rings: %zu KB private, %zu KB at most\n", helperKB, helperPeak);

    // three programs that differ only in Calls: its thread, its looks for the process and its hooks
    const Child without(self(), L"--idle"), absent(self(), L"--island nothing_of_this_name.exe"), present(self(), L"--island");
    Sleep(2000);
    const Child* all[]{ &without, &absent, &present };
    double before[3];
    for (int i = 0; i < 3; ++i) before[i] = processorMs(all[i]->p.hProcess);
    Sleep(30000);
    const char* what[]{ "without Calls", "with Calls, WhatsApp not running", "with Calls, WhatsApp running" };
    for (int i = 0; i < 3; ++i)
        printf("at rest %s: %zu KB private, %.1f ms of processor in 30 s\n", what[i], privateKB(all[i]->p.hProcess),
               processorMs(all[i]->p.hProcess) - before[i]);
}

void bounded() {   // this run and everything it starts: 500 MB, and nothing outlives it
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limit.JobMemoryLimit = 500u << 20;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) check(false, "the run is bounded");
    std::thread([] {
        Sleep(58000);
        puts("FAIL the run took too long");
        fflush(stdout);
        ExitProcess(1);
    }).detach();
}

// this program again, as `mode`, on a desktop that is never shown
int elsewhere(const wchar_t* mode) {
    wchar_t desktop[] = L"island-calls-test";
    const HDESK desk = CreateDesktopW(desktop, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    std::wstring line = L"\"" + self().wstring() + L"\" " + mode;
    STARTUPINFOW s{ .cb = sizeof s };
    s.lpDesktop = desktop, s.dwFlags = STARTF_USESTDHANDLES;
    s.hStdOutput = s.hStdError = GetStdHandle(STD_OUTPUT_HANDLE);
    SetHandleInformation(s.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    PROCESS_INFORMATION p{};
    DWORD code = 1;
    if (desk && CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) {
        WaitForSingleObject(p.hProcess, 55000);
        GetExitCodeProcess(p.hProcess, &code);
        CloseHandle(p.hThread), CloseHandle(p.hProcess);
    } else check(false, "the desktop of its own could not be had");
    if (desk) CloseDesktop(desk);
    return code != 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    // in every one of these programs: no window goes to a real monitor, and none is brought to the front
    callScreens = madeScreens;
    callFront = [](HWND w) { fronted = w; };
    if (mode == L"--call") {   // the island's helper: here it first tells how it was started
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION job{};
        QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &job, sizeof job, nullptr);
        std::wofstream(self().parent_path() / L"helper.txt")
            << job.BasicLimitInformation.LimitFlags << L' ' << job.JobMemoryLimit << L'\n' << GetCommandLineW();
        return callMain();
    }
    if (mode == L"--standin") return standin();
    if (mode == L"--idle") {
        Sleep(60000);
        return 0;
    }
    if (mode == L"--island") {   // an island that hears of the made-up WhatsApp, to be killed
        const HANDLE rang = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"island-calls-test-rang");
        const HANDLE hooked = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"island-calls-test-hooked");
        Calls calls([&] { SetEvent(rang); }, argc > 2 ? argv[2] : kStandin);
        Sleep(200);
        SetEvent(hooked);
        // to die with a call running: it accepts the one that rings
        if (argc > 3 && until([&] { return calls.now().id != 0; })) calls.press(calls.now().id, CallDo::Accept);
        Sleep(60000);
        return 0;
    }
    bounded();
    if (mode == L"minimised") return elsewhere(L"minimised-there");
    makeNames(self().parent_path());
    const fs::path copy = self().parent_path() / kStandin;
    fs::copy_file(self(), copy, fs::copy_options::overwrite_existing);
    std::optional<Child> whatsapp(std::in_place, copy, L"--standin");
    const Fake one = window(L"1");

    if (mode == L"--measure") {
        measure(one);
        return failures != 0;
    }
    // runs of their own: the others take most of a minute
    if (mode == L"joins" || mode == L"endings") joins(one, mode == L"endings");
    if (mode == L"runs") runs(one, window(L"2")), diesRunning(one), stranded(one);   // and so is this
    if (mode == L"minimised-there") minimised(one);
    // all of them, or the one named
    const auto wanted = [&](const wchar_t* part) { return mode.empty() || mode == part; };
    if (wanted(L"hears")) hears(one);
    if (wanted(L"answers")) answers(one);
    if (wanted(L"leaves")) leaves(one);
    if (wanted(L"ringing")) whileRinging(one, window(L"2")), gives();
    if (wanted(L"breaks")) breaks(one), dies(one), started(one);
    if (wanted(L"names")) keyboard(), names(one);
    if (wanted(L"again")) again(whatsapp, copy);

    printf("%s: %d failures\n", failures ? "FAIL" : "OK", failures);
    return failures != 0;
}
