#include "calls.h"
#include <objbase.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <uiautomation.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")

double seconds();   // the island's one clock (app.cpp)

namespace {

using winrt::com_ptr;

// Down the pipe, island to helper: a Task before anything else, later a byte for each click: 'a' accept, and the window
// is WhatsApp's; 'k' accept, and it is kept away for the running call; 'd' decline; 'h' hang up; 'm' the microphone,
// the other way round; 's' the window is the owner's. Up it, a Said for each thing the island is to know. The helper
// ends when it has no more to say, and then the island puts the window back.
struct Task {
    HWND window;
    POINT home;               // where it was
    DWORD longest;            // ms the helper stays with a ringing call
    HANDLE tells;             // set after each Said
};
struct Said {
    char what;                // 'f' it rings, 'n' the caller's name, 'r' it runs, 'm' it runs muted, 'e' it is over
    bool group;
    DWORD ago;                // 'e': ms since the hang-up button was first missed
    wchar_t name[128];
};

std::vector<MONITORINFO> realScreens() {
    std::vector<MONITORINFO> all;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM to) -> BOOL {
            MONITORINFO info{ sizeof info };
            if (GetMonitorInfoW(monitor, &info)) reinterpret_cast<std::vector<MONITORINFO>*>(to)->push_back(info);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&all));
    return all;
}

void toFront(HWND w) {
    if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
    SetForegroundWindow(w);
}

// Asks the window's program to move it, and waits for that 200 ms at most: a program that does not answer must not
// hold us, and one that does has moved it when this returns.
void place(HWND w, POINT p) {
    SetWindowPos(w, nullptr, p.x, p.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    RECT r{};
    for (const ULONGLONG t = GetTickCount64(); GetWindowRect(w, &r) && (r.left != p.x || r.top != p.y) && GetTickCount64() - t < 200;) Sleep(1);
}

// Back to its place; or, if that is on no monitor (unplugged while it was away), into the middle of the main one's work
// area.
void putBack(HWND w, POINT home) {
    // Minimised while it was away (Win+D, its taskbar button), it has only its stub to move, and would be restored off the
    // desk: it is restored first, without taking the keyboard
    if (IsIconic(w) && IsWindowVisible(w)) {
        ShowWindowAsync(w, SW_SHOWNOACTIVATE);
        for (const ULONGLONG t = GetTickCount64(); IsIconic(w) && GetTickCount64() - t < 200;) Sleep(1);
    }
    RECT r{};
    GetWindowRect(w, &r);
    const long width = r.right - r.left, height = r.bottom - r.top;
    const RECT there{ home.x, home.y, home.x + width, home.y + height };
    RECT both, work{};
    bool seen = false;
    for (const MONITORINFO& m : callScreens()) {
        seen = seen || IntersectRect(&both, &there, &m.rcMonitor);
        if (m.dwFlags & MONITORINFOF_PRIMARY) work = m.rcWork;
    }
    if (!seen && !IsRectEmpty(&work)) home = { (work.left + work.right - width) / 2, (work.top + work.bottom - height) / 2 };
    place(w, home);
}

// left of every monitor, at its own height
POINT offDesk(const RECT& r) { return { GetSystemMetrics(SM_XVIRTUALSCREEN) - (r.right - r.left) - 100, r.top }; }
bool onDesk(const RECT& r) { return r.right > GetSystemMetrics(SM_XVIRTUALSCREEN); }

// A window of WhatsApp's that lies exactly where one is put off the desk: an island and its helper ended together and
// left it there.
BOOL CALLBACK stranded(HWND w, LPARAM pid) {
    DWORD of = 0;
    RECT r{};
    GetWindowThreadProcessId(w, &of);
    if (of == static_cast<DWORD>(pid) && IsWindowVisible(w) && GetWindowRect(w, &r) && r.left == offDesk(r).x) putBack(w, { r.left, r.top });
    return TRUE;
}

// ---------------------------------------------------------------- the helper

// the folder of a window's program, which for WhatsApp is its package's: the names lie there
std::wstring folderOf(HWND w) {
    DWORD pid = 0, n = 1024;
    wchar_t path[1024];
    GetWindowThreadProcessId(w, &pid);
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process || !QueryFullProcessImageNameW(process, 0, path, &n)) n = 0;
    if (process) CloseHandle(process);
    const std::wstring file(path, n);
    return file.substr(0, file.find_last_of(L'\\'));
}

