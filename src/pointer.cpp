// The Windows half of pointer.h: when to look, the arrow's window, and the real pointer out of the way.
#include "pointer.h"
#include "shake.h"
#include <windows.h>
#include <shellscalingapi.h>
#include <wtsapi32.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "wtsapi32.lib")

namespace arrow {
namespace {

// docs/research/mac-pointer.md: a box 100 high, the white tip at 0, 0; the white outline, then the black inside it.
struct P { float x, y; };
constexpr P kOuter[] = { { 0, 0 }, { 63.7f, 63.7f }, { 38.3f, 63.6f }, { 49.7f, 91.6f }, { 30.1f, 100 }, { 17.6f, 70.7f }, { 0, 87.6f } };
constexpr P kInner[] = { { 5.3f, 13 }, { 50.2f, 57.9f }, { 29.9f, 57.9f }, { 42.4f, 87.7f }, { 32.4f, 92 }, { 19.3f, 60.9f }, { 5.3f, 74.4f } };
constexpr float kWide = 63.7f, kTall = 100, kShadow = .31f, kDrop = 6.1f, kSigma = 4.1f;

// how far p lies outside the outline; negative inside
float away(const P (&shape)[7], P p) {
    float nearest = 1e12f;
    bool inside = false;
    for (int i = 0, j = 6; i < 7; j = i++) {
        const P a = shape[j], b = shape[i];
        const float dx = b.x - a.x, dy = b.y - a.y, px = p.x - a.x, py = p.y - a.y;
        const float t = std::clamp((px * dx + py * dy) / (dx * dx + dy * dy), 0.f, 1.f);
        nearest = std::min(nearest, (px - t * dx) * (px - t * dx) + (py - t * dy) * (py - t * dy));
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + dx * (p.y - a.y) / dy) inside = !inside;
    }
    return inside ? -std::sqrt(nearest) : std::sqrt(nearest);
}

}

// Computed pixel by pixel from the outlines, so it is sharp at every size: no picture is scaled.
Picture draw(float high) {
    const float k = high / kTall, spread = 3 * kSigma;   // the shadow's reach
    Picture out;
    out.tipX = (int)std::ceil(spread * k) + 1;
    out.tipY = (int)std::ceil((spread - kDrop) * k) + 1;
    out.width = out.tipX + (int)std::ceil((kWide + spread) * k) + 1;
    out.height = out.tipY + (int)std::ceil((kTall + kDrop + spread) * k) + 1;
    out.pixels.resize((size_t)out.width * out.height);
    for (int y = 0; y < out.height; y++)
        for (int x = 0; x < out.width; x++) {
            const P p{ (x + .5f - out.tipX) / k, (y + .5f - out.tipY) / k };
            const auto cover = [&](const P (&shape)[7]) { return std::clamp(.5f - away(shape, p) * k, 0.f, 1.f); };
            // the shadow, then the white outline over it, then the black inside over that
            float alpha = kShadow * .5f * std::erfc(away(kOuter, { p.x, p.y - kDrop }) / (kSigma * 1.41421356f));
            const float white = cover(kOuter), black = white > 0 ? cover(kInner) : 0;
            alpha = black + (white + alpha * (1 - white)) * (1 - black);
            const auto a = (uint32_t)std::lround(alpha * 255), c = (uint32_t)std::lround(white * (1 - black) * 255);
            out.pixels[(size_t)y * out.width + x] = a << 24 | c * 0x010101u;
        }
    return out;
}

}

namespace {

constexpr wchar_t kClass[] = L"CarmonaPointer";
constexpr LONG kLook = 17;       // ms between two looks at the pointer: under 60 a second
constexpr double kStill = .3;    // s without a move, and it sleeps again

double seconds() {
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    return (double)now.QuadPart / rate.QuadPart;
}

}

