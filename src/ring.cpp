// The ring: how it looks, and its window, which has a thread of its own for as long as something is ringed.
#include "ring.h"
#include <shellscalingapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "user32.lib")

namespace ring {

// Pixel by pixel from the distance to the rounded box, so it is sharp at every size: no picture is scaled.
Picture draw(int wide, int high, float scale) {
    // DIP: from the box to the middle of the line, half the line, the black on both its sides, how far the glow goes
    const float off = 5 * scale, half = 1.5f * scale, black = scale, glow = 14 * scale;
    Picture out;
    out.edge = static_cast<int>(std::ceil(off + half + glow)) + 1;
    out.width = wide + 2 * out.edge, out.height = high + 2 * out.edge;
    out.pixels.resize(static_cast<size_t>(out.width) * out.height);
    const float across = wide / 2.f + off, down = high / 2.f + off, corner = std::min({ across, down, 12 * scale });
    for (int y = 0; y < out.height; y++)
        for (int x = 0; x < out.width; x++) {
            const float qx = std::abs(x + .5f - out.width / 2.f) - (across - corner),
                        qy = std::abs(y + .5f - out.height / 2.f) - (down - corner);
            // how far outside the line's middle; negative inside
            const float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - corner;
            if (d < -(half + black) - 1) continue;
            const auto band = [d](float from, float to) { return std::clamp(d - from + .5f, 0.f, 1.f) - std::clamp(d - to + .5f, 0.f, 1.f); };
            const float line = band(-half, half), dark = .35f * (band(-half - black, -half) + band(half, half + black)),
                        past = std::clamp((d - half) / glow, 0.f, 1.f),
                        light = .45f * (1 - past) * (1 - past) * std::clamp(d - half + .5f, 0.f, 1.f);
            // the glow, the black over it, the line over both; premultiplied
            const float orange = line + light * (1 - dark) * (1 - line), alpha = line + (dark + light * (1 - dark)) * (1 - line);
            const auto part = [](float v) { return static_cast<uint32_t>(std::lround(v)); };
            out.pixels[static_cast<size_t>(y) * out.width + x] =
                part(alpha * 255) << 24 | part(orange * 0xd9) << 16 | part(orange * 0x77) << 8 | part(orange * 0x57);
        }
    return out;
}

}

namespace {

constexpr wchar_t kClass[] = L"CarmonaRing";
constexpr double Come = .35, Glide = .25, Go = .15, Breath = 1.8;   // s

double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// 0 to 1, softly into place
float ease(double done) {
    const float left = 1 - static_cast<float>(std::clamp(done, 0.0, 1.0));
    return 1 - left * left * left;
}

}

struct Ring::Impl {
    std::mutex lock;                        // over the next four
    RECT want{};
    bool calm = false, ending = false, running = false;
    std::atomic<HWND> window{};
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::thread thread;
    // the thread's own
    HDC memory = nullptr;
    RECT drawn{};                           // the box whose ring the window holds

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_CLOSE) return 0;        // asked to close, the island's own window answers for the program
        return DefWindowProcW(h, m, w, l);
    }

    // The ring round `box`, this much of it. Drawn anew only for another box: breathing is the window's alpha.
    void paint(HWND h, const RECT& box, float alpha) {
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, static_cast<BYTE>(std::lround(std::clamp(alpha, 0.f, 1.f) * 255)), AC_SRC_ALPHA };
        if (EqualRect(&box, &drawn)) {
            UpdateLayeredWindow(h, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
            return;
        }
        UINT dpi = 96, other = 96;
        GetDpiForMonitor(MonitorFromRect(&box, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpi, &other);
        const ring::Picture picture = ring::draw(box.right - box.left, box.bottom - box.top, dpi / 96.f);
        const BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), picture.width, -picture.height, 1, 32, BI_RGB } };
        void* bits = nullptr;
        const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap) return;
        std::copy(picture.pixels.begin(), picture.pixels.end(), static_cast<uint32_t*>(bits));
        const HGDIOBJ before = SelectObject(memory, bitmap);
        POINT at{ box.left - picture.edge, box.top - picture.edge }, from{};
        SIZE size{ picture.width, picture.height };
        if (UpdateLayeredWindow(h, nullptr, &at, &size, memory, &from, 0, &blend, ULW_ALPHA)) drawn = box;
        SelectObject(memory, before);
        DeleteObject(bitmap);
    }

    void run() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // the box is in true pixels
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        RegisterClassW(&wc);
        // layered and transparent: every click goes through it
        const HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT,
            kClass, L"ring", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        window = h;
        memory = CreateCompatibleDC(nullptr);
        drawn = {};
        RECT target{}, from{}, box{};        // where it goes, where it came from, where it is
        const double came = seconds();
        double moved = came - Glide, went = 0;
        bool shown = false;
        for (;;) {
            const double now = seconds();
            bool still;
            {
                const std::lock_guard held(lock);
                still = calm;
                const bool gone = IsRectEmpty(&want) && went && (still || IsRectEmpty(&target) || now - went >= Go);
                if (ending || gone) {
                    running = false;
                    break;
                }
                if (IsRectEmpty(&want)) {
                    if (!went) went = now;
                } else {
                    went = 0;
                    if (IsRectEmpty(&target)) from = box = target = want;
                    else if (!EqualRect(&want, &target)) from = box, target = want, moved = now;
                }
            }
            const float glided = still ? 1 : ease((now - moved) / Glide), in = still ? 1 : ease((now - came) / Come);
            const auto between = [glided](LONG a, LONG b) { return a + std::lround((b - a) * glided); };
            box = { between(from.left, target.left), between(from.top, target.top), between(from.right, target.right),
                    between(from.bottom, target.bottom) };
            if (!IsRectEmpty(&box)) {
                // it comes from 1.3 times its size, and once there it breathes
                const float grow = .15f * (1 - in);
                RECT sized = box;
                InflateRect(&sized, std::lround((box.right - box.left) * grow), std::lround((box.bottom - box.top) * grow));
                float alpha = in;
                if (!still && in >= 1) alpha = .85f + .15f * static_cast<float>(std::cos((now - came - Come) / Breath * 6.283185307));
                if (went && !still) alpha *= 1 - static_cast<float>((now - went) / Go);
                paint(h, sized, alpha);
                if (!shown) SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW), shown = true;
            }
            const bool moving = went || (!still && (glided < 1 || in < 1));
            MsgWaitForMultipleObjects(1, &wake, FALSE, moving ? 16 : still ? INFINITE : 33, QS_ALLINPUT);
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        }
        window = nullptr;
        DestroyWindow(h);
        DeleteDC(memory);
    }
};

Ring::Ring() : d(std::make_unique<Impl>()) {}

Ring::~Ring() {
    {
        const std::lock_guard held(d->lock);
        d->ending = true;
    }
    SetEvent(d->wake);
    if (d->thread.joinable()) d->thread.join();
    CloseHandle(d->wake);
}

void Ring::show(const RECT& box) {
    const std::lock_guard held(d->lock);
    d->want = box;
    if (!d->running && !IsRectEmpty(&box)) {
        if (d->thread.joinable()) d->thread.join();   // the one before has run out
        d->running = true;
        d->thread = std::thread([p = d.get()] { p->run(); });
    }
    SetEvent(d->wake);
}

void Ring::still(bool on) {
    const std::lock_guard held(d->lock);
    d->calm = on;
    SetEvent(d->wake);
}

HWND Ring::window() const { return d->window; }