std::wstring nameOf(IUIAutomationElement* e) {
    BSTR text = nullptr;
    if (!e || FAILED(e->get_CurrentName(&text)) || !text) return {};
    std::wstring name(text);
    SysFreeString(text);
    return name;
}

bool enabled(IUIAutomationElement* e) {
    BOOL yes = FALSE;
    return e && SUCCEEDED(e->get_CurrentIsEnabled(&yes)) && yes;
}

bool invoke(IUIAutomationElement* e) {
    com_ptr<IUIAutomationInvokePattern> press;
    e->GetCurrentPatternAs(UIA_InvokePatternId, __uuidof(IUIAutomationInvokePattern), press.put_void());
    return press && SUCCEEDED(press->Invoke());
}

struct Ringing {
    com_ptr<IUIAutomationElement> accept, decline;
    bool group = false;
};

// The window's two buttons, if it rings: exactly one accept and one decline, or a group's open and ignore.
std::optional<Ringing> buttons(IUIAutomation* uia, IUIAutomationElement* window, const std::vector<CallNames>& names) {
    VARIANT kind{};
    kind.vt = VT_I4, kind.lVal = UIA_ButtonControlTypeId;
    com_ptr<IUIAutomationCondition> isButton;
    com_ptr<IUIAutomationElementArray> all;
    int count = 0;
    if (FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, isButton.put())) ||
        FAILED(window->FindAll(TreeScope_Descendants, isButton.get(), all.put())) || !all || FAILED(all->get_Length(&count)))
        return {};
    com_ptr<IUIAutomationElement> found[4];
    int seen[4]{};
    for (int i = 0; i < count; ++i) {
        com_ptr<IUIAutomationElement> e;
        if (FAILED(all->GetElement(i, e.put())) || !enabled(e.get())) continue;
        const std::wstring name = nameOf(e.get());
        if (name.empty()) continue;
        for (int role = 0; role < 4; ++role)
            if (std::ranges::any_of(names, [&](const CallNames& n) {
                    const std::wstring* four[]{ &n.answer, &n.decline, &n.open, &n.ignore };
                    return *four[role] == name;   // letter for letter
                })) {
                found[role] = e, ++seen[role];
                break;
            }
    }
    if (seen[0] == 1 && seen[1] == 1 && !seen[2] && !seen[3]) return Ringing{ found[0], found[1], false };
    if (seen[2] == 1 && seen[3] == 1 && !seen[0] && !seen[1]) return Ringing{ found[2], found[3], true };
    return {};
}

// the window's element with this AutomationId, which is the same in every language; else none
com_ptr<IUIAutomationElement> byId(IUIAutomation* uia, IUIAutomationElement* window, const wchar_t* automationId) {
    VARIANT id{};
    id.vt = VT_BSTR, id.bstrVal = SysAllocString(automationId);
    com_ptr<IUIAutomationCondition> named;
    com_ptr<IUIAutomationElement> found;
    if (SUCCEEDED(uia->CreatePropertyCondition(UIA_AutomationIdPropertyId, id, named.put())))
        window->FindFirst(TreeScope_Descendants, named.get(), found.put());
    VariantClear(&id);
    return found;
}

std::wstring caller(IUIAutomation* uia, IUIAutomationElement* window) { return nameOf(byId(uia, window, L"ConvoName").get()); }

// Whether the window now has another caller than the one announced. A name that came only after the announcement is
// none, nor is a contact's name in a bare number's place.
bool another(const std::wstring& announced, const std::wstring& now) {
    const auto named = [](const std::wstring& s) { return std::ranges::any_of(s, IsCharAlphaW); };
    return !announced.empty() && now != announced && (named(announced) || !named(now));
}

// ---------------------------------------------------------------- the island's side

constexpr DWORD kLook = 10000;    // ms between looks for WhatsApp's process
constexpr DWORD kKnown = 1500;    // ms a helper has to say that the window rings
constexpr DWORD kFresh = 2000;    // ms after showing in which a window may still take the ringing size
constexpr DWORD kOver = 3000;     // ms an ended call is told of
constexpr int kMoves = 5;         // times a window that WhatsApp moves back is moved away again, ringing and running each
constexpr SIZE_T kMemory = 100u << 20;   // the helper's

