// A probe that only reads: how an incoming WhatsApp or Discord call looks to another program. It presses nothing, opens
// nothing, takes no focus and shows no window. Its log is safe to show to anybody: no title, no message, no name but a
// button's, and of that only words from a fixed list.
//
//   call_probe.exe <log file> [minutes, default 30] [--watch name.exe]...
//   call_probe.exe --selftest
//
// It ends by itself after the minutes, or when a file <log file>.stop appears.
#include <windows.h>
#include <audiopolicy.h>
#include <dwmapi.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <UIAutomationClient.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {

using winrt::com_ptr;

// ====================================================================== what may be written

// The only words of a name that are ever written: those a call's button is looked for by, and harmless ones around them.
const wchar_t* const kCallWords[] = { L"accept", L"answer", L"join", L"decline", L"reject", L"dismiss", L"ignore", L"incoming", L"call",
    L"aceitar", L"atender", L"entrar", L"recusar", L"rejeitar", L"ignorar", L"dispensar", L"chamada", L"ligação" };
const wchar_t* const kPlainWords[] = { L"from", L"de", L"do", L"da", L"with", L"com", L"voice", L"video", L"vídeo", L"voz", L"end",
    L"encerrar", L"desligar", L"mute", L"silenciar", L"settings", L"configurações", L"device", L"dispositivo", L"dispositivos",
    L"open", L"abrir", L"lobby", L"close", L"fechar", L"minimize", L"minimizar", L"maximize", L"maximizar" };

