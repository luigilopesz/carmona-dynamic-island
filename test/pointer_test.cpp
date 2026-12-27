// The big pointer's tests. One line per failure, exit code 1 on any failure.
//   pointer_test            nothing on the screen: when it grows and how large; the arrow, drawn in memory, and the sheet
//                           build\pointer.png; and the thread itself with its view of Windows made up, so that nothing
//                           is shown and nobody's pointer is hidden
//   pointer_test --screen   about 25 s on screen, only by hand: over its own backdrop, with made-up positions instead of
//                           the mouse. It does hide the real pointer, and kills a helper of its own while that is hidden.
#include "pointer.h"
#include "shake.h"
#include <windows.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <timeapi.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <wtsapi32.h>
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "winmm.lib")

namespace {

int failures = 0;
std::string test;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s (line %d): %s\n", test.c_str(), line, what);
}
void within(double got, double low, double high, const char* what, int line) {
    if (got >= low && got <= high) return;
    ++failures;
    std::printf("FAIL %s (line %d): %s is %g, wanted %g to %g\n", test.c_str(), line, what, got, low, high);
}
#define CHECK(c) check((c), #c, __LINE__)
#define WITHIN(got, low, high) within((got), (low), (high), #got, __LINE__)

constexpr double kPi = 3.14159265358979323846;

// ---------- paths: where the pointer is at which time, screen pixels ----------
struct Key { double t, x, y; };
using Keys = std::vector<Key>;   // between two the hand speeds up and slows down again; two at one time are a jump

Key at(const Keys& k, double t) {
    if (t <= k.front().t) return k.front();
    for (size_t i = 1; i < k.size(); i++)
        if (t < k[i].t) {
            const Key a = k[i - 1], b = k[i];
            const double u = .5 - .5 * std::cos(kPi * (t - a.t) / (b.t - a.t));
            return { t, a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u };
        }
    return k.back();
}

// Left and right about cx, cy: `swings` strokes of about `width` px and `swing` s each, none like the one before.
Keys shaken(double width, double swing, int swings, double start = .5, double cx = 900, double cy = 500) {
    static const double wide[] = { 1, .85, 1.1, .9, 1.05, .8, 1.15, .95 }, slow[] = { 1, .92, 1.08, .96, 1.04 };
    Keys k{ { start, cx - width / 2, cy } };
    double t = start;
    for (int i = 0; i < swings; i++) {
        t += swing * slow[i % 5];
        k.push_back({ t, cx + (i % 2 ? -1 : 1) * width / 2 * wide[i % 8], cy + (i % 3 - 1) * width * .05 });
    }
    return k;
}
Keys turnedBy(Keys k, double degrees) {
    const double c = std::cos(degrees * kPi / 180), s = std::sin(degrees * kPi / 180);
    for (Key& p : k) {
        const double x = p.x - 900, y = p.y - 500;
        p.x = 900 + x * c - y * s;
        p.y = 500 + x * s + y * c;
    }
    return k;
}
Keys circle(double radius, double seconds) {
    Keys k;
    for (int i = 0; i <= 100; i++)
        k.push_back({ .5 + seconds * i / 100, 900 + radius * std::cos(2 * kPi * i / 100), 500 + radius * std::sin(2 * kPi * i / 100) });
    return k;
}

struct Run {
    std::vector<std::pair<double, float>> sizes;   // time, size at every look
    float largest = 1, atEnd = 1;
};
// The mouse reports `rate` times a second; the pointer is looked at every 17 ms, as the program does, or at every report.
Run run(const Keys& path, int rate, double scale, bool everyReport = false, bool busy = false) {
    Shake shake;
    Run r;
    const double end = path.back().t + 2.5, look = everyReport ? 1.0 / rate : .017;
    for (double t = 0; t < end; t += look) {
        const Key p = at(path, std::floor(t * rate + 1e-9) / rate);
        shake.pointer(std::round(p.x), std::round(p.y), scale, busy, t);
        const float size = shake.size(t);
        r.sizes.push_back({ t, size });
        r.largest = std::max(r.largest, size);
    }
    r.atEnd = shake.size(end);
    return r;
}

struct Named { const char* name; Keys path; };
template <class F> void everyWay(const std::vector<Named>& paths, F then) {
    for (const Named& n : paths)
        for (int rate : { 60, 125, 1000 })
            for (double scale : { 1.0, 1.5 })
                for (bool every : { false, true }) {
                    test = std::string(n.name) + ", " + std::to_string(rate) + " reports/s, " + std::to_string((int)(scale * 100)) + " %" + (every ? ", every report" : "");
                    then(n, run(n.path, rate, scale, every));
                }
}

// ---------- when ----------
void shakesGrowIt() {
    Keys travelled = shaken(300, .09, 12, .8, 750, 500);
    travelled.insert(travelled.begin(), { .5, 100, 950 });
    everyWay({ { "fast and wide", shaken(600, .075, 14) }, { "fast and small", shaken(150, .075, 14) },
               { "moderate and wide", shaken(600, .14, 10) }, { "moderate and small", shaken(150, .14, 10) },
               { "slanted", turnedBy(shaken(300, .09, 12), 35) }, { "after a long way", travelled } },
        [](const Named&, const Run& r) {
            WITHIN(r.largest, Shake::kLargest, Shake::kLargest);
            CHECK(r.atEnd == 1);
        });
}

