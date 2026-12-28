// Which monitor the island is on: the window, the program and the settings, with made-up monitors that lie outside the
// real desk. Real windows, on no screen; the pointer, the keys, Windows' word on full screen, and the WM_DPICHANGED that
// Windows sends from inside SetWindowPos are made up too, and nothing takes the focus. One line per check, exit code 1
// on any failure. Its settings are under build\screens\.
#include "app.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#pragma comment(lib, "user32.lib")

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    failures += !ok;
}

// ---------- the made-up desk ----------
std::vector<Screen> desk;
std::vector<Screen> madeUp() { return desk; }
// A: the main one, 96 DPI. B right of it and higher, 144. C right of that, 120.
const Screen A{ { -9000, -5000, -7400, -4100 }, 96, L"\\\\?\\DISPLAY#AAA#1", true };
const Screen B{ { -7400, -5200, -5480, -4120 }, 144, L"\\\\?\\DISPLAY#BBB#2", false };
const Screen C{ { -5480, -5000, -3880, -4100 }, 120, L"\\\\?\\DISPLAY#CCC#3", false };

// Nothing is put on the real screen: not one made-up monitor may touch it, and placeStub ends the program before any
// window of ours would be seen there, whatever the code under test asks for.
bool onRealDesk(const RECT& r) {
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const RECT real{ x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN) };
    RECT both;
    return IntersectRect(&both, &real, &r) != 0;
}
void use(std::vector<Screen> screens) {
    for (const Screen& m : screens) {
        if (!onRealDesk(m.area)) continue;
        printf("FAIL a made-up monitor lies on the real desk: nothing more is run\n");
        std::exit(1);
    }
    desk = std::move(screens);
}
Screen moved(Screen m, int left, int top) {
    OffsetRect(&m.area, left - m.area.left, top - m.area.top);
    return m;
}

// ---------- what Windows would say ----------
POINT cursorAt{ -8000, -4400 };
BOOL WINAPI cursorStub(LPPOINT p) { *p = cursorAt; return TRUE; }
SHORT WINAPI keyStub(int) { return 0; }
QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
HRESULT WINAPI stateStub(QUERY_USER_NOTIFICATION_STATE* q) { *q = state; return S_OK; }
// A window put on a monitor of another scale is told so before SetWindowPos returns. Windows does not do it for our
// monitors, which it does not have.
BOOL (WINAPI* realPlace)(HWND, HWND, int, int, int, int, UINT);
std::map<HWND, UINT> dpiOf;
BOOL WINAPI placeStub(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    RECT to;
    GetWindowRect(h, &to);
    if (!(flags & SWP_NOMOVE)) OffsetRect(&to, x - to.left, y - to.top);
    if (!(flags & SWP_NOSIZE)) to.right = to.left + cx, to.bottom = to.top + cy;
    if (((flags & SWP_SHOWWINDOW) || IsWindowVisible(h)) && onRealDesk(to)) {
        printf("FAIL a window would have been seen on the real screen at %ld, %ld: nothing more is run\n", to.left, to.top);
        std::exit(1);
    }
    const BOOL done = realPlace(h, after, x, y, cx, cy, flags);
    wchar_t cls[16] = L"";
    GetClassNameW(h, cls, 16);
    if ((flags & SWP_NOMOVE) || wcscmp(cls, L"CarmonaIsland")) return done;
    const POINT middle{ x + cx / 2, y + cy / 2 };
    for (const Screen& m : desk)
        if (PtInRect(&m.area, middle) && dpiOf[h] != m.dpi) {
            dpiOf[h] = m.dpi;
            SendMessageW(h, WM_DPICHANGED, MAKEWPARAM(m.dpi, m.dpi), 0);
        }
    return done;
}

