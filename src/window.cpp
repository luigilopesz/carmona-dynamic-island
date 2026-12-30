#include "window.h"
#include "shape.h"
#include <shellapi.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <tuple>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "shcore.lib")

namespace {

constexpr wchar_t kClass[] = L"CarmonaIsland";
constexpr UINT_PTR kWatch = 1, kSettle = 2, kFade = 3;
constexpr UINT kDarkSeen = WM_APP + 9;   // to the input window, wParam: is what lies beside the pill dark
constexpr int kPatience = 10;   // seconds a window that is no menu may lie over the island
constexpr float kPale = 51;     // the picture window's alpha while see-through: 20 %
constexpr float kFadeMs = 120;

// The island's outline as polygons, for the input window's region.
struct Polygons : ID2D1SimplifiedGeometrySink {
    std::vector<POINT> points;
    std::vector<int> counts;
    size_t start = 0;
    float s, dx, dy;
    Polygons(float scale, POINT origin) : s(scale), dx((float)origin.x), dy((float)origin.y) {}
    void add(D2D1_POINT_2F p) { points.push_back({ std::lround(dx + p.x * s), std::lround(dy + p.y * s) }); }
    STDMETHOD_(void, SetFillMode)(D2D1_FILL_MODE) override {}
    STDMETHOD_(void, SetSegmentFlags)(D2D1_PATH_SEGMENT) override {}
    STDMETHOD_(void, BeginFigure)(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN) override { start = points.size(); add(p); }
    STDMETHOD_(void, AddLines)(const D2D1_POINT_2F* p, UINT32 n) override { for (UINT32 i = 0; i < n; i++) add(p[i]); }
    STDMETHOD_(void, AddBeziers)(const D2D1_BEZIER_SEGMENT*, UINT32) override {}   // flattened to lines
    STDMETHOD_(void, EndFigure)(D2D1_FIGURE_END) override { counts.push_back((int)(points.size() - start)); }
    STDMETHOD(Close)() override { return S_OK; }
    STDMETHOD_(ULONG, AddRef)() override { return 1; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(QueryInterface)(REFIID, void** out) override { *out = nullptr; return E_NOINTERFACE; }
};

bool near_(float a, float b) { return std::fabs(a - b) < .05f; }

// The two ends of a row of the screen, read on one of Windows' pool threads: reading the screen waits for the compositor,
// 5 to 20 ms, and the thread that runs the motion must not. Only an answer other than `was` is posted to `to`: nothing
// new, nothing to wake for.
struct Peek { HWND to; int x, y, width; bool was; };
std::atomic_flag peeking;   // one read at a time: a stalled one must not have another queued behind it every second
void CALLBACK peek(PTP_CALLBACK_INSTANCE, void* context) {
    const std::unique_ptr<Peek> p(static_cast<Peek*>(context));
    const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), p->width, -1, 1, 32, BI_RGB } };
    uint32_t* row = nullptr;
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, (void**)&row, nullptr, 0);
    if (bitmap) {
        const HGDIOBJ old = SelectObject(memory, bitmap);
        if (BitBlt(memory, 0, 0, p->width, 1, screen, p->x, p->y, SRCCOPY)) {
            GdiFlush();
            auto black = [](uint32_t c) { return ((c >> 16 & 255) * 54 + (c >> 8 & 255) * 183 + (c & 255) * 19) / 256 < 64; };
            const bool now = black(row[0]) && black(row[p->width - 1]);
            if (now != p->was) PostMessageW(p->to, kDarkSeen, now, 0);
        }
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    peeking.clear();
}
template <class F, class... A> void fire(const F& f, A... a) { if (f) f(a...); }