void ordinaryUseDoesNot() {
    Keys along{ { .5, 500, 400 } };   // along a line slowly, back to the next one fast, three times
    for (int i = 0; i < 3; i++) {
        along.push_back({ along.back().t + 1.2, 1100, 400.0 + 30 * i });
        along.push_back({ along.back().t + .2, 500, 430.0 + 30 * i });
    }
    Keys still;   // the wheel turns: the pointer stays where it is, or trembles
    for (int i = 0; i < 100; i++) still.push_back({ .5 + i * .03, 900.0 + i % 3, 500.0 + i % 2 });
    everyWay({ { "a flick across the screen and back", { { .5, 100, 500 }, { .62, 1800, 520 }, { .74, 110, 505 } } },
               { "a circle drawn once", circle(250, .7) },
               { "a small quick circle", circle(60, .25) },
               { "scrolling", still },
               { "jumps by a program", { { 1, 100, 100 }, { 1, 1700, 900 }, { 1.3, 1700, 900 }, { 1.3, 100, 100 }, { 1.6, 100, 100 }, { 1.6, 900, 100 } } },
               { "aiming, past the target and back", { { .5, 100, 900 }, { .8, 1360, 300 }, { .95, 1280, 340 }, { 1.05, 1310, 325 } } },
               { "a slow wiggle while reading", shaken(140, .35, 12) },
               { "a short lazy wiggle", shaken(80, .2, 16) },
               { "a tremble", shaken(40, .06, 24) },
               { "along the lines", along } },
        [](const Named&, const Run& r) { CHECK(r.largest == 1); });
    for (int rate : { 60, 125, 1000 })
        for (double scale : { 1.0, 1.5 }) {
            test = "dragging";
            CHECK(run(shaken(600, .075, 14), rate, scale, false, true).largest == 1);
        }
}

// The fast shake against docs/research/mac-pointer.md; smooth, as agreed, where the Mac steps, and 2 s before it shrinks.
void sizeOverTime() {
    test = "size over time";
    const Keys path = shaken(600, .075, 16);
    const double lastTurn = path[path.size() - 2].t;
    const Run r = run(path, 1000, 1);
    double first = 0, largest = 0, shrinking = 0, gone = 0, before = 1, most = 0;
    bool between = false, fell = false;
    for (auto [t, s] : r.sizes) {
        if (!first && s > 1) first = t;
        if (first && s > 1 && s < 3) between = true;
        if (!largest && s >= 4.99f) largest = t;
        if (first && t < lastTurn && s < before - .001) fell = true;
        if (largest && !shrinking && s < 4.99f) shrinking = t;
        if (shrinking && !gone && s == 1) gone = t;
        most = std::max(most, std::fabs(s - before));
        CHECK(s >= 1 && s <= Shake::kLargest);
        before = s;
    }
    int turns = 0;   // made before the first reaction
    for (size_t i = 1; i + 1 < path.size(); i++) turns += path[i].t < first;
    WITHIN(turns, 4, 6);                        // Mac: 5 to 6
    WITHIN(largest - first, .25, .45);          // Mac: 0.28 to 0.37, plus the smooth step's end
    CHECK(between);                             // no jump straight to 3x
    CHECK(!fell);                               // unbroken shaking only grows it
    WITHIN(most, 0, 1.3);                       // times per 1/60 s; the Mac's fastest shrink frame is 1
    WITHIN(shrinking - lastTurn, 1.98, 2.06);   // the owner's 2 s, plus the looks that see the turn and the end
    WITHIN(gone - shrinking, .06, .17);         // Mac: 0.07 to 0.17

    test = "a button takes it away at once";
    Shake shake;
    double t = 0;
    for (; t < 1.3; t += .017) {
        const Key p = at(path, t);
        shake.pointer(p.x, p.y, 1, false, t);
    }
    CHECK(shake.size(t) > 3);
    shake.pointer(900, 500, 1, true, t);
    CHECK(shake.size(t) == 1);
}

// Large for 2 s after the shake's last turn. Moving about meanwhile, turning less often than a shake does, changes nothing;
// shaken again, the 2 s start over.
void staysAfterwards() {
    // the size just after the last turn, how far from it until 1.9 s after, and how long after that turn it is 1 again
    const auto after = [](const Keys& path, double lastTurn) {
        float held = 0;
        double off = 0, gone = 0;
        for (auto [t, s] : run(path, 1000, 1).sizes) {
            if (t < lastTurn + .15) held = s;
            else if (t < lastTurn + 1.9) off = std::max(off, (double)std::fabs(s - held));
            if (t > lastTurn && !gone && s == 1) gone = t - lastTurn;
        }
        CHECK(held > 3 && held < Shake::kLargest);   // there is room to grow
        WITHIN(off, 0, 0);
        WITHIN(gone, 2.1, 2.18);   // 2 s, the shrink, and two looks: one sees the turn, one the end
    };

    test = "stays, moved about with a turn every 0.4 s";
    Keys path = shaken(600, .075, 8);   // the last stroke goes left: on that way first, then to and fro
    const Key end = path.back();
    const double lastTurn = path[path.size() - 2].t;
    for (int i = 0; i < 8; i++) path.push_back({ path.back().t + .4, i % 2 ? end.x : end.x - 300, end.y });
    after(path, lastTurn);

    test = "stays, shaken again 1 s later";
    path = shaken(600, .075, 8);
    const Keys again = shaken(600, .075, 6, path.back().t + 1);
    path.insert(path.end(), again.begin(), again.end());
    const Run r = run(path, 1000, 1);
    double gone = 0;
    for (auto [t, s] : r.sizes)
        if (t > 1 && !gone && s == 1) gone = t;
    WITHIN(gone - path[path.size() - 2].t, 2.1, 2.18);
}