// Points this program's import of a function somewhere else and returns where it pointed before.
void* redirect(const char* function, void* to) {
    BYTE* const base = (BYTE*)GetModuleHandleW(nullptr);
    const auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto* dll = (const IMAGE_IMPORT_DESCRIPTOR*)(base + imports); dll->Name; dll++) {
        auto* name = (const IMAGE_THUNK_DATA*)(base + dll->OriginalFirstThunk);
        for (auto* slot = (IMAGE_THUNK_DATA*)(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) || strcmp(((const IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData))->Name, function)) continue;
            void* const before = (void*)slot->u1.Function;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = (ULONGLONG)to;
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            return before;
        }
    }
    abort();
}

// ---------- looking at the windows ----------
void pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    do {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(5);
    } while (GetTickCount64() < end);
}
int middleOf(const Screen& m) { return m.area.left + (m.area.right - m.area.left) / 2; }
POINT spot(const Screen& m, float s, float x, float y) { return { middleOf(m) + std::lround(x * s), m.area.top + std::lround(y * s) }; }
// the picture window at the middle of the top edge of m, and the input window round the slim pill there
bool liesOn(const Window& w, const Screen& m, float s) {
    RECT picture, input;
    GetWindowRect(w.picture(), &picture);
    GetWindowRect(w.input(), &input);
    return picture.top == m.area.top && std::abs((picture.left + picture.right) / 2 - middleOf(m)) <= 1 &&
           std::abs(input.top - spot(m, s, 0, 11.3f).y) <= 1 && std::abs((input.left + input.right) / 2 - middleOf(m)) <= 2;
}
// to our own window, at a point of the desk
void send(HWND h, UINT message, POINT at) {
    RECT r;
    GetWindowRect(h, &r);
    SendMessageW(h, message, 0, MAKELPARAM(at.x - r.left, at.y - r.top));
}

Frame pill() {
    Frame f;
    f.look = Look::Slim, f.front = Front::Music;
    f.left = -96.5f, f.top = 11.3f, f.w = 193, f.h = 36.7f, f.rTop = f.rBottom = 18.35f;
    return f;
}

// ---------- the window ----------
struct Heard {
    int count = 0, at = -9, redraws = 0;
    bool full = false;
    POINTFLOAT point{};
    POINT menu{};
    Events events() {
        Events e;
        e.screens = [this](int n, int i) { count = n, at = i; };
        e.redraw = [this](float) { ++redraws; };
        e.fullScreen = [this](bool on) { full = on; };
        e.move = [this](float x, float y) { point = { x, y }; };
        e.wheel = [this](float x, float y, int) { point = { x, y }; };
        e.menu = [this](int x, int y) { menu = { x, y }; };
        return e;
    }
};