// At rest it waits for one sign from raw input that the mouse moves, and for nothing else. Then raw input is given up,
// so that a fast mouse wakes nobody (but for the area of listenIn(), where its wheel is wanted), and a timer looks where
// the pointer is until it lies still. No hook anywhere.
struct BigPointer::Impl {
    std::atomic<bool> allowed = true, ending = false, listening = false;
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);   // allowed or ending changed
    std::function<void(int, bool, POINT)> wheel;
    std::mutex lock;
    RECT area{};   // of listenIn(), under lock

    // the thread's own from here
    HWND window = nullptr;
    HANDLE timer = nullptr;
    HDC memory = nullptr;
    HBITMAP bitmap = nullptr;
    Shake shake;
    bool on = false, awake = false, shown = false, hidden = false, asked = false;
    int drawn = 0;                      // the height of the arrow the window holds
    POINT tip{}, last{};                // in that picture; where the pointer was
    double movedAt = 0;
    BOOL(WINAPI* magShow)(BOOL) = nullptr;
    BOOL(WINAPI* magEnd)() = nullptr;
    std::thread thread;

    void listen(bool to) {
        if (to == listening) return;
        const RAWINPUTDEVICE mouse{ 1, 2, (DWORD)(to ? RIDEV_INPUTSINK : RIDEV_REMOVE), to ? window : nullptr };
        if (RegisterRawInputDevices(&mouse, 1, sizeof mouse)) listening = to;
    }
    bool inArea(POINT p) {
        const std::lock_guard held(lock);
        return PtInRect(&area, p) != FALSE;
    }
    // A step of the wheel with the pointer in the area is handed on. The sideways wheel has another flag.
    void read(HRAWINPUT report) {
        RAWINPUT in;
        UINT size = sizeof in;
        POINT p;
        if (!wheel || GetRawInputData(report, RID_INPUT, &in, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1 || in.header.dwType != RIM_TYPEMOUSE ||
            !(in.data.mouse.usButtonFlags & RI_MOUSE_WHEEL) || !GetCursorPos(&p) || !inArea(p)) return;
        // No device comes with a precision touchpad's report (RAWINPUTHEADER). ponytail: nor with a wheel that a program
        // injects, which is then taken for a touchpad's.
        wheel(static_cast<SHORT>(in.data.mouse.usButtonData), !in.header.hDevice, p);
    }
    void rouse() {
        if (awake || !on) return;
        POINT p;
        listen(GetCursorPos(&p) && inArea(p));
        awake = true;
        movedAt = seconds();
        const LARGE_INTEGER atOnce{ .QuadPart = -1 };
        SetWaitableTimer(timer, &atOnce, kLook, nullptr, nullptr, FALSE);
    }
    void rest() {
        if (!awake) return;
        awake = false;
        CancelWaitableTimer(timer);
        if (on) listen(true);
    }

    // Magnification hides the pointer without touching the owner's pointer scheme. Loaded at the first shake.
    void hidePointer() {
        if (!asked) {
            asked = true;
            if (const HMODULE library = LoadLibraryExW(L"Magnification.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
                const auto start = reinterpret_cast<BOOL(WINAPI*)()>(GetProcAddress(library, "MagInitialize"));
                if (start && start()) {
                    magShow = reinterpret_cast<BOOL(WINAPI*)(BOOL)>(GetProcAddress(library, "MagShowSystemCursor"));
                    magEnd = reinterpret_cast<BOOL(WINAPI*)()>(GetProcAddress(library, "MagUninitialize"));
                }
            }
        }
        if (magShow) hidden = magShow(FALSE) != FALSE;
    }
    // the real pointer first, then the arrow goes: never neither of the two
    void normal() {
        if (hidden) magShow(TRUE), hidden = false;
        if (shown) ShowWindow(window, SW_HIDE), shown = false;
    }
    void forget() {
        shake.reset();
        normal();
    }

    // The arrow with its tip at p; drawn again only for another height.
    void show(POINT p, int high) {
        if (high != drawn) {
            const arrow::Picture picture = arrow::draw((float)high);
            BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), picture.width, -picture.height, 1, 32, BI_RGB } };
            void* bits = nullptr;
            const HBITMAP next = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!next) return;
            std::copy(picture.pixels.begin(), picture.pixels.end(), static_cast<uint32_t*>(bits));
            SelectObject(memory, next);
            if (bitmap) DeleteObject(bitmap);
            bitmap = next;
            drawn = high;
            tip = { picture.tipX, picture.tipY };
            POINT at{ p.x - tip.x, p.y - tip.y }, from{};
            SIZE size{ picture.width, picture.height };
            BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(window, nullptr, &at, &size, memory, &from, 0, &blend, ULW_ALPHA);
        } else {
            POINT at{ p.x - tip.x, p.y - tip.y };
            UpdateLayeredWindow(window, nullptr, &at, nullptr, nullptr, nullptr, 0, nullptr, 0);
        }
        if (shown) return;
        SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        shown = true;
        hidePointer();   // only now that the arrow is there
    }

    void look() {
        const double now = seconds();
        POINT p;
        if (!GetCursorPos(&p)) {   // locked, or Windows asks for leave on a desktop of its own
            forget();
            return rest();
        }
        listen(inArea(p));
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        CURSORINFO c{ sizeof c };
        // while it is hidden by us, Windows is not asked whether a program hides it
        const bool busy = down(VK_LBUTTON) || down(VK_RBUTTON) || down(VK_MBUTTON) || down(VK_XBUTTON1) || down(VK_XBUTTON2)
            || (!hidden && GetCursorInfo(&c) && (!(c.flags & CURSOR_SHOWING) || !c.hCursor));
        UINT dpi = 96, other = 96;
        GetDpiForMonitor(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpi, &other);
        shake.pointer(p.x, p.y, dpi / 96., busy, now);
        const float size = shake.size(now);
        if (size > 1) show(p, (int)std::lround(arrow::kNormal * dpi / 96 * size));
        else normal();
        if (p.x != last.x || p.y != last.y) last = p, movedAt = now;
        else if (size == 1 && now - movedAt > kStill) rest();
    }

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (self && m == WM_INPUT) self->read(reinterpret_cast<HRAWINPUT>(l)), self->rouse();   // DefWindowProc frees the report
        if (self && m == WM_WTSSESSION_CHANGE && (w == WTS_SESSION_LOCK || w == WTS_CONSOLE_DISCONNECT || w == WTS_REMOTE_DISCONNECT)) {
            self->forget();
            self->rest();
        }
        if (m == WM_CLOSE) return 0;   // asked to close, the island's own window answers for the program
        return DefWindowProcW(h, m, w, l);
    }

    void run() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // pointer and window in true pixels
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        RegisterClassW(&wc);
        // layered and transparent: every click goes through it
        window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT,
            kClass, L"pointer", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        if (!window) return;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        memory = CreateCompatibleDC(nullptr);
        WTSRegisterSessionNotification(window, NOTIFY_FOR_THIS_SESSION);
        while (!ending) {
            if (on != allowed) {
                on = allowed;
                if (!on) forget(), rest();
                listen(on);
            }
            const HANDLE both[] = { wake, timer };
            const DWORD which = MsgWaitForMultipleObjectsEx(awake ? 2 : 1, both, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
            if (which == WAIT_OBJECT_0 + 1 && awake) look();
        }
        normal();
        listen(false);
        if (magEnd) magEnd();
        WTSUnRegisterSessionNotification(window);
        DestroyWindow(window);
        DeleteDC(memory);
        if (bitmap) DeleteObject(bitmap);
        CloseHandle(timer);
    }
};

BigPointer::BigPointer(std::function<void(int, bool, POINT)> wheel) : d(std::make_unique<Impl>()) {
    d->wheel = std::move(wheel);
    d->thread = std::thread([p = d.get()] { p->run(); });
}

BigPointer::~BigPointer() {
    d->ending = true;
    SetEvent(d->wake);
    d->thread.join();
    CloseHandle(d->wake);
}

void BigPointer::listenIn(const RECT& area) {
    const std::lock_guard held(d->lock);
    d->area = area;
}

bool BigPointer::hears() const {
    POINT p;
    return d->listening && GetCursorPos(&p) && d->inArea(p);
}

void BigPointer::allow(bool on) {
    d->allowed = on;
    SetEvent(d->wake);
}