std::wstring lower(std::wstring s) {
    CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

// the runs of letters, lower case: digits, signs, emoji and every kind of space only part them
std::vector<std::wstring> words(std::wstring_view text) {
    std::vector<std::wstring> all;
    std::wstring one;
    for (const wchar_t c : std::wstring(text) + L' ')
        if (IsCharAlphaW(c)) one += c;
        else if (!one.empty()) all.push_back(lower(one)), one.clear();
    return all;
}

// A button's name. `others`: the words the window's other elements say, where a caller's name is found.
std::wstring masked(std::wstring_view name, const std::set<std::wstring>& others) {
    std::wstring out;
    for (const auto& word : words(name)) {
        const auto is = [&](const wchar_t* w) { return word == w; };
        if (!out.empty()) out += L' ';
        if (std::ranges::any_of(kCallWords, is) || std::ranges::any_of(kPlainWords, is)) out += word;
        else if (others.contains(word)) out += L"<name>";
        else out += std::format(L"<word:{}>", word.size());
    }
    return out;
}

bool aboutCalls(std::wstring_view name) {
    const std::wstring all = lower(std::wstring(name));
    return std::ranges::any_of(kCallWords, [&](const wchar_t* w) { return all.find(w) != all.npos; });
}

// a class or an id as the app set it, but in one line and without long numbers (phone numbers, users' ids)
std::wstring plain(std::wstring_view s) {
    std::wstring out;
    for (size_t i = 0; i < s.size() && out.size() < 200;) {
        size_t end = i;
        while (end < s.size() && iswdigit(s[end])) ++end;
        if (end == i) out += s[i] < L' ' ? L' ' : s[i], ++i;
        else out += end - i >= 6 ? std::wstring(L"#") : std::wstring(s.substr(i, end - i)), i = end;
    }
    return out.empty() ? L"-" : out;
}

int selftest() {
    int failures = 0;
    const auto check = [&](const char* what, const std::wstring& got, const wchar_t* wanted) {
        if (got == wanted) return;
        ++failures;
        printf("FAIL %s: got \"%ls\"\n", what, got.c_str());
    };
    const std::set<std::wstring> others{ L"ana", L"lucia", L"jo\u00e3o", L"voice", L"call" };
    check("a caller's name", masked(L"Accept call from Ana Lucia", others), L"accept call from <name> <name>");
    check("a name not seen elsewhere", masked(L"Accept call from Ana Lucia", {}), L"accept call from <word:3> <word:5>");
    check("Portuguese", masked(L"Aceitar liga\u00e7\u00e3o de Jo\u00e3o", others), L"aceitar liga\u00e7\u00e3o de <name>");
    check("capitals beyond ASCII", masked(L"ACEITAR LIGA\u00c7\u00c3O", {}), L"aceitar liga\u00e7\u00e3o");
    check("empty", masked(L"", others), L"");
    check("only an emoji", masked(L"\U0001F4DE", others), L"");
    check("a no-break space", masked(L"Decline\u00a0call", {}), L"decline call");
    check("a number", masked(L"Call +55 11 91234-5678", {}), L"call");
    check("an initial", masked(L"Answer J. Silva", {}), L"answer <word:1> <word:5>");
    check("a harmless word that others say too", masked(L"Voice call", others), L"voice call");
    check("an id with a user's number", plain(L"chat-messages-123456789012345678-x"), L"chat-messages-#-x");
    check("a phone number's address", plain(L"5511912345678@c.us"), L"#@c.us");
    check("a short number stays", plain(L"button__67645\n"), L"button__67645 ");
    check("nothing", plain(L""), L"-");
    printf(failures ? "selftest: %d failed\n" : "selftest: ok\n", failures);
    return failures != 0;
}

// ====================================================================== the log

HANDLE logFile = INVALID_HANDLE_VALUE;
ULONGLONG started = 0;
std::mutex logMutex;

void say(const std::wstring& text) {
    std::lock_guard lock(logMutex);
    const std::wstring line = std::format(L"{} {}\r\n", GetTickCount64() - started, text);
    std::string utf8(line.size() * 3, '\0');
    DWORD bytes = WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
    WriteFile(logFile, utf8.data(), bytes, &bytes, nullptr);   // no buffer of ours: flushed at once
}

// ====================================================================== the programs watched

const wchar_t* const kToasts = L"ShellExperienceHost.exe";

struct Program {
    std::wstring label;
    int app;       // index in `watched`
    bool own;      // false: a web view that draws for the app
};
std::vector<std::wstring> watched;    // set before any thread starts
std::mutex programsMutex;             // the main thread alone writes `programs`; the others read it under this
std::map<DWORD, Program> programs;    // those that run, by process id

bool isToasts(int app) { return !_wcsicmp(watched[app].c_str(), kToasts); }

std::map<DWORD, Program> runningNow() {
    std::map<DWORD, std::pair<DWORD, std::wstring>> all;   // process id: parent, name
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e)) all[e.th32ProcessID] = { e.th32ParentProcessID, e.szExeFile };
    CloseHandle(snap);
    const auto index = [](const std::wstring& name) {
        for (int i = 0; i < static_cast<int>(watched.size()); ++i)
            if (!_wcsicmp(name.c_str(), watched[i].c_str())) return i;
        return -1;
    };
    std::map<DWORD, Program> found;
    for (const auto& [pid, one] : all) {
        const auto& [parent, name] = one;
        if (const int i = index(name); i >= 0) found[pid] = { name, i, true };
        else if (!_wcsicmp(name.c_str(), L"msedgewebview2.exe")) {   // an app's web content, sound and pop-ups may be theirs
            DWORD up = parent;
            for (int step = 0; step < 8 && all.contains(up); ++step, up = all[up].first)
                if (const int app = index(all[up].second); app >= 0) {
                    found[pid] = { name + L" of " + all[up].second, app, false };
                    break;
                }
        }
    }
    return found;
}

// every top-level window there is; EnumWindows is known to leave some of the shell's out
template <class F> void forTopLevel(F each) {
    HWND h = nullptr;
    for (int i = 0; i < 20000 && (h = FindWindowExW(nullptr, h, nullptr, nullptr)) != nullptr; ++i) each(h);
}

unsigned number(HWND h) { return static_cast<unsigned>(reinterpret_cast<uintptr_t>(h)); }

std::wstring classOf(HWND h) {
    wchar_t name[256]{};
    if (h) GetClassNameW(h, name, 256);
    return plain(name);
}

DWORD cloakOf(HWND h) {
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return cloaked;
}

// ====================================================================== UI Automation

struct Element {
    int depth = 0;
    CONTROLTYPEID type = 0;
    std::wstring cls, id, framework, name;   // the name is written only of a button, and masked
    int pid = 0;
    bool enabled = false, offscreen = false, invoke = false;
    LONG width = 0, height = 0;
};