// Whether a window is as WhatsApp's ringing one: over the others and 340 x 360 DIP, 460 high for video. That height, or 0.
int ringingSize(HWND w) {
    RECT r{};
    if (!IsWindowVisible(w) || !(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) || !GetWindowRect(w, &r)) return 0;
    const double scale = GetDpiForWindow(w) / 96.0;
    const auto near_ = [&](long length, int dip) { return std::abs(length - dip * scale) <= 20 * scale; };   // borders
    if (!near_(r.right - r.left, 340)) return 0;
    for (const int height : { 360, 460 })
        if (near_(r.bottom - r.top, height)) return height;
    return 0;
}

}  // namespace

std::vector<MONITORINFO> (*callScreens)() = realScreens;
void (*callFront)(HWND) = toFront;

std::vector<CallNames> callNames(const std::wstring& folder) {
    // by the file's path Windows gives the owner's language, by the package's full name, which the folder has, English
    const std::wstring sources[]{ folder + L"\\WhatsApp.WebView2.LocalizationResources.pri", folder.substr(folder.find_last_of(L'\\') + 1) };
    std::vector<CallNames> found;
    for (const std::wstring& source : sources) {
        const auto text = [&](const wchar_t* key) {
            const std::wstring ask = L"@{" + source + L"?ms-resource:///WhatsApp.WebView2.LocalizationResources/AppResources/" + key + L"}";
            wchar_t out[128] = L"";
            return std::wstring(SUCCEEDED(SHLoadIndirectString(ask.c_str(), out, 128, nullptr)) ? out : L"");
        };
        found.push_back({ text(L"A11yVoipAnswerIncomingCall"), text(L"A11yVoipDeclineIncomingCall"), text(L"A11yVoipOpenLobby"),
                          text(L"CallScreenButtonIgnore"), text(L"A11yVoipUnmuteMicrophone") });
    }
    return found;
}

struct Calls::Impl {
    const std::function<void()> changed;
    const std::wstring program;
    const DWORD longest;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    mutable std::mutex mutex;   // over the next three
    Call call;
    std::string clicked;        // the owner's clicks, not yet passed on
    bool resting = false;       // the island is paused

    // from here on the worker's alone
    struct App {
        DWORD pid;
        HANDLE process;
        HWINEVENTHOOK shown, moved;
    };
    std::vector<App> apps;
    HWINEVENTHOOK front = nullptr;     // on the foreground, while WhatsApp runs
    Keyboard keyboard;
    std::map<HWND, ULONGLONG> fresh;   // windows that showed, and until when they are looked at (kWaits: till their turn)
    static constexpr ULONGLONG kWaits = MAXULONGLONG;
    HWND talk = nullptr;               // the call's window, while a helper is on it
    HWND held = nullptr;               // ... while it is kept off the desk, to be put back
    POINT home{}, away{};              // its place, and where it was put
    int moves = 0;                     // times WhatsApp moved it, and it was moved away again
    struct Helper {
        HANDLE process = nullptr, to = nullptr, from = nullptr;
    } helper;
    ULONGLONG deadline = 0;            // not 0: the helper has not yet said that it rings
    ULONGLONG drop = 0;                // not 0: an ended call is told of until then
    CallKind kind = CallKind::Voice;
    unsigned last = 0;                 // the number of the last call
    std::thread worker;