// ---------- the arrow ----------
struct Pixel { int a, c; };   // alpha, and the colour (the arrow is white and black: all three alike)
Pixel pixel(const arrow::Picture& p, int x, int y) {
    if (x < 0 || y < 0 || x >= p.width || y >= p.height) return { 0, 0 };
    const uint32_t v = p.pixels[(size_t)y * p.width + x];
    return { (int)(v >> 24), (int)(v & 255) };
}
// The tip as the pixels themselves give it: the left edge stands upright, and below the tip the right one falls at 45
// degrees, so a row's two ends say where they meet.
void tipFromPixels(const arrow::Picture& p, float high) {
    const int row = p.tipY + (int)std::lround(.4f * high);
    int first = -1, last = -1;
    for (int x = 0; x < p.width; x++)
        if (pixel(p, x, row).c >= 100) {
            if (first < 0) first = x;
            last = x;
        }
    CHECK(first >= 0);
    if (first < 0) return;
    const double left = first + 1 - pixel(p, first, row).c / 255.0;
    const double right = last + .5 + (pixel(p, last, row).c / 255.0 - .5) * std::sqrt(2.0);
    const double top = row + .5 - (right - left);
    WITHIN(left - p.tipX, -.5, .5);
    WITHIN(top - p.tipY, -.5, .5);
}
void theArrow() {
    for (float high : { 19.f, 28.5f, 38.f, 57.f, 95.f, 142.5f, 285.f }) {   // 1x, 2x and the largest, at 100 % and more
        test = "arrow " + std::to_string((int)high) + " px";
        const arrow::Picture p = arrow::draw(high);
        CHECK(p.pixels.size() == (size_t)p.width * p.height);
        tipFromPixels(p, high);
        const float k = high / 100;   // the research's units: 100 high, tip at 0, 0
        auto at = [&](float x, float y) { return pixel(p, p.tipX + (int)(x * k), p.tipY + (int)(y * k)); };
        // black inside, a white edge, a soft black shadow below it
        CHECK(at(18, 45).a == 255 && at(18, 45).c == 0);
        if (high >= 57) CHECK(at(2.6f, 40).a == 255 && at(2.6f, 40).c == 255);
        WITHIN(at(30, 106).a, 10, 80);
        CHECK(at(30, 106).c == 0);
        // as wide and as high as measured: 63.7 to 100
        int widest = 0, lowest = 0;
        for (int y = 0; y < p.height; y++)
            for (int x = 0; x < p.width; x++)
                if (pixel(p, x, y).c >= 100) widest = std::max(widest, x + 1 - p.tipX), lowest = std::max(lowest, y + 1 - p.tipY);
        WITHIN(widest - .637 * high, -1.5, 1);
        WITHIN(lowest - high, -1.5, 1);
        // nothing is cut off: the picture's rim is all but empty
        int rim = 0;
        for (int x = 0; x < p.width; x++) rim = std::max({ rim, pixel(p, x, 0).a, pixel(p, x, p.height - 1).a });
        for (int y = 0; y < p.height; y++) rim = std::max({ rim, pixel(p, 0, y).a, pixel(p, p.width - 1, y).a });
        WITHIN(rim, 0, 3);
    }
}

// ---------- Windows, made up ----------
// Points this program's import of a function somewhere else and returns where it pointed before.
void* redirect(const char* function, void* to) {
    BYTE* const base = (BYTE*)GetModuleHandleW(nullptr);
    const auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto* dll = (const IMAGE_IMPORT_DESCRIPTOR*)(base + imports); dll->Name; dll++) {
        auto* name = (const IMAGE_THUNK_DATA*)(base + dll->OriginalFirstThunk);
        for (auto* slot = (IMAGE_THUNK_DATA*)(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) || std::strcmp(((const IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData))->Name, function)) continue;
            void* const before = (void*)slot->u1.Function;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = (ULONGLONG)to;
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            return before;
        }
    }
    std::printf("FAILED: %s is not among the imports\n", function);
    std::exit(1);   // going on would reach the real one
}

double seconds() {
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    return (double)now.QuadPart / rate.QuadPart;
}

// The made-up pointer: at rest where it was last, shaken (smoothly, or in jumps that hold long enough for a frame to
// reach the screen), or drifting along. About fromX, fromY.
enum class Moving { Still, Shaken, Stepped, Drifting };
constexpr double kHold = .08;   // of one such jump
std::atomic<Moving> moving{ Moving::Still };
std::atomic<long> fromX{ 600 }, fromY{ 400 }, atX{ 600 }, atY{ 400 };
std::atomic<int> looks{ 0 };
BOOL WINAPI madePointer(LPPOINT p) {
    ++looks;
    const double t = seconds();
    if (moving == Moving::Shaken) {   // a turn every tenth of a second, 250 px apart
        const double u = std::fmod(t * 10, 2.0);
        atX = fromX + (long)(250 * (u < 1 ? u : 2 - u));
    } else if (moving == Moving::Stepped) atX = fromX + 250 * (long)(std::fmod(std::floor(t / kHold), 2.0));
    else if (moving == Moving::Drifting) atX = fromX + (long)(std::fmod(t, 4.0) * 40);
    if (moving != Moving::Still) atY = fromY.load();
    *p = { atX, atY };
    return TRUE;
}
std::atomic<bool> buttonDown{ false }, hiddenByProgram{ false };
SHORT WINAPI madeKey(int key) { return key == VK_LBUTTON && buttonDown ? SHRT_MIN : (SHORT)0; }
BOOL WINAPI madeCursorInfo(PCURSORINFO c) {
    c->flags = hiddenByProgram ? 0 : CURSOR_SHOWING;
    c->hCursor = (HCURSOR)1;
    return TRUE;
}