struct Uia {   // one for each thread that looks
    com_ptr<IUIAutomation2> a;
    com_ptr<IUIAutomationCacheRequest> cache;
    com_ptr<IUIAutomationTreeWalker> walker;
    bool open() {
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(a.put())))) return false;
        a->put_ConnectionTimeout(2000);
        a->put_TransactionTimeout(2000);
        if (FAILED(a->CreateCacheRequest(cache.put())) || FAILED(a->get_ControlViewWalker(walker.put()))) return false;
        for (const PROPERTYID p : { UIA_ControlTypePropertyId, UIA_ClassNamePropertyId, UIA_AutomationIdPropertyId, UIA_FrameworkIdPropertyId,
                 UIA_ProcessIdPropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId, UIA_BoundingRectanglePropertyId,
                 UIA_IsInvokePatternAvailablePropertyId, UIA_NamePropertyId })
            cache->AddProperty(p);
        return true;
    }
};

Element readElement(IUIAutomationElement* e, int depth) {
    Element out;
    out.depth = depth;
    const auto text = [&](auto get) {
        BSTR b = nullptr;
        (e->*get)(&b);
        std::wstring s = b ? std::wstring(b, SysStringLen(b)) : std::wstring();
        SysFreeString(b);
        return s;
    };
    out.cls = text(&IUIAutomationElement::get_CachedClassName);
    out.id = text(&IUIAutomationElement::get_CachedAutomationId);
    out.framework = text(&IUIAutomationElement::get_CachedFrameworkId);
    out.name = text(&IUIAutomationElement::get_CachedName);
    e->get_CachedControlType(&out.type);
    e->get_CachedProcessId(&out.pid);
    BOOL enabled = FALSE, offscreen = FALSE;
    e->get_CachedIsEnabled(&enabled);
    e->get_CachedIsOffscreen(&offscreen);
    out.enabled = enabled != FALSE, out.offscreen = offscreen != FALSE;
    VARIANT v{};
    e->GetCachedPropertyValue(UIA_IsInvokePatternAvailablePropertyId, &v);
    out.invoke = v.vt == VT_BOOL && v.boolVal;
    VariantClear(&v);
    RECT r{};
    e->get_CachedBoundingRectangle(&r);
    out.width = r.right - r.left, out.height = r.bottom - r.top;
    return out;
}

const wchar_t* typeName(CONTROLTYPEID type) {
    static const wchar_t* const names[] = { L"Button", L"Calendar", L"CheckBox", L"ComboBox", L"Edit", L"Hyperlink", L"Image", L"ListItem",
        L"List", L"Menu", L"MenuBar", L"MenuItem", L"ProgressBar", L"RadioButton", L"ScrollBar", L"Slider", L"Spinner", L"StatusBar", L"Tab",
        L"TabItem", L"Text", L"ToolBar", L"ToolTip", L"Tree", L"TreeItem", L"Custom", L"Group", L"Thumb", L"DataGrid", L"DataItem",
        L"Document", L"SplitButton", L"Window", L"Pane", L"Header", L"HeaderItem", L"Table", L"TitleBar", L"Separator", L"SemanticZoom", L"AppBar" };
    const int i = type - UIA_ButtonControlTypeId;
    return i >= 0 && i < static_cast<int>(std::size(names)) ? names[i] : L"?";
}

std::wstring programName(DWORD pid) {
    wchar_t path[MAX_PATH]{};
    DWORD length = MAX_PATH;
    const HANDLE program = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    const bool got = program && QueryFullProcessImageNameW(program, 0, path, &length);
    if (program) CloseHandle(program);
    const wchar_t* slash = wcsrchr(path, L'\\');
    return got && slash ? slash + 1 : L"?";
}

std::wstring describe(const Element& e, const std::set<std::wstring>& others) {
    const std::wstring name = e.type == UIA_ButtonControlTypeId ? L" name=\"" + masked(e.name, others) + L"\"" : L"";
    return std::format(L"{} class={} id={} fw={} proc={} en={} off={} size={}x{} invoke={} len={}{}", typeName(e.type), plain(e.cls), plain(e.id),
        plain(e.framework), programName(e.pid), int(e.enabled), int(e.offscreen), e.width, e.height, int(e.invoke), e.name.size(), name);
}