    Impl(std::function<void()> c, std::wstring p, DWORD l) : changed(std::move(c)), program(std::move(p)), longest(l), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
        CloseHandle(wake);
    }

    void publish(Call c) {
        {
            std::lock_guard lock(mutex);
            if (call == c) return;
            call = std::move(c);
        }
        changed();
    }

    // the call goes on to be another, unless the owner has done away with it
    template <class Change> void alter(Change change) {
        {
            std::lock_guard lock(mutex);
            if (!call.id) return;
            const Call was = call;
            change(call);
            if (call == was) return;
        }
        changed();
    }

    CallStage stage() const {
        std::lock_guard lock(mutex);
        return call.stage;
    }

    // Over, by either side. A call that ran is told of as ended for a while; `ago`: ms since it was over.
    void ended(DWORD ago) {
        alter([&](Call& c) {
            if (c.stage != CallStage::Runs) return;
            c.stage = CallStage::Ended, c.until = seconds() - ago / 1000.0;
            drop = GetTickCount64() + kOver;
        });
    }

    void look() {
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W p{ .dwSize = sizeof p };
        for (BOOL more = Process32FirstW(all, &p); more; more = Process32NextW(all, &p)) {
            const DWORD pid = p.th32ProcessID;
            if (_wcsicmp(p.szExeFile, program.c_str()) || std::ranges::any_of(apps, [&](const App& a) { return a.pid == pid; })) continue;
            const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
            if (!process) continue;
            const auto hook = [&](DWORD first, DWORD to) { return SetWinEventHook(first, to, nullptr, came, pid, 0, WINEVENT_OUTOFCONTEXT); };
            apps.push_back({ pid, process, hook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE), hook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE) });
            EnumWindows(stranded, static_cast<LPARAM>(pid));
        }
        CloseHandle(all);
        if (!apps.empty() && !front) {
            keyboard.took(GetForegroundWindow());
            front = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, came, 0, 0, WINEVENT_OUTOFCONTEXT);
        }
    }

    // A window that is not seen has taken the keyboard: it goes back to who had it, where Windows allows that.
    void giveKeyboard(HWND took) {
        keyboard.took(took);
        RECT r{};
        if (const HWND to = keyboard.back(held); to && GetWindowRect(held, &r) && !onDesk(r)) SetForegroundWindow(to);
    }

    void forget(size_t i) {
        UnhookWinEvent(apps[i].shown);
        UnhookWinEvent(apps[i].moved);
        CloseHandle(apps[i].process);
        apps.erase(apps.begin() + i);
        if (apps.empty() && front) UnhookWinEvent(front), front = nullptr;
    }

    // nothing of WhatsApp's is held, watched or remembered
    void leave() {
        release();
        publish({});   // nor one that ended
        fresh.clear();
        while (!apps.empty()) forget(0);
    }

    static inline thread_local Impl* mine = nullptr;   // for the watch, which carries nothing of ours
    static void CALLBACK came(HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
        if (event == EVENT_SYSTEM_FOREGROUND) mine->giveKeyboard(w);
        else if (w && object == OBJID_WINDOW && child == CHILDID_SELF) mine->window(event, w);
    }

    void window(DWORD event, HWND w) {
        if (event == EVENT_OBJECT_SHOW) {
            if (GetAncestor(w, GA_ROOT) != w) return;
            fresh[w] = GetTickCount64() + kFresh;
        } else if (event == EVENT_OBJECT_HIDE || event == EVENT_OBJECT_DESTROY) {
            fresh.erase(w);
            // gone, and not only hidden for a moment while it changes its shape
            if (w == talk && !IsWindowVisible(w)) ended(0), end();
            return;
        }
        if (w == held) return moved();
        if (w != talk) consider(w);
    }

    // The kept window is not where it was put: WhatsApp moved it, or made it so large that it shows again. A place on
    // the desk that it moved to is its own from here.
    void moved() {
        RECT r{};
        if (IsIconic(held) || !GetWindowRect(held, &r)) return;   // minimised, it has only its stub, which is no place
        const bool theirs = r.left != away.x || r.top != away.y;
        if (!theirs && !onDesk(r)) return;   // our own move, or a size that leaves it unseen
        if (theirs && onDesk(r)) home = { r.left, r.top };
        if (moves == kMoves) return;
        if (theirs) ++moves;
        place(held, away = offDesk(r));
    }

    void consider(HWND w) {
        const auto f = fresh.find(w);
        if (f == fresh.end() || GetTickCount64() > f->second) return;
        const int height = ringingSize(w);
        if (!height) return;   // it may still become so
        if (helper.process) {   // one call at a time in the island
            const CallStage s = stage();
            if (s == CallStage::Connects || s == CallStage::Runs) fresh.erase(f);   // while one runs: left as WhatsApp shows it
            else f->second = kWaits;                                               // it has its turn when this one is over
            return;
        }
        fresh.erase(f);
        start(w, height);
    }

    void start(HWND w, int height) {
        RECT r{};
        GetWindowRect(w, &r);
        held = talk = w;
        home = { r.left, r.top };
        moves = 0;
        kind = height > 400 ? CallKind::Video : CallKind::Voice;
        place(w, away = offDesk(r));
        giveKeyboard(GetForegroundWindow());
        if (!startHelper(w)) return release();
        deadline = GetTickCount64() + kKnown;
    }

    // island.exe --call, with the two ends of two pipes, the event that wakes us, and nothing else
    bool startHelper(HWND w) {
        SECURITY_ATTRIBUTES inherit{ sizeof inherit, nullptr, TRUE };
        HANDLE childIn = nullptr, childOut = nullptr, tells = nullptr;
        if (!CreatePipe(&childIn, &helper.to, &inherit, 0) || !CreatePipe(&helper.from, &childOut, &inherit, 0) ||
            !DuplicateHandle(GetCurrentProcess(), wake, GetCurrentProcess(), &tells, EVENT_MODIFY_STATE, TRUE, 0))
            return false;
        SetHandleInformation(helper.to, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(helper.from, HANDLE_FLAG_INHERIT, 0);
        const Task task{ w, home, longest, tells };
        DWORD n = 0;
        WriteFile(helper.to, &task, sizeof task, &n, nullptr);   // it fits the pipe: no wait for the helper

        // A job of its own with a memory limit. Not one that dies with the island: it has to outlive it, to put the
        // window back.
        const HANDLE job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY;
        limit.JobMemoryLimit = kMemory;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
        HANDLE given[]{ childIn, childOut, tells }, jobs[]{ job };
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
        std::vector<char> room(size);
        STARTUPINFOEXW s{};
        s.StartupInfo.cb = sizeof s;
        s.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK;
        s.StartupInfo.hStdInput = childIn, s.StartupInfo.hStdOutput = childOut;
        s.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
        InitializeProcThreadAttributeList(s.lpAttributeList, 2, 0, &size);
        UpdateProcThreadAttribute(s.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given, sizeof given, nullptr, nullptr);
        UpdateProcThreadAttribute(s.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof jobs, nullptr, nullptr);
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring line = L"\"" + std::wstring(self) + L"\" --call";
        PROCESS_INFORMATION p{};
        const BOOL started = CreateProcessW(self, line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                                            nullptr, nullptr, &s.StartupInfo, &p);
        DeleteProcThreadAttributeList(s.lpAttributeList);
        CloseHandle(childIn), CloseHandle(childOut), CloseHandle(tells), CloseHandle(job);
        if (!started) return false;
        CloseHandle(p.hThread);
        helper.process = p.hProcess;
        return true;
    }

    // The call is over, or there was none, or it is not known any more: the window goes back, the helper goes, and the
    // call with them, unless it has ended and is still told of.
    void release() {
        if (held) putBack(held, home);
        held = talk = nullptr;
        deadline = 0;
        {
            std::lock_guard lock(mutex);
            clicked.clear();
        }
        for (const HANDLE h : { helper.to, helper.from, helper.process })
            if (h) CloseHandle(h);
        helper = {};
        if (stage() != CallStage::Ended) publish({});
    }

    // as release, and then a call that waited has its turn
    void end() {
        release();
        for (const auto& [w, until] : fresh)
            if (until == kWaits) {
                consider(w);
                return;   // fresh may have changed
            }
    }

    void pass() {
        std::string words;
        {
            std::lock_guard lock(mutex);
            words.swap(clicked);
        }
        if (!helper.process) return;
        for (const char word : words) {
            // back in its place before it is pressed or shown, and WhatsApp's or the owner's from here
            if (held && (word == 'a' || word == 's')) putBack(held, home), held = nullptr;
            if (word == 's') callFront(talk);
            if (word == 'k') {   // kept away for the running call: moves of its own, and a call that waited is left alone
                moves = 0;
                std::erase_if(fresh, [](const auto& f) { return f.second == kWaits; });
            }
            DWORD n = 0;
            WriteFile(helper.to, &word, 1, &n, nullptr);
        }
    }

    void take(const Said& said) {
        switch (said.what) {
        case 'f':
            deadline = 0;
            publish({ ++last, CallApp::WhatsApp, said.group ? CallKind::Group : kind, said.name });
            break;
        case 'n': alter([&](Call& c) { c.name = said.name; }); break;
        case 'e': ended(said.ago); break;
        default:   // 'r', 'm': it runs, and its time is from the first of these
            alter([&](Call& c) {
                if (c.stage == CallStage::Connects) c.stage = CallStage::Runs, c.since = seconds();
                c.muted = said.what == 'm';
            });
        }
    }

    void hearHelper() {
        const bool gone = WaitForSingleObject(helper.process, 0) == WAIT_OBJECT_0;   // first: then all it said is there
        Said said{};
        for (DWORD n = 0; PeekNamedPipe(helper.from, nullptr, 0, nullptr, &n, nullptr) && n >= sizeof said &&
                          ReadFile(helper.from, &said, sizeof said, &n, nullptr);)
            take(said);
        if (gone || (deadline && GetTickCount64() >= deadline)) {
            TerminateProcess(helper.process, 1);
            end();
        }
    }

    void run() {
        mine = this;
        ULONGLONG scan = 0;   // when WhatsApp's process is looked for again
        bool rested = false;
        for (;;) {
            bool pause;
            {
                std::lock_guard lock(mutex);
                pause = resting;
            }
            if (pause != rested) {
                rested = pause;
                if (rested) leave();
                else scan = 0;
            }
            const ULONGLONG t = GetTickCount64();
            if (!rested && t >= scan) look(), scan = t + kLook;
            if (drop && t >= drop) {   // an ended call has had its time
                drop = 0;
                if (stage() == CallStage::Ended) publish({});
            }
            std::vector<HANDLE> waits{ stop, wake };
            for (const App& a : apps) waits.push_back(a.process);
            if (helper.process) waits.push_back(helper.process);
            DWORD wait = deadline ? 10 : rested ? INFINITE : static_cast<DWORD>(scan > t ? scan - t : 0);
            if (drop) wait = std::min(wait, static_cast<DWORD>(drop - t));
            const DWORD woke = MsgWaitForMultipleObjects(static_cast<DWORD>(waits.size()), waits.data(), FALSE, wait, QS_ALLINPUT);
            if (woke == WAIT_OBJECT_0) break;
            if (woke > WAIT_OBJECT_0 + 1 && woke <= WAIT_OBJECT_0 + 1 + apps.size()) forget(woke - WAIT_OBJECT_0 - 2);
            pass();
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);   // `came` is called in here
            if (helper.process) hearHelper();
        }
        leave();
    }
};