// The Magnification library, never loaded: what it would have been asked to do is noted here.
std::atomic<bool> pointerShown{ true }, magUp{ false };
std::atomic<int> magLoads{ 0 }, hides{ 0 };
BOOL WINAPI magInit() { magUp = true; return TRUE; }
BOOL WINAPI magUninit() { magUp = false; return TRUE; }
BOOL WINAPI magShow(BOOL show) {
    if (!show) ++hides;
    pointerShown = show != FALSE;
    return TRUE;
}
decltype(&LoadLibraryExW) realLoad;
HMODULE WINAPI madeLoad(LPCWSTR name, HANDLE file, DWORD flags) {
    if (!std::wcsstr(name, L"Magnification")) return realLoad(name, file, flags);
    ++magLoads;
    return (HMODULE)&magLoads;
}
decltype(&GetProcAddress) realFind;
FARPROC WINAPI madeFind(HMODULE m, LPCSTR name) {
    if (m != (HMODULE)&magLoads) return realFind(m, name);
    return !std::strcmp(name, "MagInitialize") ? (FARPROC)magInit : !std::strcmp(name, "MagUninitialize") ? (FARPROC)magUninit
        : !std::strcmp(name, "MagShowSystemCursor") ? (FARPROC)magShow : nullptr;
}

// The arrow's window is never shown. Its picture and its place are Windows' own work all the same, on a hidden window.
std::atomic<bool> arrowShown{ false };
std::atomic<int> refused{ 0 };
BOOL WINAPI madePlace(HWND, HWND, int, int, int, int, UINT flags) {
    if (flags & SWP_SHOWWINDOW) arrowShown = true;
    return TRUE;
}
BOOL WINAPI madeShow(HWND, int how) {
    if (how == SW_HIDE) arrowShown = false;
    return TRUE;
}
decltype(&UpdateLayeredWindow) realLayered;
BOOL WINAPI countedLayered(HWND h, HDC to, POINT* at, SIZE* size, HDC from, POINT* corner, COLORREF key, BLENDFUNCTION* blend, DWORD flags) {
    const BOOL done = realLayered(h, to, at, size, from, corner, key, blend, flags);
    if (!done) ++refused;
    return done;
}
std::atomic<bool> listens{ false };
BOOL WINAPI madeRawInput(PCRAWINPUTDEVICE d, UINT, UINT) {
    listens = !(d->dwFlags & RIDEV_REMOVE);
    return TRUE;
}

// Raw input's reports, made up: the message says where the report lies, and the island's reading of it is this.
UINT WINAPI madeReport(HRAWINPUT report, UINT, LPVOID data, PUINT, UINT) {
    if (!report) return (UINT)-1;
    std::memcpy(data, report, sizeof(RAWINPUT));
    return sizeof(RAWINPUT);
}
RAWINPUT made(USHORT flags, int delta, bool device) {
    RAWINPUT r{};
    r.header.dwType = RIM_TYPEMOUSE;
    r.header.hDevice = device ? (HANDLE)1 : nullptr;   // a precision touchpad has none
    r.data.mouse.usButtonFlags = flags;
    r.data.mouse.usButtonData = (USHORT)delta;
    return r;
}

// ---------- the Windows part ----------
HWND pointerWindow() {
    for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"CarmonaPointer", nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(h, &process);
        if (process == GetCurrentProcessId()) return h;
    }
    return nullptr;
}
template <class F> bool soon(F f, double within_ = 2) {
    for (const double end = seconds() + within_; seconds() < end; Sleep(1))
        if (f()) return true;
    return f();
}
void shakeFor(double howLong) {
    moving = Moving::Shaken;
    PostMessageW(pointerWindow(), WM_INPUT, 0, 0);   // the sign that the mouse moves
    Sleep((DWORD)(howLong * 1000));
}
void letRest() {
    moving = Moving::Still;
    Sleep(2600);   // the arrow's 2 s and its shrink, then lying still long enough to sleep again
}
// the processor time of the thread, in per cent of one core
double cost(HANDLE thread, double howLong) {
    ULONG64 before = 0, after = 0;
    const unsigned long long from = __rdtsc();
    QueryThreadCycleTime(thread, &before);
    Sleep((DWORD)(howLong * 1000));
    QueryThreadCycleTime(thread, &after);
    return 100.0 * (after - before) / (__rdtsc() - from);
}

// Raw input asked of Windows itself: what it takes is registered, to this part's own window.
void listensForReal() {
    test = "raw input, for real";
    BigPointer pointer;
    CHECK(soon([] {
        RAWINPUTDEVICE d[4];
        UINT n = 4;
        const UINT got = GetRegisteredRawInputDevices(d, &n, sizeof *d);
        for (UINT i = 0; i < got && got != (UINT)-1; i++)
            if (d[i].usUsagePage == 1 && d[i].usUsage == 2 && (d[i].dwFlags & RIDEV_INPUTSINK) && d[i].hwndTarget == pointerWindow()) return true;
        return false;
    }));
}