// the window's tree, at most 1500 elements, 40 deep and 3 s
void walk(Uia& u, HWND h, DWORD after) {
    const ULONGLONG from = GetTickCount64();
    com_ptr<IUIAutomationElement> root;
    const HRESULT got = u.a->ElementFromHandleBuildCache(h, u.cache.get(), root.put());
    if (!root) return say(std::format(L"walk {:X} +{}ms: no element, {:08X}", number(h), after, static_cast<unsigned>(got)));
    std::vector<Element> all;
    bool cut = false;
    const auto down = [&](auto& self, IUIAutomationElement* e, int depth) -> void {
        all.push_back(readElement(e, depth));
        com_ptr<IUIAutomationElement> child;
        if (depth < 40) u.walker->GetFirstChildElementBuildCache(e, u.cache.get(), child.put());
        while (child) {
            if (all.size() >= 1500 || GetTickCount64() - from >= 3000) {
                cut = true;
                return;
            }
            self(self, child.get(), depth + 1);
            com_ptr<IUIAutomationElement> next;
            u.walker->GetNextSiblingElementBuildCache(child.get(), u.cache.get(), next.put());
            child = std::move(next);
        }
    };
    down(down, root.get(), 0);
    std::set<std::wstring> others;
    for (const auto& e : all)
        if (e.type != UIA_ButtonControlTypeId)
            for (auto& word : words(e.name))
                if (word.size() >= 2) others.insert(std::move(word));
    say(std::format(L"walk {:X} +{}ms: {} elements in {} ms{}", number(h), after, all.size(), GetTickCount64() - from, cut ? L", cut short" : L""));
    for (const auto& e : all) say(std::format(L"  {:X} d={} {}", number(h), e.depth, describe(e, others)));
}

std::mutex walkingMutex;
std::set<HWND> walking;

// Chromium builds its tree only after it was first asked, so a window is walked four times.
void startWalk(HWND h, bool toast) {
    {
        std::lock_guard lock(walkingMutex);
        if (!walking.insert(h).second) return;
    }
    std::thread([h, toast] {
        const ULONGLONG from = GetTickCount64();
        if (Uia u; u.open())
            for (const DWORD after : { 100, 500, 1500, 4000 }) {
                if (const ULONGLONG t = GetTickCount64(); t < from + after) Sleep(static_cast<DWORD>(from + after - t));
                if (!IsWindow(h)) break;
                if (!toast || !cloakOf(h)) walk(u, h, after);
            }
        std::lock_guard lock(walkingMutex);
        walking.erase(h);
    }).detach();
}

// ====================================================================== top-level windows

struct Window {
    std::wstring process;
    int app = 0;
    LONG width = 0, height = 0;
    bool visible = false, iconic = false, shown = false;
    DWORD cloaked = 0;
};
std::map<HWND, Window> windows;   // of the programs watched; the main thread's alone

const wchar_t* eventName(DWORD event) {
    switch (event) {
    case EVENT_SYSTEM_ALERT: return L"ALERT";
    case EVENT_SYSTEM_FOREGROUND: return L"FOREGROUND";
    case EVENT_OBJECT_SHOW: return L"SHOW";
    case EVENT_OBJECT_HIDE: return L"HIDE";
    case EVENT_OBJECT_LOCATIONCHANGE: return L"SIZE";
    case EVENT_OBJECT_CLOAKED: return L"CLOAKED";
    case EVENT_OBJECT_UNCLOAKED: return L"UNCLOAKED";
    default: return L"LOOK";   // no event: seen by looking
    }
}