// every monitor of the desk, with its scale and its name
std::vector<Screen> realScreens() {
    std::vector<Screen> all;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM to) -> BOOL {
        MONITORINFOEXW info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(monitor, &info)) return TRUE;
        UINT dpi = 96, down = 0;
        GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi, &down);
        // the name that stays: the device interface path. \\.\DISPLAY1 only where Windows has no other
        std::wstring name = info.szDevice;
        DISPLAY_DEVICEW device{ sizeof device };
        for (DWORD i = 0; EnumDisplayDevicesW(info.szDevice, i, &device, EDD_GET_DEVICE_INTERFACE_NAME); ++i)
            if (device.StateFlags & DISPLAY_DEVICE_ACTIVE) {
                if (device.DeviceID[0]) name = device.DeviceID;
                break;
            }
        reinterpret_cast<std::vector<Screen>*>(to)->push_back({ info.rcMonitor, dpi, std::move(name), (info.dwFlags & MONITORINFOF_PRIMARY) != 0 });
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
    return all;
}

// The look for a full screen on one monitor. EnumWindows goes from the front to the back: the first window with
// something to say ends it.
struct FullLook { RECT area; bool full = false; };
BOOL CALLBACK lookForFull(HWND h, LPARAM l) {
    auto& at = *reinterpret_cast<FullLook*>(l);
    RECT r;
    if (!IsWindowVisible(h) || !GetWindowRect(h, &r)) return TRUE;
    wchar_t cls[32] = L"";
    GetClassNameW(h, cls, 32);
    // Windows' own panels (Start, Win+V, emoji, Alt+Tab) cover the whole monitor: what lies behind them decides
    if (!wcscmp(cls, L"Windows.UI.Core.CoreWindow") || !wcscmp(cls, L"XamlExplorerHostIslandWindow")) return TRUE;
    const bool desktop = h == GetShellWindow() || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW");
    const auto says = saysFull(at.area, r, (DWORD)GetWindowLongW(h, GWL_STYLE), (DWORD)GetWindowLongW(h, GWL_EXSTYLE), desktop);
    if (!says) return TRUE;
    DWORD cloaked = 0;   // not on the screen after all: another virtual desktop's, or an app Windows has put to sleep
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked) return TRUE;
    at.full = *says;
    return FALSE;
}

// Whether the message being handled came from a mouse or pad itself. Windows calls what a program sends as input
// injected, and says nothing of a source for what is posted or sent.
bool fromHardware() {
    INPUT_MESSAGE_SOURCE from{};
    return GetCurrentInputMessageSource(&from) && from.originId == IMO_HARDWARE;
}

// A menu, drop-down or tooltip: a native menu, any window of a thread in menu mode, or a window that the one in front
// owns, directly or through its owners (how Chrome, Edge and Windows 11 apps show theirs).
bool isMenu(HWND h) {
    wchar_t cls[8] = L"";
    GetClassNameW(h, cls, 8);
    GUITHREADINFO gui{ sizeof gui };
    if (!wcscmp(cls, L"#32768") || (GetGUIThreadInfo(GetWindowThreadProcessId(h, nullptr), &gui) && (gui.flags & GUI_INMENUMODE))) return true;
    const HWND front = GetForegroundWindow();
    while ((h = GetWindow(h, GW_OWNER)) != nullptr)
        if (h == front) return true;
    return false;
}

}

struct Window::Impl {
    Events ev;
    float islandSize = 1, s = 1;
    std::vector<Screen> screens;     // from the left, those with one left edge from the top
    std::wstring chosen;             // the chosen monitor's name; empty: never chosen
    Screen here{};                   // the one the island is on
    POINT origin{};                  // where on the desk island coordinates begin: the middle of its top edge
    bool placing = false;            // SetWindowPos is at work: a WM_DPICHANGED now is our own doing
    HWND picture = nullptr, input = nullptr;
    HWND before = nullptr;           // the window that was in front as takeFront() was asked
    HWINEVENTHOOK hook = nullptr;
    HPOWERNOTIFY waking = nullptr;   // without it a Modern Standby PC never says that it woke up
    HPOWERNOTIFY display = nullptr;  // the console's display, off and on
    bool blank = false;              // it is off
    HWND dwm = nullptr;              // the screen process's own window, as last seen
    winrt::com_ptr<ID2D1Factory> d2f;