// The wheel near the island (13-scroll.md): the area is told, the pointer is made up, and so are the reports.
struct Step { int delta; bool touchpad; POINT at; };
void hearsTheWheel() {
    static const RAWINPUT pad = made(RI_MOUSE_WHEEL, -37, false), notch = made(RI_MOUSE_WHEEL, 120, true),
                          sideways = made(RI_MOUSE_HWHEEL, 120, true), move = made(0, 0, true);
    static std::mutex lock;
    static std::vector<Step> steps;
    const auto send = [](const RAWINPUT& r) { PostMessageW(pointerWindow(), WM_INPUT, 0, (LPARAM)&r); };
    const auto count = [] { std::lock_guard held(lock); return steps.size(); };
    const auto is = [](size_t i, int delta, bool touchpad, long x, long y) {
        std::lock_guard held(lock);
        return i < steps.size() && steps[i].delta == delta && steps[i].touchpad == touchpad && steps[i].at.x == x && steps[i].at.y == y;
    };
    moving = Moving::Still;
    atX = 600, atY = 400;
    BigPointer pointer([](int delta, bool touchpad, POINT at) {
        std::lock_guard held(lock);
        steps.push_back({ delta, touchpad, at });
    });
    pointer.listenIn({ 500, 300, 700, 500 });

    test = "the wheel: the first step out of rest";
    CHECK(soon([] { return pointerWindow() && listens; }));
    CHECK(pointer.hears());
    send(pad);
    CHECK(soon([&] { return count() == 1; }));
    CHECK(is(0, -37, true, 600, 400));

    test = "the wheel: awake in the area";
    Sleep(60);             // awake, and the timer has looked
    CHECK(listens && pointer.hears());
    send(notch), send(pad);
    CHECK(soon([&] { return count() == 3; }));
    CHECK(is(1, 120, false, 600, 400) && is(2, -37, true, 600, 400));   // the mouse's and the touchpad's
    send(sideways), send(move);
    Sleep(50);
    CHECK(count() == 3);   // one turn, counted once, and only up and down

    test = "the wheel: outside the area";
    Sleep(500);            // at rest again
    send(move);            // the mouse moves
    atX = 900;
    CHECK(soon([] { return !listens; }, .1));   // as ever: a fast mouse wakes nobody
    CHECK(!pointer.hears());
    send(pad);
    Sleep(30);
    CHECK(count() == 3);
    atX = 610;             // and back, while it is still awake
    CHECK(soon([] { return listens.load(); }, .1));
    CHECK(pointer.hears());
    send(notch);
    CHECK(soon([&] { return count() == 4; }));
    CHECK(is(3, 120, false, 610, 400));
    Sleep(500);
    atX = 900;             // put there while it rests: it listens as at rest, and the wheel there is nobody's
    CHECK(listens && !pointer.hears());
    send(notch);
    Sleep(50);
    CHECK(count() == 4);

    test = "the wheel: not allowed";
    atX = 600;
    CHECK(soon([&] { return pointer.hears(); }, .1));
    pointer.allow(false);  // full screen, or paused: the window's own message is the one that counts
    CHECK(soon([&] { return !pointer.hears(); }, .1));
}

void theWindowsPart() {
    listensForReal();
    redirect("GetCursorPos", (void*)madePointer);
    redirect("GetAsyncKeyState", (void*)madeKey);
    redirect("GetCursorInfo", (void*)madeCursorInfo);
    realLoad = (decltype(realLoad))redirect("LoadLibraryExW", (void*)madeLoad);
    realFind = (decltype(realFind))redirect("GetProcAddress", (void*)madeFind);
    redirect("SetWindowPos", (void*)madePlace);
    redirect("ShowWindow", (void*)madeShow);
    realLayered = (decltype(realLayered))redirect("UpdateLayeredWindow", (void*)countedLayered);
    redirect("RegisterRawInputDevices", (void*)madeRawInput);
    redirect("GetRawInputData", (void*)madeReport);
    hearsTheWheel();
    {
        BigPointer pointer;
        test = "at rest";
        CHECK(soon([] { return pointerWindow() && listens; }));
        looks = 0;
        Sleep(500);
        CHECK(looks == 0);       // no wake-up
        CHECK(magLoads == 0);    // nothing loaded before the first shake
        DWORD process = 0;
        const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetWindowThreadProcessId(pointerWindow(), &process));

        test = "the mouse moves";
        moving = Moving::Drifting;
        PostMessageW(pointerWindow(), WM_INPUT, 0, 0);
        Sleep(100);
        CHECK(!listens);         // however often it reports: not one more of them arrives
        looks = 0;
        const double listening = cost(thread, 2);
        WITHIN(looks, 60, 121);  // 60 a second at most
        std::printf("listening: %.3f %% of one core\n", listening);
        WITHIN(listening, 0, 1);
        CHECK(!arrowShown && pointerShown);
        letRest();
        CHECK(listens);

        test = "shaken";
        shakeFor(1.2);
        CHECK(arrowShown && !pointerShown);
        CHECK(magLoads == 1 && magUp);
        moving = Moving::Still;
        Sleep(60);               // still large, and the pointer no longer moves
        POINT p{ atX, atY };
        UINT dpi = 96, other = 96;
        GetDpiForMonitor(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpi, &other);
        const arrow::Picture largest = arrow::draw((float)std::lround(arrow::kNormal * dpi / 96 * Shake::kLargest));
        RECT window{};
        GetWindowRect(pointerWindow(), &window);
        CHECK(window.right - window.left == largest.width && window.bottom - window.top == largest.height);
        CHECK(window.left + largest.tipX == p.x && window.top + largest.tipY == p.y);   // the tip on the pointer
        CHECK(refused == 0);                          // Windows took every picture and every move
        CHECK(!IsWindowVisible(pointerWindow()));     // and nothing of it was on the screen
        letRest();
        CHECK(!arrowShown && pointerShown);
        CHECK(listens);

        test = "not allowed";
        shakeFor(1);
        pointer.allow(false);
        CHECK(soon([] { return pointerShown && !arrowShown && !listens; }, .1));
        shakeFor(.8);
        CHECK(pointerShown && !arrowShown);
        pointer.allow(true);
        CHECK(soon([] { return listens.load(); }, .1));
        letRest();

        test = "a button goes down";
        shakeFor(1);
        CHECK(!pointerShown);
        buttonDown = true;
        CHECK(soon([] { return pointerShown && !arrowShown; }, .1));
        buttonDown = false;
        letRest();

        test = "the screen is locked";
        shakeFor(1);
        CHECK(!pointerShown);
        moving = Moving::Still;
        PostMessageW(pointerWindow(), WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
        CHECK(soon([] { return pointerShown && !arrowShown; }, .05));
        letRest();

        test = "a program hides the pointer";
        hiddenByProgram = true;
        const int before = hides;
        shakeFor(1);
        CHECK(!arrowShown && hides == before);
        hiddenByProgram = false;
        letRest();

        test = "destroyed while large";
        shakeFor(1);
        CHECK(!pointerShown);
        CloseHandle(thread);
    }
    CHECK(pointerShown && !magUp);
    CHECK(!pointerWindow());
}