void theWindow() {
    dpiOf.clear();
    use({ C, A, B });   // Windows lists them in no order
    Heard heard;
    Window w(heard.events());
    w.update(pill());
    pump(350);
    check(liesOn(w, A, 1) && w.pxPerDip() == 1, "never chosen: the main monitor, in its scale");
    check(heard.count == 3 && heard.at == 0, "three monitors, the island on the first from the left");
    check(w.screenName(0) == A.name && w.screenName(1) == B.name && w.screenName(2) == C.name && w.screenName(3).empty() && w.screenName(-1).empty(),
          "their numbers go from left to right");

    int before = heard.redraws;
    w.moveTo(B.name);
    check(heard.redraws == before + 1, "a move to another scale draws everything anew once, and ends: " + std::to_string(heard.redraws - before));
    pump(350);
    check(heard.redraws == before + 1 && liesOn(w, B, 1.5f) && w.pxPerDip() == 1.5f && heard.at == 1, "the chosen one: its middle, its top, its scale");

    // a point of the desk in the island's coordinates: by every way it gets there
    const POINT p = spot(B, 1.5f, 40, 30);
    const auto right = [](POINTFLOAT got) { return std::fabs(got.x - 40) < 1 && std::fabs(got.y - 30) < 1; };
    check(right(w.local(p)), "a point of the desk in island coordinates");
    send(w.input(), WM_MOUSEMOVE, p);
    check(right(heard.point), "the mouse's move");
    heard.point = {};
    SendMessageW(w.input(), WM_MOUSEWHEEL, MAKEWPARAM(0, 120), MAKELPARAM(p.x, p.y));
    check(right(heard.point), "the wheel");
    send(w.input(), WM_RBUTTONUP, p);
    check(heard.menu.x == p.x && heard.menu.y == p.y, "a right click says where on the desk");
    check(w.local({ middleOf(B), B.area.top - 3 }).y < 0, "a point above the monitor is above the island's top");
    w.moveTo(C.name);
    pump(350);
    check(liesOn(w, C, 1.25f) && std::fabs(w.local(spot(C, 1.25f, -80, 20)).x + 80) < 1, "and on the third, at 125 %");
    w.moveTo(B.name);
    pump(350);

    before = heard.redraws;
    use({ A, C });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    pump(350);
    check(liesOn(w, A, 1) && heard.count == 2 && heard.at == 0, "the chosen one unplugged: the main one");
    use({ A, B, C });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    pump(350);
    check(liesOn(w, B, 1.5f) && heard.at == 1, "plugged in again: back on it");

    const Screen left = moved(B, -10920, -5000);
    use({ A, left, C });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    pump(350);
    check(liesOn(w, left, 1.5f) && heard.at == 0 && w.screenName(0) == B.name, "arranged anew, left of the others: it goes along and is number 1");
    const Screen under = moved(C, A.area.left, A.area.bottom);
    use({ under, A, B });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    check(w.screenName(0) == A.name && w.screenName(1) == C.name, "two with one left edge: from the top");

    // five: the first four
    const Screen D = moved({ C.area, 96, L"D", false }, -3880, -5000), E = moved({ C.area, 96, L"E", false }, -2280, -5000);
    use({ A, B, C, D, E });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    check(heard.count == 4 && heard.at == 1, "five monitors: four numbers");
    w.moveTo(E.name);
    pump(350);
    check(heard.count == 4 && heard.at == -1 && liesOn(w, E, 1), "on the fifth: none of the four numbers is it");

    // Windows may list none for a moment
    use({ A, B });
    w.moveTo(B.name);
    pump(350);
    desk.clear();
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    pump(350);
    check(liesOn(w, B, 1.5f) && heard.count == 2, "no monitor listed for a moment: it stays where it is");

    // never chosen again: the main one, also when another is made the main one
    use({ A, B });
    w.moveTo(L"");
    pump(350);
    Screen a = A, b = B;
    a.primary = false, b.primary = true;
    use({ a, b });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    pump(350);
    check(liesOn(w, B, 1.5f), "never chosen: it follows the main one");

    // the monitor's scale changed in Windows' settings
    b.dpi = 192;
    use({ a, b });
    before = heard.redraws;
    SendMessageW(w.input(), WM_DPICHANGED, MAKEWPARAM(192, 192), 0);
    pump(350);
    check(w.pxPerDip() == 2 && heard.redraws == before + 1 && liesOn(w, b, 2), "its scale changed: everything anew, once");

    // the list is read again at a right click, with or without word from Windows
    use({ A, B, C });
    send(w.input(), WM_RBUTTONUP, spot(b, 2, 0, 30));
    pump(350);
    check(heard.count == 3 && liesOn(w, A, 1), "a right click lists the monitors again");
}

void theWindowAtTheStart() {
    dpiOf.clear();
    use({ A, B, C });
    Heard heard;
    Window w(heard.events(), .8f, C.name);
    w.update(pill());
    pump(350);
    check(liesOn(w, C, 1) && w.pxPerDip() == 1 && heard.at == 2, "made with a chosen one: there, in its scale times the size");
    check(heard.redraws == 0, "and its first fit draws nothing anew: " + std::to_string(heard.redraws));
    Window* const only = &w;
    only->resize(1);
    check(w.pxPerDip() == 1.25f, "100 % there: 125 %");
}