// What became of one window. `event` 0: it was looked at, and is written only if something changed.
void note(HWND h, DWORD event, bool atStart) {
    const auto old = windows.find(h);
    if (event == EVENT_OBJECT_DESTROY) {
        if (old != windows.end()) say(std::format(L"win DESTROY {} hwnd={:X}", old->second.process, number(h))), windows.erase(old);
        return;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    const auto program = programs.find(pid);
    if (program == programs.end() || GetAncestor(h, GA_PARENT) != GetDesktopWindow()) return;
    const bool known = old != windows.end(), toast = isToasts(program->second.app);
    RECT r{};
    GetWindowRect(h, &r);
    Window now{ program->second.label, program->second.app, r.right - r.left, r.bottom - r.top, IsWindowVisible(h) != FALSE, IsIconic(h) != FALSE, false, cloakOf(h) };
    now.shown = !now.cloaked && (toast || (now.visible && !now.iconic));
    const bool resized = known && (now.width != old->second.width || now.height != old->second.height);
    const bool same = known && !resized && now.visible == old->second.visible && now.iconic == old->second.iconic && now.cloaked == old->second.cloaked;
    if ((!event && same) || (event == EVENT_OBJECT_LOCATIONCHANGE && known && !resized)) return;
    const bool wasShown = known && old->second.shown;
    const std::wstring cls = classOf(h);
    const LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    say(std::format(L"win {} {} hwnd={:X} class={} at={},{} size={}x{} style={:08X} ex={:08X} topmost={} min={} cloaked={} visible={} owner={} fg={} dpi={}",
        eventName(event), now.process, number(h), cls, r.left, r.top, now.width, now.height, static_cast<unsigned>(GetWindowLongW(h, GWL_STYLE)),
        static_cast<unsigned>(ex), int((ex & WS_EX_TOPMOST) != 0), int(now.iconic), now.cloaked, int(now.visible), classOf(GetWindow(h, GW_OWNER)),
        int(GetForegroundWindow() == h), GetDpiForWindow(h)));
    windows[h] = now;
    // walked: a toast window while uncloaked; an app's window that appears after the start, or a small one
    const bool little = now.width < 900 && now.height < 700;
    const bool appeared = !wasShown && !atStart;
    if (now.shown && (event == EVENT_SYSTEM_ALERT || (toast ? !wasShown && cls == L"Windows.UI.Core.CoreWindow" : appeared || (little && (atStart || resized))))) startWalk(h, toast);
}

void lookAtWindows(bool atStart) {
    forTopLevel([&](HWND h) { note(h, 0, atStart); });
    std::erase_if(windows, [](const auto& one) {
        const bool gone = !IsWindow(one.first);
        if (gone) say(std::format(L"win GONE {} hwnd={:X}", one.second.process, number(one.first)));
        return gone;
    });
}

void CALLBACK happened(HWINEVENTHOOK, DWORD event, HWND h, LONG object, LONG child, DWORD, DWORD) {
    if (!h) return;
    if (event == EVENT_SYSTEM_ALERT) h = GetAncestor(h, GA_ROOT);
    else if (object != OBJID_WINDOW || child != CHILDID_SELF) return;
    note(h, event, false);
}

// which of the programs run; each process gets its own hooks
void scanPrograms() {
    static std::map<DWORD, std::vector<HWINEVENTHOOK>> hooks;
    constexpr std::pair<DWORD, DWORD> kEvents[] = { { EVENT_SYSTEM_ALERT, EVENT_SYSTEM_FOREGROUND }, { EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE },
        { EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE }, { EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED } };
    auto now = runningNow();
    for (const auto& [pid, program] : programs)
        if (!now.contains(pid)) {
            say(std::format(L"ended {} pid={}", program.label, pid));
            for (const HWINEVENTHOOK hook : hooks[pid]) UnhookWinEvent(hook);
            hooks.erase(pid);
        }
    for (const auto& [pid, program] : now)
        if (!programs.contains(pid)) {
            for (const auto& [first, last] : kEvents)
                if (const HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, happened, pid, 0, WINEVENT_OUTOFCONTEXT)) hooks[pid].push_back(hook);
            say(std::format(L"runs {} pid={} hooks={}", program.label, pid, hooks[pid].size()));
        }
    std::lock_guard lock(programsMutex);
    programs = std::move(now);
}

// ====================================================================== an app's main window, also when it is away

// The largest of the app's titled windows that no other owns. Hidden and minimised ones count, by the size they come
// back to. Of the title only whether there is one is asked.
HWND mainWindow(int app) {
    std::set<DWORD> pids;
    {
        std::lock_guard lock(programsMutex);
        for (const auto& [pid, program] : programs)
            if (program.app == app && program.own) pids.insert(pid);
    }
    HWND best = nullptr;
    LONG area = 0;
    forTopLevel([&](HWND h) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t first[2];
        WINDOWPLACEMENT place{};
        place.length = sizeof place;
        if (!pids.contains(pid) || GetWindow(h, GW_OWNER) || InternalGetWindowText(h, first, 2) <= 0 || !GetWindowPlacement(h, &place)) return;
        const RECT& r = place.rcNormalPosition;
        if (const LONG size = (r.right - r.left) * (r.bottom - r.top); size > area) area = size, best = h;
    });
    return best;
}