// ---------- the sheet ----------
// 32 bpp, rows from the top, to draw on with GDI and by hand.
struct Sheet {
    int width, height;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = nullptr;
    uint32_t* px = nullptr;
    Sheet(int w, int h) : width(w), height(h) {
        BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void**)&px, nullptr, 0);
        SelectObject(dc, bitmap);
        SetBkMode(dc, TRANSPARENT);
        fill(0, 0, w, h, 0xf0f0f0);
    }
    ~Sheet() {
        DeleteDC(dc);
        DeleteObject(bitmap);
    }
    void dot(int x, int y, uint32_t colour) {
        if (x >= 0 && y >= 0 && x < width && y < height) px[y * width + x] = colour;
    }
    void fill(int x, int y, int w, int h, uint32_t colour) {
        GdiFlush();
        for (int j = y; j < y + h; j++)
            for (int i = x; i < x + w; i++) dot(i, j, colour);
    }
    void text(int x, int y, const char* words, uint32_t colour = 0) {
        SetTextColor(dc, RGB(colour >> 16 & 255, colour >> 8 & 255, colour & 255));
        TextOutA(dc, x, y, words, (int)std::strlen(words));
        GdiFlush();
    }
    // the arrow over what is there, its tip at x, y, each pixel `zoom` wide
    void arrow(const arrow::Picture& p, int x, int y, int zoom = 1) {
        GdiFlush();
        for (int j = 0; j < p.height * zoom; j++)
            for (int i = 0; i < p.width * zoom; i++) {
                const int atx = x + i - p.tipX * zoom, aty = y + j - p.tipY * zoom;
                if (atx < 0 || aty < 0 || atx >= width || aty >= height) continue;
                const uint32_t top = p.pixels[(size_t)(j / zoom) * p.width + i / zoom], under = px[aty * width + atx];
                uint32_t out = 0;
                for (int c = 0; c < 24; c += 8) out |= ((top >> c & 255) + (under >> c & 255) * (255 - (top >> 24)) / 255) << c;
                px[aty * width + atx] = out;
            }
    }
    // red marks that end just short of the tip, one level with it and one above it
    void marks(int x, int y, int gap = 3) {
        for (int i = gap; i < gap + 10; i++) dot(x - i, y, 0xe00000), dot(x, y - i, 0xe00000);
    }
    void save(const std::wstring& path) {
        GdiFlush();
        for (int i = 0; i < width * height; i++) px[i] |= 0xff000000;
        winrt::com_ptr<IWICImagingFactory> wic;
        winrt::com_ptr<IWICStream> stream;
        winrt::com_ptr<IWICBitmapEncoder> encoder;
        winrt::com_ptr<IWICBitmapFrameEncode> frame;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
        winrt::check_hresult(wic->CreateStream(stream.put()));
        winrt::check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
        winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        winrt::check_hresult(frame->Initialize(nullptr));
        winrt::check_hresult(frame->SetSize(width, height));
        winrt::check_hresult(frame->SetPixelFormat(&format));
        winrt::check_hresult(frame->WritePixels(height, width * 4, width * height * 4, (BYTE*)px));
        winrt::check_hresult(frame->Commit());
        winrt::check_hresult(encoder->Commit());
    }
};