// ---------- full screen ----------
void theRule() {
    const RECT m{ 0, 0, 1000, 800 };
    struct Case { const char* what; RECT r; DWORD style, ex; bool desktop; std::optional<bool> says; };
    const Case cases[] = {
        { "a full-screen video", m, WS_POPUP | WS_VISIBLE, WS_EX_APPWINDOW, false, true },
        { "a game, a pixel larger than the monitor", { -1, -1, 1001, 801 }, WS_POPUP, WS_EX_TOPMOST, false, true },
        { "maximised, with a taskbar below", { -8, -8, 1008, 760 }, WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, WS_EX_WINDOWEDGE, false, {} },
        { "maximised on a monitor without one", { -8, -8, 1008, 808 }, WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, WS_EX_WINDOWEDGE, false, false },
        { "maximised with a thick frame alone", m, WS_POPUP | WS_THICKFRAME, 0, false, false },
        { "maximised with a title bar alone", m, WS_CAPTION, 0, false, false },
        { "a window edge alone", m, WS_POPUP, WS_EX_WINDOWEDGE, false, false },
        { "a normal window", { 100, 100, 600, 500 }, WS_OVERLAPPEDWINDOW, WS_EX_WINDOWEDGE, false, {} },
        { "a tool window over all of it", m, WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST, false, {} },
        { "a layer the mouse goes through", m, WS_POPUP, WS_EX_LAYERED | WS_EX_TRANSPARENT, false, {} },
        { "the desktop, over all the monitors", { -1000, 0, 1000, 800 }, WS_POPUP, WS_EX_TOOLWINDOW, true, false },
        { "full screen on the monitor beside", { 1000, 0, 2000, 800 }, WS_POPUP, 0, false, {} },
        { "one pixel short", { 0, 0, 999, 800 }, WS_POPUP, 0, false, {} },
    };
    for (const Case& c : cases) check(saysFull(m, c.r, c.style, c.ex, c.desktop) == c.says, std::string("the rule: ") + c.what);
}

// real windows of our own on a made-up monitor, seen from the front as Windows has them
HWND window(const wchar_t* cls, DWORD style, DWORD ex, const RECT& r, HWND above, HWND owner) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW, wc.hInstance = GetModuleHandleW(nullptr), wc.lpszClassName = cls;
    RegisterClassW(&wc);
    // no activation and no button in the taskbar
    const HWND h = CreateWindowExW(ex | WS_EX_NOACTIVATE, cls, L"", style, 0, 0, 1, 1, owner, nullptr, wc.hInstance, nullptr);
    SetWindowPos(h, above, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return h;
}