// from the desktop down to the button's parent: kinds, classes and ids only
std::wstring chain(Uia& u, const com_ptr<IUIAutomationElement>& button) {
    std::wstring all;
    com_ptr<IUIAutomationElement> at = button;
    for (int i = 0; i < 40; ++i) {
        com_ptr<IUIAutomationElement> up;
        if (FAILED(u.walker->GetParentElementBuildCache(at.get(), u.cache.get(), up.put())) || !up) break;
        const Element e = readElement(up.get(), 0);
        all = std::format(L"{}[{},{}]", typeName(e.type), plain(e.cls), plain(e.id)) + (all.empty() ? L"" : L" > ") + all;
        at = std::move(up);
    }
    return all;
}

// Once a second: the main window's buttons that may be about a call, written as they come and go.
void lookAtMain(int app) {
    Uia u;
    com_ptr<IUIAutomationCondition> isButton;
    VARIANT kind{};
    kind.vt = VT_I4, kind.lVal = UIA_ButtonControlTypeId;
    if (!u.open() || FAILED(u.a->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, isButton.put()))) return say(L"main: no UI Automation");
    const std::wstring& name = watched[app];
    std::wstring state;
    std::map<std::wstring, std::wstring> last;   // by identity: what was written of it
    int before = -1;
    HRESULT failed = S_OK;
    for (;; Sleep(1000)) {
        const HWND h = mainWindow(app);
        const std::wstring is = !h ? std::wstring(L"none") : std::format(L"hwnd={:X} class={} visible={} min={} cloaked={}", number(h), classOf(h),
            int(IsWindowVisible(h) != FALSE), int(IsIconic(h) != FALSE), cloakOf(h));
        if (is != state) say(std::format(L"main {}: {}", name, state = is));

        const ULONGLONG from = GetTickCount64();
        com_ptr<IUIAutomationElement> root;
        com_ptr<IUIAutomationElementArray> found;
        HRESULT result = h ? u.a->ElementFromHandle(h, root.put()) : S_OK;
        if (root) result = root->FindAllBuildCache(TreeScope_Descendants, isButton.get(), u.cache.get(), found.put());
        const ULONGLONG took = GetTickCount64() - from;
        if (result != failed) say(std::format(L"main {}: look ended {:08X} after {} ms", name, static_cast<unsigned>(failed = result), took));
        if (FAILED(result)) continue;   // not seen is not gone
        int count = 0;
        if (found) found->get_Length(&count);
        if (before < 0 || (before == 0) != (count == 0)) say(std::format(L"main {}: {} buttons, look took {} ms", name, count, took));
        before = count;

        std::map<std::wstring, std::wstring> now;
        for (int i = 0; i < count; ++i) {
            com_ptr<IUIAutomationElement> one;
            if (FAILED(found->GetElement(i, one.put()))) continue;
            const Element e = readElement(one.get(), 0);
            if (!aboutCalls(e.name)) continue;
            std::wstring key = masked(e.name, {}) + L'|' + e.cls + L'|' + e.id;
            SAFEARRAY* ids = nullptr;
            if (SUCCEEDED(one->GetRuntimeId(&ids)) && ids) {
                LONG top = -1;
                SafeArrayGetUBound(ids, 1, &top);
                for (LONG at = 0; at <= top; ++at) {
                    int part = 0;
                    SafeArrayGetElement(ids, &at, &part);
                    key += L'.' + std::to_wstring(part);
                }
                SafeArrayDestroy(ids);
            }
            const std::wstring& text = now[key] = describe(e, {});
            if (!last.contains(key)) say(std::format(L"main {} + {} | chain {} | look took {} ms", name, text, chain(u, one), took));
        }
        for (const auto& [key, text] : last)
            if (!now.contains(key)) say(std::format(L"main {} - {}", name, text));
        last = std::move(now);
    }
}

// ====================================================================== the apps' sound