void sheet() {
    Sheet s(1100, 650);
    const char* names[] = { "1x", "2x", "5x, the largest" };
    for (int row = 0; row < 2; row++) {
        const int top = row ? 190 : 0, tall = row ? 250 : 190;
        s.text(10, top + 8, row ? "at 150 %: 28, 57 and 142 px" : "at 100 %: 19, 38 and 95 px");
        s.fill(430, top, 420, tall, 0x202020);
        const float highs[] = { row ? 28.f : 19.f, row ? 57.f : 38.f, row ? 142.f : 95.f };
        for (int half = 0; half < 2; half++)
            for (int i = 0; i < 3; i++) {
                const int x = 50 + half * 430 + i * 110, y = top + 68;
                s.arrow(arrow::draw(highs[i]), x, y);
                s.marks(x, y, 10);
                s.text(x - 10, top + 30, names[i], half ? 0xc0c0c0 : 0);
            }
    }
    s.text(875, 8, "1x, each pixel 8 wide");
    s.arrow(arrow::draw(19), 905, 70, 8);
    s.marks(905, 70, 10);

    // the fast shake: five moments on the way up, five on the way down
    const Run r = run(shaken(600, .075, 16), 1000, 1);
    size_t first = 0, shrinking = 0;
    for (size_t i = 1; i < r.sizes.size(); i++) {
        if (!first && r.sizes[i].second > 1) first = i;
        if (first && !shrinking && r.sizes[i].second < r.sizes[i - 1].second) shrinking = i;
    }
    s.text(10, 450, "shaken: growing");
    s.text(560, 450, "stopped: shrinking");
    const size_t moments[] = { first - 1, first, first + 3, first + 9, first + 20, shrinking - 1, shrinking, shrinking + 1, shrinking + 3, shrinking + 9 };
    for (int i = 0; i < 10; i++) {
        const auto [t, size] = r.sizes[moments[i]];
        const int x = 20 + i * 110, y = 520;
        char words[32];
        std::snprintf(words, sizeof words, "%.2f s  %.1fx", t - r.sizes[first].first, size);
        s.text(x - 5, 475, words);
        if (size > 1) s.arrow(arrow::draw((float)std::lround(arrow::kNormal * size)), x, y);
        else
            for (int j = -8; j <= 8; j++) s.dot(x + j, y, 0), s.dot(x, y + j, 0);   // the owner's own pointer, a cross
        s.marks(x, y, 10);
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring path = std::wstring(exe, std::wcsrchr(exe, L'\\') + 1) + L"pointer.png";
    s.save(path);
    std::printf("sheet: %ls\n", path.c_str());
}

// ---------- on screen: only by hand ----------
constexpr COLORREF kBackdrop = RGB(0, 90, 200);
constexpr wchar_t kUp[] = L"Local\\CarmonaPointerTestUp";
RECT stageAt;

// Every process of this test puts its made-up pointer at the same place: the middle of the first screen.
void onStage() {
    const long x = GetSystemMetrics(SM_CXSCREEN) / 2 - 450, y = GetSystemMetrics(SM_CYSCREEN) / 2 - 250;
    stageAt = { x, y, x + 900, y + 500 };
    fromX = atX = x + 150;
    fromY = atY = y + 120;
}
void pumpFor(double howLong) {
    for (const double end = seconds() + howLong;; Sleep(1)) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        if (seconds() >= end) return;
    }
}
void say(HWND backdrop, const char* words) {
    const HDC dc = GetDC(backdrop);
    RECT line{ 0, 440, 900, 480 };
    const HBRUSH brush = CreateSolidBrush(kBackdrop);
    FillRect(dc, &line, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    TextOutA(dc, 20, 450, words, (int)std::strlen(words));
    ReleaseDC(backdrop, dc);
    std::printf("%s\n", words);
}
// Nothing but our own windows may sit above the backdrop.
bool onlyOurs(HWND backdrop) {
    for (HWND h = GetWindow(backdrop, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV)) {
        DWORD process = 0, cloaked = 0;
        GetWindowThreadProcessId(h, &process);
        if (process == GetCurrentProcessId() || !IsWindowVisible(h)) continue;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        RECT r, both;
        GetWindowRect(h, &r);
        if (cloaked || !IntersectRect(&both, &r, &stageAt)) continue;
        wchar_t name[80] = L"";
        GetClassNameW(h, name, 80);
        std::printf("another window (class %ls) is over the test area: stopped\n", name);
        return false;
    }
    return true;
}
// What the screen shows there, rows from the top. The real pointer is not part of it.
std::vector<uint32_t> grab(const RECT& area) {
    const int w = area.right - area.left, h = area.bottom - area.top;
    const HDC screen = GetDC(nullptr);
    Sheet into(w, h);
    BitBlt(into.dc, 0, 0, w, h, screen, area.left, area.top, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    ReleaseDC(nullptr, screen);
    return { into.px, into.px + w * h };
}
// What Windows itself says about the real pointer: 1 showing, 0 hidden.
int pointerFlags() {
    CURSORINFO c{ sizeof c };
    return GetCursorInfo(&c) ? (int)c.flags : -1;
}
bool arrowOnScreen() { return IsWindowVisible(pointerWindow()) != FALSE; }
void shakeOnScreen(Moving how) {
    moving = how;
    PostMessageW(pointerWindow(), WM_INPUT, 0, 0);
}

// Shaken until its arrow is up, then it says so and keeps at it: to be killed while the real pointer is hidden. Left
// alone it ends by itself, and puts the pointer back.
int helper() {
    BigPointer pointer;
    if (!soon([] { return pointerWindow() != nullptr; })) return 1;
    shakeOnScreen(Moving::Shaken);
    if (!soon([] { return arrowOnScreen(); }, 3)) return 1;
    const HANDLE up = OpenEventW(EVENT_MODIFY_STATE, FALSE, kUp);
    if (!up) return 1;
    SetEvent(up);
    Sleep(6000);
    return 0;
}

int screen() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PointerTestBackdrop";
    wc.hbrBackground = CreateSolidBrush(kBackdrop);
    RegisterClassW(&wc);
    const HWND front = GetForegroundWindow();
    const HWND backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"backdrop", WS_POPUP,
        stageAt.left, stageAt.top, stageAt.right - stageAt.left, stageAt.bottom - stageAt.top, nullptr, nullptr, wc.hInstance, nullptr);
    SetWindowPos(backdrop, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    timeBeginPeriod(1);
    pumpFor(.3);
    if (!onlyOurs(backdrop)) return 1;

    UINT dpi = 96, other = 96;
    GetDpiForMonitor(MonitorFromPoint({ atX, atY }, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpi, &other);
    const arrow::Picture largest = arrow::draw((float)std::lround(arrow::kNormal * dpi / 96 * Shake::kLargest));
    const float k = arrow::kNormal * dpi / 96 * Shake::kLargest / 100;

    {
        BigPointer pointer;
        if (!soon([] { return pointerWindow() != nullptr; })) return 1;
        const int before = pointerFlags();

        test = "grows, and the tip in each frame";
        say(backdrop, "A large arrow is shaken here. Your own pointer should be gone while it is large.");
        shakeOnScreen(Moving::Stepped);
        int frames = 0, right = 0, tallest = 0, during = -1;
        bool through = false;
        for (const double end = seconds() + 2.5; seconds() < end;) {
            const double step = std::floor(seconds() / kHold) + 1;
            pumpFor((step + .5) * kHold - seconds());   // the middle of the next hold: drawn and composed by then
            DwmFlush();
            const POINT p{ atX, atY };
            RECT window{};
            GetWindowRect(pointerWindow(), &window);
            if (!arrowOnScreen()) continue;
            const RECT area{ p.x - 40, p.y - 30, p.x + 150, p.y + 210 };
            const std::vector<uint32_t> px = grab(area);
            if (std::floor(seconds() / kHold) != step) continue;   // it has jumped on meanwhile
            int left = INT_MAX, top = INT_MAX;
            for (int y = 0; y < area.bottom - area.top; y++)
                for (int x = 0; x < area.right - area.left; x++) {
                    const int green = px[(size_t)y * (area.right - area.left) + x] >> 8 & 255;
                    if (green >= 90 + 165 / 4) top = std::min(top, y);
                    if (green >= 90 + 165 / 2) left = std::min(left, x);
                }
            ++frames;
            if (std::abs((int)area.left + left - (int)p.x) <= 1 && std::abs((int)area.top + top - (int)p.y) <= 1) ++right;
            else std::printf("tip seen at %ld, %ld, the pointer at %ld, %ld\n", area.left + left, area.top + top, p.x, p.y);
            tallest = std::max(tallest, (int)(window.bottom - window.top));
            during = pointerFlags();
            if (window.bottom - window.top == largest.height) {
                const POINT inside{ p.x + (long)(10 * k), p.y + (long)(40 * k) };
                through = PtInRect(&window, inside) && WindowFromPoint(inside) == backdrop;
            }
        }
        std::printf("%d of %d frames with the tip on the pointer; tallest %d px (%d wanted)\n", right, frames, tallest, largest.height);
        CHECK(frames >= 10 && right == frames);
        CHECK(tallest == largest.height);
        test = "a click goes through the arrow";
        CHECK(through);

        test = "shrinks";
        moving = Moving::Still;
        const double stopped = seconds();
        std::printf("heights after the last jump:");
        int last = 0;
        while (seconds() - stopped < 3 && arrowOnScreen()) {
            RECT window{};
            GetWindowRect(pointerWindow(), &window);
            if (window.bottom - window.top != last) std::printf(" %d (%.0f ms)", last = window.bottom - window.top, (seconds() - stopped) * 1000);
            pumpFor(.004);
        }
        std::printf("; gone after %.0f ms\n", (seconds() - stopped) * 1000);
        WITHIN(seconds() - stopped, 1.9, 2.5);
        pumpFor(.3);
        const int after = pointerFlags();
        std::printf("what Windows says about your pointer: %d before, %d while large, %d after (1 showing, 0 hidden)\n", before, during, after);
        CHECK(after == before);
        if (during == before) std::printf("NOTE: Windows does not report this hiding: only your eyes can tell\n");

        test = "not allowed, at once";
        shakeOnScreen(Moving::Shaken);
        CHECK(soon([] { return arrowOnScreen(); }, 2));
        pumpFor(.5);
        pointer.allow(false);
        CHECK(soon([] { return !arrowOnScreen(); }, .05));
        CHECK(pointerFlags() == before);
        pointer.allow(true);
        moving = Moving::Still;
        pumpFor(.3);

        DWORD process = 0;
        const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetWindowThreadProcessId(pointerWindow(), &process));
        test = "processor time";
        say(backdrop, "Measuring: the pointer moves, then is shaken. 8 s.");
        shakeOnScreen(Moving::Drifting);
        pumpFor(.2);
        const double listening = cost(thread, 3.5);
        CHECK(!arrowOnScreen());
        shakeOnScreen(Moving::Shaken);
        pumpFor(.8);
        const double drawing = cost(thread, 3.5);
        std::printf("this part's thread: listening %.3f %%, drawing %.2f %% of one core\n", listening, drawing);
        WITHIN(listening, 0, 1);
        CloseHandle(thread);
        test = "destroyed while large";
    }
    CHECK(!pointerWindow() && pointerFlags() == 1);
    moving = Moving::Still;

    test = "the pointer back after a kill";
    say(backdrop, "A helper hides your pointer and is then killed. Watch your own pointer.");
    const HANDLE up = CreateEventW(nullptr, TRUE, FALSE, kUp);
    wchar_t command[MAX_PATH + 32] = L"\"";
    GetModuleFileNameW(nullptr, command + 1, MAX_PATH);
    wcscat_s(command, L"\" --screen-helper");
    STARTUPINFOW start{ sizeof start };
    PROCESS_INFORMATION child{};
    const bool made = CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &child) != FALSE;
    CHECK(made);
    if (made) {
        const bool wasUp = soon([&] { pumpFor(0); return WaitForSingleObject(up, 0) == WAIT_OBJECT_0; }, 5);
        CHECK(wasUp);
        pumpFor(1);
        const int during = pointerFlags();
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, 2000);
        pumpFor(.5);
        const int after = pointerFlags();
        std::printf("what Windows says about your pointer: %d while the helper hid it, %d after it was killed\n", during, after);
        CHECK(after == 1);
        say(backdrop, "The helper is killed. Is your own pointer there NOW? (4 s, before anything else puts it back)");
        pumpFor(4);
        CloseHandle(child.hProcess);
        CloseHandle(child.hThread);
    }
    // whatever Windows did: leave the owner with a pointer
    if (const HMODULE library = LoadLibraryW(L"Magnification.dll")) {
        const auto init = (BOOL(WINAPI*)())GetProcAddress(library, "MagInitialize");
        const auto show = (BOOL(WINAPI*)(BOOL))GetProcAddress(library, "MagShowSystemCursor");
        const auto end = (BOOL(WINAPI*)())GetProcAddress(library, "MagUninitialize");
        if (init && show && end && init()) show(TRUE), end();
    }
    say(backdrop, "Done.");

    test = "the foreground window";
    CHECK(GetForegroundWindow() == front);
    timeEndPeriod(1);
    DestroyWindow(backdrop);
    return failures != 0;
}

}

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--screen" || mode == "--screen-helper") {
        redirect("GetCursorPos", (void*)madePointer);
        redirect("GetAsyncKeyState", (void*)madeKey);
        onStage();
        const int code = mode == "--screen" ? screen() : helper();
        if (mode == "--screen") std::printf("%s: %d failure(s)\n", code ? "FAILED" : "passed", failures);
        return code;
    }
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    shakesGrowIt();
    ordinaryUseDoesNot();
    sizeOverTime();
    staysAfterwards();
    theArrow();
    sheet();
    theWindowsPart();
    std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "passed", failures);
    return failures != 0;
}