void fullScreen() {
    dpiOf.clear();
    use({ A, B, C });
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    Heard heard;
    Window w(heard.events(), 1, B.name);
    w.update(pill());
    pump(50);
    const HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    const auto look = [&] { SendMessageW(w.input(), WM_TIMER, 1, 0); return heard.full; };
    const auto shown = [&](DWORD style, const RECT& r, HWND above = HWND_TOP, DWORD ex = 0, const wchar_t* cls = L"ScreensTest") {
        return window(cls, style, ex, r, above, owner);
    };
    check(!look(), "nothing there: no full screen");
    state = QUNS_BUSY;
    check(!look(), "full screen somewhere else on the desk: the island is left alone");
    state = QUNS_RUNNING_D3D_FULL_SCREEN;
    check(!look(), "and a game somewhere else");
    state = QUNS_PRESENTATION_MODE;
    check(look(), "presentation mode counts on every monitor");
    state = QUNS_ACCEPTS_NOTIFICATIONS;   // the owner works on another monitor: Windows says nothing of the video

    // Windows' own panels cover the whole monitor while they are open: what lies behind them decides
    struct Panel { const wchar_t* cls; std::string name; };
    for (const Panel& p : { Panel{ L"Windows.UI.Core.CoreWindow", "Start, Win+V, emoji" }, Panel{ L"XamlExplorerHostIslandWindow", "Alt+Tab, Task View" } }) {
        const HWND panel = shown(WS_POPUP, B.area, HWND_TOPMOST, 0, p.cls);
        const HWND behind = shown(WS_OVERLAPPEDWINDOW, { B.area.left + 100, B.area.top + 100, B.area.left + 700, B.area.top + 500 });
        check(panel && !look(), p.name + " over a normal window: none");
        const HWND film = shown(WS_POPUP, B.area);
        check(panel && look(), p.name + " over a full-screen window: full screen");
        DestroyWindow(film), DestroyWindow(behind), DestroyWindow(panel);
    }

    const HWND video = shown(WS_POPUP, B.area);
    check(look(), "a full-screen window on its monitor, whatever Windows says");
    const HWND normal = shown(WS_OVERLAPPEDWINDOW, { B.area.left + 100, B.area.top + 100, B.area.left + 700, B.area.top + 500 }, HWND_TOPMOST);
    check(look(), "still under a normal window");
    const HWND tool = shown(WS_POPUP, B.area, HWND_TOPMOST, WS_EX_TOOLWINDOW);
    check(look(), "and under an overlay");
    const HWND most = shown(WS_OVERLAPPEDWINDOW, B.area, HWND_TOPMOST);
    check(!look(), "a maximised window over it: none");
    DestroyWindow(most);
    DestroyWindow(tool);
    DestroyWindow(normal);
    const HWND desktop = shown(WS_POPUP, B.area, HWND_TOPMOST, 0, L"WorkerW");
    check(!look(), "the desktop is none");
    DestroyWindow(desktop);
    BOOL cloak = TRUE;   // as on another virtual desktop
    DwmSetWindowAttribute(video, DWMWA_CLOAK, &cloak, sizeof cloak);
    check(!look(), "cloaked: none");
    cloak = FALSE;
    DwmSetWindowAttribute(video, DWMWA_CLOAK, &cloak, sizeof cloak);
    check(look(), "and seen again");
    ShowWindow(video, SW_HIDE);
    check(!look(), "hidden again: none");
    const HWND other = shown(WS_POPUP, A.area);
    check(!look(), "a full-screen window on another monitor is nothing to it");
    w.moveTo(A.name);
    check(heard.full, "moved to that monitor: full screen at once");
    w.moveTo(C.name);
    check(!heard.full, "and away from it: over at once");
    DestroyWindow(other);
    DestroyWindow(video);

    // with one monitor all is as it was: Windows' word, and no look at any window
    use({ A });
    SendMessageW(w.input(), WM_DISPLAYCHANGE, 32, 0);
    const HWND alone = shown(WS_POPUP, A.area);
    check(!look(), "one monitor: a window says nothing");
    state = QUNS_BUSY;
    check(look(), "one monitor: Windows' word counts");
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    check(!look(), "and its end");
    DestroyWindow(alone);
    DestroyWindow(owner);
}

// ---------- the settings ----------
std::filesystem::path home() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return std::filesystem::path(exe).parent_path() / L"screens" / L"home";
}
void put(const std::string& text) {
    std::filesystem::create_directories(home());
    std::ofstream(home() / L"settings.txt", std::ios::binary) << text;
}
std::string got() {
    std::ifstream in(home() / L"settings.txt", std::ios::binary);
    return { std::istreambuf_iterator<char>(in), {} };
}

void settings() {
    const std::string name = "\\\\?\\DISPLAY#BBB#2";
    const auto is = [](const std::string& text, int size, bool lyrics, const std::wstring& monitor, const std::string& what) {
        put(text);
        const Prefs p = readPrefs(home());
        check(p.size == size && p.lyrics == lyrics && p.monitor == monitor, "settings.txt: " + what);
    };
    is("90\r\nlyrics\r\n", 90, true, L"", "two lines: the main monitor");
    is("110\r\nlyrics\r\n" + name + "\r\n", 110, true, B.name, "three lines");
    is("80\nwave\n" + name, 80, false, B.name, "three lines with other line ends");
    is("banana\r\n\x01\x02\r\n", 100, false, L"", "rubbish");
    // the fourth line: the dictation's talk key
    const auto keys = [](const std::string& fourth, const std::vector<int>& want) {
        put("90\r\nlyrics\r\n\r\n" + fourth);
        const Prefs p = readPrefs(home());
        check(p.size == 90 && p.monitor.empty() && p.keys == want, "settings.txt: the talk key \"" + fourth + "\"");
    };
    keys("163\r\n", { 163 });
    keys("162 91\r\n", { 162, 91 });
    keys("162 91 119", { 162, 91, 119 });
    for (const char* rubbish : { "", "F8\r\n", "0\r\n", "300\r\n", "162 91 119 120\r\n", "162,91\r\n" }) keys(rubbish, {});
    is("80\r\nwave\r\n" + std::string(200, 'x') + "\r\n", 80, false, L"", "a name longer than Windows has: the first two lines count");
    is("80\r\nwave\r\n" + std::string(5000, 'x'), 100, false, L"", "a file over the limit: as if there were none");
    std::filesystem::remove(home() / L"settings.txt");
    const Prefs none = readPrefs(home());
    check(none.size == 100 && !none.lyrics && none.monitor.empty(), "settings.txt: none");
}