void listenToAudio() {
    com_ptr<IMMDeviceEnumerator> devices;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.put())))) return say(L"audio: no devices");
    struct Sound { bool active = false, heard = false; };
    std::map<std::wstring, Sound> sounds;   // by program
    for (;; Sleep(250)) {
        std::map<std::wstring, std::pair<bool, float>> now;   // program: active, loudest
        for (const ERole role : { eConsole, eCommunications }) {   // the default output, and the one a call may take
            com_ptr<IMMDevice> device;
            com_ptr<IAudioSessionManager2> manager;
            com_ptr<IAudioSessionEnumerator> sessions;
            int count = 0;
            if (FAILED(devices->GetDefaultAudioEndpoint(eRender, role, device.put())) ||
                FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void())) ||
                FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&count))) continue;
            for (int i = 0; i < count; ++i) {
                com_ptr<IAudioSessionControl> session;
                if (FAILED(sessions->GetSession(i, session.put()))) continue;
                const auto more = session.try_as<IAudioSessionControl2>();
                DWORD pid = 0;
                if (!more || FAILED(more->GetProcessId(&pid))) continue;
                std::wstring program;
                {
                    std::lock_guard lock(programsMutex);
                    if (const auto it = programs.find(pid); it != programs.end() && !isToasts(it->second.app)) program = it->second.label;
                }
                if (program.empty()) continue;
                AudioSessionState state = AudioSessionStateInactive;
                session->GetState(&state);
                auto& [active, loudest] = now[program];
                active |= state == AudioSessionStateActive;
                float peak = 0;
                if (const auto meter = session.try_as<IAudioMeterInformation>(); meter && SUCCEEDED(meter->GetPeakValue(&peak))) loudest = std::max(loudest, peak);
            }
        }
        for (const auto& [program, one] : now)
            if (sounds.try_emplace(program).second && !one.first) say(std::format(L"audio {} inactive", program));
        for (auto& [program, sound] : sounds) {
            const auto it = now.find(program);
            const bool active = it != now.end() && it->second.first;
            if (active != sound.active) say(std::format(L"audio {} {}", program, active ? L"active" : L"inactive")), sound = { active, false };
            if (!sound.heard && it != now.end() && it->second.second > 0) say(std::format(L"audio {} peak above 0", program)), sound.heard = true;
        }
    }
}

// ====================================================================== notifications, heard as src\whatsapp.cpp does

constexpr ULONG64 kStates[] = { 0x0D83063EA3BC1035, 0x0D83063EA3B8D035 };
using Heard = LONG(NTAPI*)(ULONG64, ULONG, void*, void* event, const void*, ULONG);
using Subscribe = LONG(NTAPI*)(void** subscription, ULONG64 state, ULONG stamp, Heard, void* event, const void*, ULONG, ULONG);

LONG NTAPI heard(ULONG64, ULONG, void*, void* event, const void*, ULONG) {
    SetEvent(event);
    return 0;
}

std::atomic<bool> newToast = false;   // for the main thread: walk the toast window again