Calls::Calls(std::function<void()> changed, std::wstring program, DWORD longest)
    : d(std::make_unique<Impl>(std::move(changed), std::move(program), longest)) {}
Calls::~Calls() = default;

Call Calls::now() const {
    std::lock_guard lock(d->mutex);
    return d->call;
}

void Calls::press(unsigned id, CallDo what) {
    const bool answer = what == CallDo::Accept || what == CallDo::Decline;
    {
        std::lock_guard lock(d->mutex);
        Call& c = d->call;
        // answered while it rings, the rest while it goes on
        if (!id || c.id != id || c.stage == CallStage::Ended || answer != (c.stage == CallStage::Rings)) return;
        char word = what == CallDo::HangUp ? 'h' : what == CallDo::Mute ? 'm' : 's';
        if (what == CallDo::Accept && c.kind == CallKind::Voice) c.stage = CallStage::Connects, word = 'k';   // it stays
        else if (answer) word = what == CallDo::Accept ? 'a' : 'd', c = {};   // the card goes, and a second click finds nothing
        d->clicked += word;
    }
    SetEvent(d->wake);
}

void Calls::rest(bool on) {
    {
        std::lock_guard lock(d->mutex);
        d->resting = on;
    }
    SetEvent(d->wake);
}

int callMain() {
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    Task task{};
    DWORD n = 0;
    if (!ReadFile(in, &task, sizeof task, &n, nullptr) || n != sizeof task) return 1;
    static std::atomic<bool> kept = true;   // the window is ours to keep away, and so ours to put back
    static std::mutex mutex;
    static std::string orders;              // the island's, not yet done
    const HANDLE clicked = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    // Its own thread, so that a pipe that breaks is heard whatever else waits: the island is gone or done with this
    // call, and the window is not left off the desk.
    std::thread([in, clicked, window = task.window, home = task.home] {
        char c = 0;
        DWORD got = 0;
        while (ReadFile(in, &c, 1, &got, nullptr) && got) {
            if (c == 'a' || c == 's') kept = false;   // WhatsApp's or the owner's from here: not to be moved
            {
                std::lock_guard lock(mutex);
                orders += c;
            }
            SetEvent(clicked);
        }
        if (kept) putBack(window, home);
        ExitProcess(1);
    }).detach();
    const auto ordered = [] {
        std::lock_guard lock(mutex);
        return std::exchange(orders, {});
    };
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_ptr<IUIAutomation> uia;
    com_ptr<IUIAutomationElement> window;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), uia.put_void())) ||
        FAILED(uia->ElementFromHandle(task.window, window.put())) || !window)
        return 1;
    const std::vector<CallNames> names = callNames(folderOf(task.window));
    const auto say = [&](char what, bool group = false, const std::wstring& name = {}, DWORD ago = 0) {
        Said said{ what, group, ago, {} };
        wcsncpy_s(said.name, name.c_str(), _TRUNCATE);
        WriteFile(out, &said, sizeof said, &n, nullptr);
        SetEvent(task.tells);
    };

    // It rings: its two buttons, and for a moment longer the caller's name, which may come after them.
    const ULONGLONG begun = GetTickCount64();
    std::optional<Ringing> ringing;
    std::wstring who;
    for (;;) {
        ringing = buttons(uia.get(), window.get(), names);
        if (ringing) who = caller(uia.get(), window.get());
        const ULONGLONG spent = GetTickCount64() - begun;
        if ((ringing && (!who.empty() || spent >= 800)) || spent >= 1300) break;
        Sleep(30);
    }
    if (!ringing) return 1;
    say('f', ringing->group, who);

    // the window goes, or has gone: looked for this long before the island is to put it back
    const auto closes = [&](DWORD limit) {
        for (const ULONGLONG t = GetTickCount64(); IsWindowVisible(task.window) && GetTickCount64() - t < limit;) Sleep(20);
    };
    const ULONGLONG end = GetTickCount64() + task.longest;
    std::string word;
    while ((word = ordered()).empty())
        if (WaitForSingleObject(clicked, 400) == WAIT_TIMEOUT) {
            if (GetTickCount64() >= end || !buttons(uia.get(), window.get(), names)) {   // it stopped ringing
                closes(200);
                return 1;
            }
            // a name that comes late, or takes a number's place
            const std::wstring now = caller(uia.get(), window.get());
            if (!now.empty() && now != who && !another(who, now)) say('n', false, who = now);
        }
    // one press, and only of what was announced: the same buttons in the same window, and no other caller
    const char answer = word[0];
    const auto still = buttons(uia.get(), window.get(), names);
    if (!still || still->group != ringing->group || another(who, caller(uia.get(), window.get()))) return 1;
    if (!invoke((answer == 'd' ? still->decline : still->accept).get())) return 1;
    // after a decline WhatsApp closes the window: the island puts it back only once it has, or has not after 2 s
    if (answer == 'd') closes(2000);
    if (answer != 'k') return 0;

    // The accepted voice call, in the same window: once a second its hang-up button and its microphone's, for as long
    // as the first is there.
    word.erase(0, 1);
    const ULONGLONG accepted = GetTickCount64();
    ULONGLONG missed = 0;   // when the hang-up button was first not there
    bool ran = false;
    char stands = 0;        // what the island was last told
    for (DWORD wait = 1000;;) {
        WaitForSingleObject(clicked, wait);
        word += ordered();
        wait = 1000;
        if (!IsWindowVisible(task.window)) break;   // closed: over
        const auto hangUp = byId(uia.get(), window.get(), L"NewEndCallButton");
        if (enabled(hangUp.get())) {
            ran = true, missed = 0;
            const auto mute = byId(uia.get(), window.get(), L"NewMicMuteButton");
            for (const char order : std::exchange(word, {}))   // pressed, and looked at again soon
                if (order == 'h') invoke(hangUp.get()), wait = 200;
                else if (order == 'm' && enabled(mute.get())) invoke(mute.get()), wait = 200;
            // the button's name says which way it goes
            const std::wstring label = nameOf(mute.get());
            const bool muted = !label.empty() && std::ranges::any_of(names, [&](const CallNames& c) { return c.unmute == label; });
            if (stands != (muted ? 'm' : 'r')) say(stands = muted ? 'm' : 'r');
        } else {
            if (!missed) missed = GetTickCount64();
            // gone for 2 s, or not come in the 10 s it may take to connect
            if (GetTickCount64() < (ran ? missed + 2000 : accepted + 10000)) continue;
            // over, if WhatsApp says so with a rating or a failed call's button; anything else is not known
            if (!byId(uia.get(), window.get(), L"CallEndRating") && !byId(uia.get(), window.get(), L"CallAgainButton")) return 1;
            break;
        }
    }
    say('e', false, {}, missed ? static_cast<DWORD>(GetTickCount64() - missed) : 0);
    // still ours: asked to close; the island puts it back whether it does or not
    if (kept && IsWindowVisible(task.window)) PostMessageW(task.window, WM_CLOSE, 0, 0), closes(2000);
    return 0;
}