// ---------- the program ----------
struct Drawn { int middle; float h; };

bool turnFor(App& app, double length) {
    const double until = seconds() + length;
    while (seconds() < until)
        if (!app.turn(until)) return false;
    return true;
}
void quiet(App& app) {
    app.startsWithWindows = [] { return false; };
    app.startWithWindows = [](bool) {};
    app.ring = [] {};
}

void theProgram() {
    dpiOf.clear();
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    use({ A, B });
    put("90\r\nlyrics\r\n");
    {
        App app(nullptr, home());
        quiet(app);
        std::vector<Drawn> drawn;
        app.drawn = [&](const Frame& f) {
            RECT r;
            GetWindowRect(app.window.picture(), &r);
            drawn.push_back({ (r.left + r.right) / 2, f.h });
        };
        cursorAt = { -8000, -4400 };
        turnFor(app, 1);
        const float s = .9f;
        check(app.window.pxPerDip() == s && app.content.menu.screens == 2 && app.content.menu.screen == 0, "the program starts on the main monitor");

        // a right click on the pill, then on the 2 of the menu
        cursorAt = spot(A, s, -70, 29);
        send(app.window.input(), WM_MOUSEMOVE, cursorAt);
        send(app.window.input(), WM_RBUTTONUP, cursorAt);
        turnFor(app, 1);
        check(!drawn.empty() && std::fabs(drawn.back().h - 464) < .5f, "its menu has the row, over the demo choices");
        const MenuBox box = menuBox(Control::Screen2, true);
        cursorAt = spot(A, s, -kMenuWidth / 2 + box.x + box.w / 2, 11.3f + box.y + box.h / 2);
        send(app.window.input(), WM_MOUSEMOVE, cursorAt);
        turnFor(app, .2);
        send(app.window.input(), WM_LBUTTONDOWN, cursorAt);
        send(app.window.input(), WM_LBUTTONUP, cursorAt);
        drawn.clear();
        turnFor(app, 2);   // the pointer stays where it clicked, on monitor A

        size_t first = 0;
        while (first < drawn.size() && std::abs(drawn[first].middle - middleOf(B)) > 1) ++first;
        check(first > 0 && first < drawn.size(), "it moved to the other monitor");
        if (first > 0 && first < drawn.size()) {
            check(std::abs(drawn[first - 1].middle - middleOf(A)) <= 1 && drawn[first - 1].h < 4 / s + .1f, "it left the first one as the line");
            check(drawn[first].h < 8, "and arrived on the second as the line: " + std::to_string(drawn[first].h));
            check(drawn.back().h > 36, "out of which it came");
        }
        check(liesOn(app.window, B, 1.35f) && std::fabs(app.window.pxPerDip() - 1.35f) < .001f && app.content.menu.screen == 1,
              "there, in that scale at the chosen size");
        check(app.content.menu.screens == 2 && !app.logic.pointerMatters(), "the pointer left behind is no use of it");
        check(std::fabs(drawn.back().h - 36.7f) < .1f, "and opens nothing");
    }
    check(got() == "90\r\nlyrics\r\n\\\\?\\DISPLAY#BBB#2\r\n", "written: size, lyrics, the monitor's name");
    check(readPrefs(home()).monitor == B.name, "and read back");

    App app(nullptr, home());
    quiet(app);
    cursorAt = { -8000, -4400 };
    turnFor(app, 1);
    check(liesOn(app.window, B, 1.35f), "after a restart: the same monitor");
    use({ A });
    SendMessageW(app.window.input(), WM_DISPLAYCHANGE, 32, 0);
    turnFor(app, .6);
    check(liesOn(app.window, A, .9f) && app.content.menu.screens == 1, "unplugged: the main one by itself");
    use({ A, B });
    SendMessageW(app.window.input(), WM_DISPLAYCHANGE, 32, 0);
    turnFor(app, .6);
    check(liesOn(app.window, B, 1.35f) && app.content.menu.screen == 1, "plugged in again: back by itself");

    // back to the first, and the pointer goes to the line while the island is still leaving: a pointer on the old line
    // is none on the line it comes to
    cursorAt = spot(B, 1.35f, -70, 29);
    send(app.window.input(), WM_MOUSEMOVE, cursorAt);
    send(app.window.input(), WM_RBUTTONUP, cursorAt);
    turnFor(app, 1);
    const MenuBox one = menuBox(Control::Screen1, true);
    cursorAt = spot(B, 1.35f, -kMenuWidth / 2 + one.x + one.w / 2, 11.3f + one.y + one.h / 2);
    send(app.window.input(), WM_MOUSEMOVE, cursorAt);
    turnFor(app, .2);
    send(app.window.input(), WM_LBUTTONDOWN, cursorAt);
    send(app.window.input(), WM_LBUTTONUP, cursorAt);
    turnFor(app, .05);
    cursorAt = spot(B, 1.35f, 0, 1);
    send(app.window.input(), WM_MOUSEMOVE, cursorAt);
    turnFor(app, 2);
    check(liesOn(app.window, A, .9f) && !app.logic.pointerMatters(), "a pointer gone to the line it left does not open the line it came to");
}