    Frame last;
    bool have = false;
    SIZE size{};                     // picture window
    HRGN region = nullptr;           // input window, screen pixels
    D2D1_RECT_F slim{};              // where the slim pill was, DIP
    bool haveSlim = false, tracking = false, patched = false;
    POINT moved{}, patch{};          // last pointer position on us, and the spot kept after a shrink
    ULONGLONG shaped = 0;            // when the input region was last rebuilt
    bool full = false, deskFull = false, dark = false, reduced = false, settling = false;
    bool through = false;            // see-through: pale, and the mouse goes to the window below
    bool real = false;               // the move, press or release at hand is the mouse's own
    bool pad = false;                // the wheel at hand is a touchpad's
    bool glowing = false;            // a spark runs: its glow reaches past the outline, and below the line
    float alpha = 255, fadeFrom = 255;   // of the picture window
    ULONGLONG fadeAt = 0;
    int covered = 0;                 // looks in a row, a second apart, that found a window over the island

    static Impl* only;               // the event hook carries no pointer

    // The monitors as they are now, and the island's: the chosen one, and while that is not there Windows' main one.
    void findScreen() {
        if (auto now = listScreens(); !now.empty()) screens = std::move(now);   // none for a moment: the last ones stand
        if (screens.empty())
            screens = { { { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) }, GetDpiForSystem(), {}, true } };
        std::ranges::sort(screens, [](const Screen& a, const Screen& b) {
            return std::tie(a.area.left, a.area.top) < std::tie(b.area.left, b.area.top);
        });
        auto on = std::ranges::find(screens, chosen, &Screen::name);
        if (on == screens.end()) on = std::ranges::find(screens, true, &Screen::primary);
        if (on == screens.end()) on = screens.begin();
        here = *on;
        const int at = (int)(on - screens.begin());
        // ponytail: the menu has room for the first four; a wider row for more
        fire(ev.screens, std::min((int)screens.size(), 4), at < 4 ? at : -1);
    }
    // the scale is the monitor's, not the window's: the window may not be there yet
    void metrics() {
        s = here.dpi / 96.f * islandSize;
        origin = { here.area.left + (here.area.right - here.area.left) / 2, here.area.top };
    }
    // a point of the desk in island coordinates
    POINTFLOAT local(POINT p) const { return { (p.x - origin.x) / s, (p.y - origin.y) / s }; }
    void fireAt(const std::function<void(float, float)>& f, POINT p) const {
        const POINTFLOAT at = local(p);
        fire(f, at.x, at.y);
    }
    // Put there and shown. Onto a monitor of another scale Windows sends WM_DPICHANGED from inside SetWindowPos, and all
    // is in that scale already.
    void place(HWND h, int x, int y, int cx, int cy, UINT flags = 0) {
        placing = true;
        SetWindowPos(h, nullptr, x, y, cx, cy, flags | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
        placing = false;
    }
    void topmost() {
        SetWindowPos(picture, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(input, picture, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    // Back over the others. Windows reports a pointer resting here as the island comes back over it. Under the other
    // window it was not ours to hear of, so say where it lies first, as fitInput does.
    void comeUp() {
        POINT now{};
        if (GetCursorPos(&now) && WindowFromPoint(now) != input) fireAt(ev.seen, now);
        topmost();
        covered = 0;
    }
    // Once a second, and, a call aside, the only thing that puts the island back on top: what lies over its shape as it shows now?
    // Nothing: the window order is left alone. A menu: it stays on top for as long as it is open. Anything else: after
    // kPatience seconds without a break. Counted in looks, as a clock read at a look can fall a few ms short of them.
    void keepOnTop() {
        bool over = false, menu = false;
        for (HWND h = input; (h = GetWindow(h, GW_HWNDPREV)) != nullptr;) {   // every window above us
            RECT r;
            if (h == picture || !IsWindowVisible(h) || !GetWindowRect(h, &r) || !RectInRegion(region, &r)) continue;
            DWORD cloaked = 0;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            if (cloaked) continue;
            over = true;
            menu = menu || isMenu(h);
        }
        covered = over ? covered + 1 : 0;
        if (covered > kPatience && !menu) comeUp();
    }

    // ---------- watchers ----------
    // deskFull: Windows' word that a film, a game or a talk has the screen, which is about the whole desk. full: whether
    // one has the island's monitor. With more than one monitor that one is looked at instead, as the window in front may
    // well be on another.
    void readFull() {
        QUERY_USER_NOTIFICATION_STATE q{};
        const bool told = SUCCEEDED(SHQueryUserNotificationState(&q));
        deskFull = told && (q == QUNS_BUSY || q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE);
        full = deskFull;
        if (screens.size() < 2 || (told && q == QUNS_PRESENTATION_MODE)) return;
        FullLook look{ here.area };
        EnumWindows(lookForFull, reinterpret_cast<LPARAM>(&look));
        full = look.full;
    }
    void checkFullScreen() {
        const bool was = full, deskWas = deskFull;
        readFull();
        if (full != was) fire(ev.fullScreen, full);
        if (deskFull != deskWas) fire(ev.deskFull, deskFull);
    }
    // a few screen pixels beside the pill: is the window behind dark?
    void checkDark() {
        if (!have || full || settling || last.look == Look::Strip) return;
        const float out = last.h > 40 ? 44.f : 6.f;   // beyond the shadow
        const int x0 = origin.x + (int)std::floor((last.left - out) * s);
        const int x1 = origin.x + (int)std::ceil((last.left + last.w + shape::kFar * last.split + out) * s);
        const int y = origin.y + (int)((last.top + std::min(last.h, shape::kPill) / 2) * s), width = x1 - x0 + 1;
        auto p = std::make_unique<Peek>(Peek{ input, x0, y, width, dark });
        if (peeking.test_and_set()) return;
        if (TrySubmitThreadpoolCallback(peek, p.get(), nullptr)) p.release();
        else peeking.clear();
    }
    void checkMotion() {
        BOOL animate = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
        if (reduced == !animate) return;
        reduced = !animate;
        fire(ev.reducedMotion, reduced);
    }

    // ---------- sizes ----------
    D2D1_RECT_F bounds(ID2D1Geometry* g) const {
        D2D1_RECT_F b{};
        g->GetBounds(nullptr, &b);
        return b;
    }
    // Moving either window costs over a millisecond, and a frame has eight. So while the shape moves, the picture
    // window grows in steps and the input region follows 20 times a second; both get exact once it has stopped.
    // Grows at once, so nothing is ever cut off; shrinks only when the motion has stopped (exact).
    void fitPicture(const D2D1_RECT_F& b, bool exact) {
        const float shadow = last.h > 40 ? 1.f : 0.f;
        // past the outline: the shadow's room, and without one still that of a squish and its bounce, and a spark's glow
        const float room = std::max(last.look == Look::Strip ? 0.f : (float)(kSquishPill * kSquishMost), glowing ? shape::kSpark.reach : 0.f);
        float reach = std::max(-b.left, b.right) + std::max(30 * shadow, room), foot = b.bottom + std::max(34 * shadow, room);
        if (last.look == Look::Large && !exact) {   // one resize for the whole opening
            reach = std::max(reach, 204 + 30.f);
            foot = std::max(foot, 330.f);
        }
        SIZE want{ 2 * (LONG)std::ceil(reach * s - .01f), (LONG)std::ceil(foot * s - .01f) };
        if (!exact) want = { std::max((want.cx + 63) / 64 * 64, size.cx), std::max((want.cy + 63) / 64 * 64, size.cy) };
        if (want.cx == size.cx && want.cy == size.cy) return;
        size = want;
        place(picture, origin.x - want.cx / 2, origin.y, want.cx, want.cy);
    }

    void applyRegion() {
        if (!region) return;
        // An empty region is hit by nothing, so the mouse finds the window below, whosever it is (HTTRANSPARENT would
        // only pass it on within this thread).
        if (through) {
            SetWindowRgn(input, CreateRectRgn(0, 0, 0, 0), FALSE);
            return;
        }
        HRGN local = CreateRectRgn(0, 0, 0, 0);
        CombineRgn(local, region, nullptr, RGN_COPY);
        if (patched) {
            const HRGN spot = CreateRectRgn(patch.x - 1, patch.y - 1, patch.x + 2, patch.y + 2);
            CombineRgn(local, local, spot, RGN_OR);
            DeleteObject(spot);
        }
        RECT box;
        GetRgnBox(local, &box);
        OffsetRgn(local, -box.left, -box.top);
        // Nothing of this window is seen (alpha 1 of 255), so nothing is redrawn: redrawing doubled the cost of these two
        // calls, and frames came a refresh late.
        place(input, box.left, box.top, box.right - box.left, box.bottom - box.top, SWP_NOREDRAW | SWP_NOCOPYBITS);
        SetWindowRgn(input, local, FALSE);   // the system owns it now
    }
    void addRect(HRGN to, float left, float top, float right, float bottom) const {
        const HRGN r = CreateRectRgn(origin.x + (int)std::lround(left * s), origin.y + (int)std::lround(top * s),
            origin.x + (int)std::lround(right * s), origin.y + (int)std::lround(bottom * s));
        CombineRgn(to, to, r, RGN_OR);
        DeleteObject(r);
    }
    void fitInput(ID2D1Geometry* g) {
        Polygons polygons(s, origin);
        winrt::check_hresult(g->Simplify(D2D1_GEOMETRY_SIMPLIFICATION_OPTION_LINES, nullptr, .25f / s, &polygons));
        HRGN next = CreatePolyPolygonRgn(polygons.points.data(), polygons.counts.data(), (int)polygons.counts.size(), WINDING);
        if (!next) next = CreateRectRgn(0, 0, 0, 0);
        if (last.look == Look::Strip) addRect(next, -80, 0, 80, 10);
        if (last.look == Look::Large && haveSlim) addRect(next, slim.left, slim.top, slim.right, slim.bottom);
        POINT now{};
        // Windows reports a still pointer again once the shape has changed under it. One that is not on us now may not
        // have been read since it got where it is, so say where it lies first: that report is then no move.
        if (GetCursorPos(&now) && !(region && PtInRegion(region, now.x, now.y))) fireAt(ev.seen, now);
        // A shape that shrinks from under a resting pointer must not count as the pointer leaving (the island
        // stays open after a click until the pointer MOVES): keep that one spot until it does. Not for an island that is
        // no longer in use: a click there is the window's below.
        const bool inside = PtInRegion(next, now.x, now.y) != 0;
        if (patched && (inside || now.x != patch.x || now.y != patch.y)) patched = false;
        else if (!patched && !last.idle && tracking && !inside && region && PtInRegion(region, now.x, now.y) && now.x == moved.x && now.y == moved.y) {
            patched = true;
            patch = now;
        }
        if (region) DeleteObject(region);
        region = next;
        applyRegion();
    }

    void update(const Frame& f) {
        last.idle = f.idle;   // also when nothing changes shape: settle() goes by it
        if (patched && f.idle) {   // tucked away, paused or left since the spot was kept
            patched = false;
            applyRegion();
        }
        const bool changed = !have || f.look != last.look || !near_(f.left, last.left) || !near_(f.top, last.top) || !near_(f.w, last.w) ||
            !near_(f.h, last.h) || !near_(f.split, last.split) || !near_(f.rTop, last.rTop) || !near_(f.rBottom, last.rBottom);
        const bool leftStrip = have && last.look == Look::Strip && f.look != Look::Strip;
        if (f.look == Look::Slim) {
            slim = { f.left, f.top, f.left + f.w + shape::kFar * f.split, f.top + f.h };
            haveSlim = true;
        }
        const bool turned = (f.spark < .9f) != glowing;
        glowing = f.spark < .9f;
        if (!changed) {   // only the picture makes room for the glow: the shape and its clicks stay
            if (turned) fitPicture(bounds(shape::geometry(d2f.get(), shape::outline(last)).get()), !settling);
            return;
        }
        last = f;
        have = true;
        const auto g = shape::geometry(d2f.get(), shape::outline(f));
        fitPicture(bounds(g.get()), false);
        if (GetTickCount64() - shaped >= 50) {
            shaped = GetTickCount64();
            fitInput(g.get());
        }
        settling = true;
        SetTimer(input, kSettle, 200, nullptr);   // restarted by every frame that still moves
        if (leftStrip) checkFullScreen();          // before anything is in a full screen's way
    }
    void settle() {
        KillTimer(input, kSettle);
        settling = false;
        const auto g = shape::geometry(d2f.get(), shape::outline(last));
        fitPicture(bounds(g.get()), true);
        fitInput(g.get());
    }

    // ---------- see-through ----------
    // The window's own alpha fades what it shows as one picture: shadow and circle too, and no part shows through another.
    void seeThrough(bool on) {
        if (on == through) return;
        through = on;
        patched = false;
        applyRegion();
        fadeFrom = alpha;
        fadeAt = GetTickCount64();
        SetTimer(input, kFade, USER_TIMER_MINIMUM, nullptr);
    }
    void fade() {
        const float t = std::min(1.f, (float)(GetTickCount64() - fadeAt) / kFadeMs);
        alpha = fadeFrom + ((through ? kPale : 255) - fadeFrom) * t;
        SetLayeredWindowAttributes(picture, 0, (BYTE)std::lround(alpha), LWA_ALPHA);
        if (t >= 1) KillTimer(input, kFade);
    }

    // DPI or resolution change, another monitor, waking from sleep
    void refresh() {
        metrics();
        size = {};
        shaped = 0;        // the new shape takes the clicks at once
        patched = false;   // the spot was one of the desk, and the island may have left it
        const bool had = have;
        have = false;
        if (region) DeleteObject(region);
        region = nullptr;
        fire(ev.redraw, s);
        if (had) update(Frame(last));
    }
    // the monitors again, as on a right click: all is fitted and drawn anew only if the island's own has changed
    void relist() {
        const POINT was = origin;
        const float scale = s;
        findScreen();
        metrics();
        if (origin.x != was.x || origin.y != was.y || s != scale) refresh();
    }

    LRESULT handle(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto screen = [&] {
            POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
            ClientToScreen(h, &p);
            return p;
        };
        auto at = [&](const std::function<void(float, float)>& f) { fireAt(f, screen()); };
        if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        // asked to close (taskkill without /F): the program ends. DefWindowProc would destroy one window and run on.
        if (m == WM_CLOSE) {
            PostQuitMessage(0);
            return 0;
        }
        if (h != input) return DefWindowProcW(h, m, w, l);
        switch (m) {
        case WM_MOUSEMOVE: {
            real = fromHardware();
            if (!tracking) {
                TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h, 0 };
                tracking = TrackMouseEvent(&t) != 0;
            }
            moved = screen();
            at(ev.move);
            if (patched && (moved.x != patch.x || moved.y != patch.y)) {
                patched = false;
                applyRegion();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking = false;
            if (patched) {   // nothing rests on that spot any more: give it back to the window below
                patched = false;
                applyRegion();
            }
            fire(ev.leave);
            return 0;
        case WM_LBUTTONDOWN:
            real = fromHardware();
            SetCapture(h);
            at(ev.press);
            return 0;
        case WM_LBUTTONUP:
            real = fromHardware();
            at(ev.release);
            ReleaseCapture();
            return 0;
        // captured too: a release a pixel off the shape is still ours, and not a stray one for the window below. A left
        // button that is down holds the capture already: taking it again or giving it back would end its hold.
        case WM_RBUTTONDOWN:
            if (!(w & MK_LBUTTON)) SetCapture(h);
            return 0;
        case WM_RBUTTONUP: {
            const POINT p = screen();
            relist();   // the menu offers what is there now
            fire(ev.menu, (int)p.x, (int)p.y);
            if (!(w & MK_LBUTTON)) ReleaseCapture();
            return 0;
        }
        // Ours given back above, after the release, or taken by another window, and then no release comes.
        case WM_CAPTURECHANGED:
            fire(ev.cancel);
            return 0;
        case WM_MOUSEWHEEL: {   // in screen pixels, unlike the other mouse messages; a sideways wheel is nobody's
            INPUT_MESSAGE_SOURCE from{};
            pad = GetCurrentInputMessageSource(&from) && from.deviceType == IMDT_TOUCHPAD;
            const POINTFLOAT p = local({ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            fire(ev.wheel, p.x, p.y, (int)GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        }
        case WM_CHAR:
            fire(ev.key, static_cast<wchar_t>(w), 0);
            return 0;
        case WM_KEYDOWN:
            if (w == VK_UP || w == VK_DOWN) fire(ev.key, L'\0', static_cast<int>(w));
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) fire(ev.lostFront);
            break;
        case WM_SYSCOMMAND:   // with the keys here, Alt+F4 is not for the island, and Alt alone opens no menu
            if ((w & 0xfff0) == SC_CLOSE || (w & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_TIMER:
            if (w == kSettle) settle();
            else if (w == kFade) fade();
            else if (w == kWatch) {
                keepOnTop();   // a window can be put over us without any event: only looking finds it
                // also while only the line shows: F11 or a player's button changes no window in front, and the big pointer
                // is off by what is heard here
                checkFullScreen();
                checkDark();   // the dark line: it looks only while something beyond the strip shows
                // A new dwm.exe has nothing of what only swap chains held, and says nothing: its own window is another one.
                if (const HWND now = FindWindowW(L"Dwm", nullptr); now && now != dwm) {
                    if (dwm) fire(ev.redraw, s);
                    dwm = now;
                }
            }
            return 0;
        case kDarkSeen:
            if ((w != 0) != dark) {
                dark = w != 0;
                fire(ev.darkBehind, dark);
            }
            return 0;
        case WM_DPICHANGED:
            if (placing) return 0;
            [[fallthrough]];
        case WM_DISPLAYCHANGE:
            findScreen();
            refresh();
            return 0;
        // The screen may keep nothing of what only swap chains hold, and it does not say. So after
        // the display was off and after a lock all is drawn again, as after a resume or a display change.
        case WM_POWERBROADCAST:
            if (w == PBT_APMRESUMEAUTOMATIC) findScreen(), refresh(), fire(ev.resumed);
            else if (w == PBT_POWERSETTINGCHANGE) {   // the display's alone is asked for: 0 off, 1 on, 2 dimmed
                const bool off = !reinterpret_cast<const POWERBROADCAST_SETTING*>(l)->Data[0];
                if (blank && !off) fire(ev.redraw, s);
                blank = off;
            }
            return TRUE;
        case WM_WTSSESSION_CHANGE:
            // unlocked, or this session is the screen's again: another user's turn over, a remote desktop taken up
            if (w == WTS_SESSION_UNLOCK || w == WTS_CONSOLE_CONNECT || w == WTS_REMOTE_CONNECT) fire(ev.redraw, s);
            return 0;
        case WM_SETTINGCHANGE:
            checkMotion();
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
        auto* self = (Impl*)GetWindowLongPtrW(h, GWLP_USERDATA);
        return self && self->input ? self->handle(h, m, w, l) : DefWindowProcW(h, m, w, l);
    }
    static void CALLBACK foreground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
        only->checkFullScreen();
    }
};

Window::Impl* Window::Impl::only = nullptr;

std::vector<Screen> (*listScreens)() = realScreens;

std::optional<bool> saysFull(const RECT& area, const RECT& r, DWORD style, DWORD exStyle, bool desktop) {
    if (r.left > area.left || r.top > area.top || r.right < area.right || r.bottom < area.bottom) return {};   // not all of it
    if (desktop) return false;   // nothing behind it is seen
    // an overlay (a graphics card's, a chat's, the island) or a layer the mouse goes through is not what the owner watches
    if (exStyle & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) return {};
    // a maximised window has a frame, also where it covers all of its monitor
    return !(style & (WS_DLGFRAME | WS_THICKFRAME)) && !(exStyle & WS_EX_WINDOWEDGE);
}

Window::Window(Events events, float islandSize, std::wstring screen) : d(std::make_unique<Impl>()) {
    d->ev = std::move(events);
    d->islandSize = islandSize;
    d->chosen = std::move(screen);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // the program's manifest says the same
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d->d2f.put_void()));

    WNDCLASSW wc{};
    wc.lpfnWndProc = Impl::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);

    auto make = [&](DWORD extra, const wchar_t* title) {
        const HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | extra, kClass, title, WS_POPUP,
            0, 0, 1, 1, nullptr, nullptr, wc.hInstance, d.get());
        if (!h) winrt::throw_last_error();
        return h;
    };
    // click-through for good: layered and transparent, so the shadow never eats a click
    d->picture = make(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT, L"island");
    SetLayeredWindowAttributes(d->picture, 0, 255, LWA_ALPHA);
    d->input = make(WS_EX_LAYERED, L"island input");
    SetLayeredWindowAttributes(d->input, 0, 1, LWA_ALPHA);   // invisible to the eye, but it takes the mouse

    d->waking = RegisterSuspendResumeNotification(d->input, DEVICE_NOTIFY_WINDOW_HANDLE);
    d->display = RegisterPowerSettingNotification(d->input, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(d->input, NOTIFY_FOR_THIS_SESSION);

    d->findScreen();
    d->metrics();
    d->topmost();
    Impl::only = d.get();
    d->hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, Impl::foreground, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    BOOL animate = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
    d->reduced = !animate;
    d->readFull();
    SetTimer(d->input, kWatch, 1000, nullptr);
    fire(d->ev.reducedMotion, d->reduced);
    fire(d->ev.fullScreen, d->full);
    fire(d->ev.deskFull, d->deskFull);
    fire(d->ev.darkBehind, false);
}

Window::~Window() {
    if (d->hook) UnhookWinEvent(d->hook);
    if (d->waking) UnregisterSuspendResumeNotification(d->waking);
    if (d->display) UnregisterPowerSettingNotification(d->display);
    WTSUnRegisterSessionNotification(d->input);
    Impl::only = nullptr;
    const HWND input = d->input, picture = d->picture;
    d->input = nullptr;
    DestroyWindow(input);
    DestroyWindow(picture);
    if (d->region) DeleteObject(d->region);
}

HWND Window::picture() const { return d->picture; }
HWND Window::input() const { return d->input; }
float Window::pxPerDip() const { return d->s; }
bool Window::real() const { return d->real; }
bool Window::touchpad() const { return d->pad; }
void Window::resize(float islandSize) {
    d->islandSize = islandSize;
    d->refresh();
}
std::wstring Window::screenName(int at) const { return at >= 0 && at < (int)d->screens.size() ? d->screens[at].name : std::wstring(); }
void Window::moveTo(std::wstring screen) {
    d->chosen = std::move(screen);
    d->findScreen();
    d->refresh();
    d->checkFullScreen();
}
POINTFLOAT Window::local(POINT screen) const { return d->local(screen); }
POINT Window::onDesk(float x, float y) const { return { d->origin.x + std::lround(x * d->s), d->origin.y + std::lround(y * d->s) }; }
void Window::update(const Frame& f) { d->update(f); }
void Window::seeThrough(bool on) { d->seeThrough(on); }
void Window::raise() { d->comeUp(); }
bool Window::takeFront() {
    d->before = GetForegroundWindow();
    return SetForegroundWindow(d->input) != 0;
}
void Window::giveFront() {
    if (GetForegroundWindow() == d->input && IsWindow(d->before)) SetForegroundWindow(d->before);
}