// Of a notification: its program, its number, and how long each of its texts is. Never a text.
void listenToToasts() {
    using namespace winrt::Windows::UI::Notifications;
    using namespace winrt::Windows::UI::Notifications::Management;
    using Key = std::pair<uint32_t, long long>;   // its number and when it was made
    try {
        const auto listener = UserNotificationListener::Current();
        const auto access = listener.GetAccessStatus();   // never asked for: that would prompt
        say(std::format(L"toasts: access {} (1 is allowed)", static_cast<int>(access)));
        if (access != UserNotificationListenerAccessStatus::Allowed) return;
        const HANDLE added = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const auto subscribe = reinterpret_cast<Subscribe>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlSubscribeWnfStateChangeNotification")));
        for (const ULONG64 state : kStates) {
            void* subscription = nullptr;
            if (subscribe) subscribe(&subscription, state, 0, heard, added, nullptr, 0, 0);
        }
        std::map<Key, std::wstring> seen;   // the program of each
        std::set<Key> arrived;   // since the start
        bool first = true;                  // what lies there at the start is no news
        for (;;) {
            // also without being told, every 2 s: a toast's going, and one that Windows did not tell of
            const bool spoke = WaitForSingleObject(added, 2000) == WAIT_OBJECT_0;
            if (spoke) Sleep(200);
            try {
                const auto asking = listener.GetNotificationsAsync(NotificationKinds::Toast);
                if (asking.wait_for(std::chrono::seconds(5)) != winrt::Windows::Foundation::AsyncStatus::Completed) {
                    asking.Cancel();
                    continue;
                }
                std::map<Key, std::wstring> now;
                for (const auto& n : asking.GetResults())
                    try {
                        const Key key{ n.Id(), n.CreationTime().time_since_epoch().count() };
                        std::wstring app = L"?";
                        if (const auto from = n.AppInfo()) app = from.AppUserModelId();
                        app.erase(0, app.rfind(L'\\') + 1);   // no folders: a path may hold the user's name
                        now.emplace(key, app);
                        if (first || seen.contains(key)) continue;
                        std::wstring lengths;
                        int texts = 0;
                        if (const auto content = n.Notification())
                            if (const auto visual = content.Visual())
                                for (const auto& binding : visual.Bindings())
                                    for (const auto& text : binding.GetTextElements()) lengths += std::format(L" {}", text.Text().size()), ++texts;
                        say(std::format(L"toast appeared ({}) app={} number={} texts={} lengths:{}", spoke ? L"Windows told" : L"found by looking",
                            app, key.first, texts, lengths));
                        arrived.insert(key);
                        newToast = true;
                    } catch (const winrt::hresult_error&) {}   // one of a program that is gone
                for (const auto& [key, app] : seen)
                    if (!now.contains(key) && arrived.erase(key)) say(std::format(L"toast gone app={} number={}", app, key.first));
                seen = std::move(now);
                first = false;
            } catch (const winrt::hresult_error& e) {
                say(std::format(L"toasts: {:08X}", static_cast<unsigned>(e.code().value)));
            }
        }
    } catch (const winrt::hresult_error& e) {
        say(std::format(L"toasts: no listener, {:08X}", static_cast<unsigned>(e.code().value)));
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && std::wstring_view(argv[1]) == L"--selftest") return selftest();
    double minutes = 30;
    for (int i = 2; i < argc; ++i)
        if (std::wstring_view(argv[i]) == L"--watch" && i + 1 < argc) watched.push_back(argv[++i]);
        else minutes = _wtof(argv[i]);
    if (argc < 2 || minutes <= 0) {
        puts("call_probe <log file> [minutes] [--watch name.exe]...  |  call_probe --selftest");
        return 2;
    }
    if (watched.empty()) watched = { L"WhatsApp.Root.exe", L"Discord.exe", kToasts };

    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
    limit.JobMemoryLimit = 300 << 20;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit) || !AssignProcessToJobObject(job, GetCurrentProcess())) {
        puts("call_probe: no memory limit to be had, not run");
        return 2;
    }
    logFile = CreateFileW(argv[1], FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (logFile == INVALID_HANDLE_VALUE) {
        puts("call_probe: the log file cannot be written");
        return 2;
    }
    const std::wstring stopFile = std::wstring(argv[1]) + L".stop";
    DeleteFileW(stopFile.c_str());   // one left from the last time
    CO_MTA_USAGE_COOKIE mta{};
    CoIncrementMTAUsage(&mta);       // every thread may use COM from here on
    started = GetTickCount64();
    std::wstring all;
    for (const auto& name : watched) all += L" " + name;
    say(std::format(L"start, minutes={}, watching:{}", minutes, all));
    wprintf(L"call_probe: logging to %ls\n", argv[1]);
    fflush(stdout);

    scanPrograms();
    for (int i = 0; i < static_cast<int>(watched.size()); ++i)
        if (std::ranges::none_of(programs, [&](const auto& one) { return one.second.app == i; })) say(std::format(L"not running: {}", watched[i]));
    lookAtWindows(true);
    std::thread(listenToAudio).detach();
    for (int i = 0; i < static_cast<int>(watched.size()); ++i)
        if (!isToasts(i)) std::thread(lookAtMain, i).detach();
        else std::thread(listenToToasts).detach();

    const wchar_t* why = L"time is up";
    for (ULONGLONG scan = 0, look = 0, stop = 0; GetTickCount64() - started < minutes * 60000;) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);   // the hooks are called in here
        const ULONGLONG t = GetTickCount64();
        if (t >= scan) scanPrograms(), scan = t + 2000;
        if (t >= look) lookAtWindows(false), look = t + 250;
        if (newToast.exchange(false))
            for (const auto& [h, window] : windows)
                if (isToasts(window.app) && window.shown && classOf(h) == L"Windows.UI.Core.CoreWindow") startWalk(h, true);
        if (t >= stop) {
            if (GetFileAttributesW(stopFile.c_str()) != INVALID_FILE_ATTRIBUTES) {
                why = L"stop file";
                break;
            }
            stop = t + 1000;
        }
    }
    say(std::format(L"end: {}", why));
    puts("call_probe: ended");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);   // itself: threads may still wait inside another program's answer
}