// The dictation in the program, with the made-up one: the talk key is kept, and what is clicked reaches it.
void theDictation() {
    dpiOf.clear();
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    use({ A });
    put("90\r\nlyrics\r\n\r\n162 91\r\n");
    cursorAt = { -8000, -4400 };
    const float s = .9f;
    {
        App app(nullptr, home());
        quiet(app);
        Frame last;
        app.drawn = [&](const Frame& f) { last = f; };
        const auto news = [&](double length) { PostMessageW(app.window.input(), kNews, 0, 0); turnFor(app, length); };
        const auto move = [&](float x, float y) { cursorAt = spot(A, s, x, y); send(app.window.input(), WM_MOUSEMOVE, cursorAt); };
        const auto click = [&] { turnFor(app, .2); send(app.window.input(), WM_LBUTTONDOWN, cursorAt); send(app.window.input(), WM_LBUTTONUP, cursorAt); turnFor(app, .5); };
        news(.5);
        check(app.demo.dictation.keys == std::vector<int>{ 162, 91 } && app.content.menu.key == keyWords({ 162, 91 }),
              "the talk key is the dictation's from the start, and on the menu");
        app.demo.dictation.keys = { 163 };   // another was chosen
        news(.5);
        check(got() == "90\r\nlyrics\r\n\r\n163\r\n", "and kept: an empty line where no monitor was chosen");

        // the menu's row
        move(-70, 29);
        send(app.window.input(), WM_RBUTTONUP, cursorAt);
        turnFor(app, 1);
        const MenuBox box = menuBox(Control::Key);
        move(-kMenuWidth / 2 + box.x + box.w / 2, 11.3f + box.y + box.h / 2);
        click();
        check(app.demo.dictation.choosing && app.content.menu.choosing, "a click on its row: the next keys are the talk key");
        click();
        check(!app.demo.dictation.choosing && !app.content.menu.choosing, "and another: as it was");
        send(app.window.input(), WM_RBUTTONUP, cursorAt);

        // the wave: nothing else on, so it has the pill, and a click on it ends the dictation
        cursorAt = { -8000, -4400 };
        app.demo.music = Music::None;
        app.demo.dictation.state = Dictating::Listening;
        news(1.5);
        check(last.front == Front::Voice && last.slimVoice.opacity > .99f, "listening: the wave");
        move(0, 29);
        click();
        check(app.demo.dictation.state == Dictating::No, "a click on the wave ends it");
        check(last.front != Front::Voice, "and the island has heard of it");
        app.demo.dictation.keys = {};
        news(.5);

        // the assistant, with made-up news: while Claude has the screen the island takes clicks, for its Stop
        RECT taken;
        const auto takesNothing = [&] { return GetWindowRgnBox(app.window.input(), &taken) == NULLREGION; };
        app.demo.assistant.state = Helping::Looking;
        news(1);
        const bool looking = last.front == Front::Help && !takesNothing() && !app.logic.seeThrough();
        app.demo.assistant.state = Helping::No;
        news(1);
        check(looking && !takesNothing(), "while Claude looks the island takes clicks, and afterwards too");
    }
    check(got() == "90\r\nlyrics\r\n", "no talk key: written as before");
}

// The line goes by what covers the island's monitor; the big pointer, which is on whichever monitor the hand is, by
// Windows' word about the whole desk.
void theBigPointer() {
    dpiOf.clear();
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    use({ A, B });
    put("100\r\nwave\r\n");
    cursorAt = { -8000, -4400 };
    App app(nullptr, home());
    quiet(app);
    bool allowed = false, line = false;
    app.allowPointer = [&](bool on) { allowed = on; };
    app.drawn = [&](const Frame& f) { line = f.look == Look::Strip; };
    const auto look = [&] { SendMessageW(app.window.input(), WM_TIMER, 1, 0); turnFor(app, 1); };
    const auto is = [&](bool asLine, bool on, const char* what) { check(line == asLine && allowed == on, std::string("the big pointer: ") + what); };
    const auto pause = [&] { PostMessageW(app.window.input(), kChosen, (WPARAM)Command::Pause, 0); turnFor(app, 1); };
    const HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    turnFor(app, 1);
    is(false, true, "two monitors, nothing in full screen: on");

    const HWND game = window(L"ScreensTest", WS_POPUP, 0, B.area, HWND_TOP, owner);
    state = QUNS_RUNNING_D3D_FULL_SCREEN;
    look();
    is(false, false, "a game on the other monitor: the island stays out, the pointer is off");
    pause();
    pause();
    is(false, false, "and still off after a pause and its end");
    DestroyWindow(game);

    state = QUNS_ACCEPTS_NOTIFICATIONS;   // the owner works on the other monitor: Windows says nothing of the film
    const HWND film = window(L"ScreensTest", WS_POPUP, 0, A.area, HWND_TOP, owner);
    look();
    is(true, true, "a film on the island's monitor, not in front: the line, the pointer on");
    pause();
    is(true, false, "paused: off");
    pause();
    is(true, true, "and on again");
    state = QUNS_PRESENTATION_MODE;
    look();
    is(true, false, "presentation mode: off");
    DestroyWindow(film);

    use({ A });
    SendMessageW(app.window.input(), WM_DISPLAYCHANGE, 32, 0);
    state = QUNS_BUSY;
    look();
    is(true, false, "one monitor, full screen: the line, off");
    state = QUNS_ACCEPTS_NOTIFICATIONS;
    look();
    is(false, true, "and its end: out, on");
    DestroyWindow(owner);
}

}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // before the real desk is measured
    listScreens = madeUp;
    redirect("GetCursorPos", (void*)cursorStub);
    redirect("GetAsyncKeyState", (void*)keyStub);
    redirect("SHQueryUserNotificationState", (void*)stateStub);
    realPlace = (decltype(realPlace))redirect("SetWindowPos", (void*)placeStub);

    settings();
    theRule();
    theWindow();
    theWindowAtTheStart();
    fullScreen();
    theProgram();
    theBigPointer();
    theDictation();

    printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
