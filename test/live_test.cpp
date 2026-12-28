// The real program without main.cpp, driven through its own windows. Only one island can be on the screen, so the parts run
// one after another. The seconds are what each takes by its own waits.
//   live_test                        the checks, but for WhatsApp's: 110 s; build\island.exe must be there
//   live_test --chat                 WhatsApp in the circle and in its own pill, with made-up messages: 13 s
//   live_test --real                 the real sources, against a made-up player, session files and a lyrics service of our own;
//                                    build\real.png: 37 s
//   live_test --menu <folder>        only the right-click menu and what is remembered, and menu.png into the folder: 62 s
//   live_test --pictures <folder>    every look of the running program, and the opening and the split as contact sheets: 47 s
//   live_test --smooth               frame intervals while the island moves, against a bare window that moves a rectangle: 27 s
//   live_test --aside <png>          only the checks of Ctrl and the wheel, and their picture over a made-up browser: 18 s
//   live_test --bar <png>            the time bar of the large player in five cases, then Claude's pill and card in three,
//                                    one below the other: 10 s
//   live_test --signs                only shuffle, loop and the "+": 4 s
// The real mouse is never moved and no key is sent: GetCursorPos is answered from here, and messages go to our own
// windows. Our own white sheet is under the island, so no picture ever holds the owner's screen.
#include <winsock2.h>
#include "../src/app.h"
#include "player.h"
#include <dwmapi.h>
#include <fstream>
#include <psapi.h>
#include <shellapi.h>
#include <wincodec.h>
#include <winhttp.h>
#include <DispatcherQueue.h>
#include <windows.ui.composition.interop.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    failures += !ok;
}
std::string num(double v, int places = 1) {
    char text[32];
    snprintf(text, sizeof text, "%.*f", places, v);
    return text;
}

// ---------- the pointer and the keyboard, answered from here ----------
POINT cursorAt{ 0, 600 };
unsigned reads = 0;                 // times the program asked where the pointer is
BOOL WINAPI cursorStub(LPPOINT p) { *p = cursorAt; ++reads; return TRUE; }
bool ctrlDown = false;              // the only key there is, as far as the program can tell
SHORT WINAPI keyStub(int key) { return key == VK_CONTROL && ctrlDown ? static_cast<SHORT>(0x8000) : 0; }
BOOL WINAPI trackStub(LPTRACKMOUSEEVENT) { return TRUE; }   // never "left": the mouse lies on the window, as the owner's would
HWND inFront;                       // --real: the window "in front", as the program is told
HWND WINAPI frontStub() { return inFront; }
BOOL WINAPI setFrontStub(HWND h) { inFront = h; return TRUE; }

// Points this program's import of a function somewhere else and returns where it pointed before.
void* redirect(const char* function, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    void* first = nullptr;   // all of them: the umbrella library brings some functions in a second time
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
    if (!first) abort();
    return first;
}

bool tookFocus = false;
std::vector<DWORD> children;
void CALLBACK onForeground(HWINEVENTHOOK, DWORD, HWND h, LONG, LONG, DWORD, DWORD) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() || std::count(children.begin(), children.end(), pid)) tookFocus = true;
}

// ---------- the screen ----------
RECT area;                          // what the pictures show
HWND backdrop;
HWND backdropWindow(const RECT& r) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"IslandBackdrop";
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    RegisterClassW(&wc);
    const HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"backdrop", WS_POPUP,
        r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UpdateWindow(h);
    return h;
}
// Nothing but our own windows may sit above the backdrop where we look.
bool onlyOurs() {
    for (HWND h = GetWindow(backdrop, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV)) {
        DWORD pid = 0, cloaked = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() || !IsWindowVisible(h)) continue;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        RECT r, both;
        GetWindowRect(h, &r);
        if (cloaked || !IntersectRect(&both, &r, &area)) continue;
        wchar_t cls[80] = L"";
        GetClassNameW(h, cls, 80);
        printf("another window (class %ls) is over the test area: nothing saved\n", cls);
        return false;
    }
    return true;
}
bool isAbove(HWND a, HWND b) {   // in the z-order
    for (HWND h = GetWindow(b, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV))
        if (h == a) return true;
    return false;
}
// What the screen shows there, rows from the top, 0xffRRGGBB.
std::vector<uint32_t> grab(const RECT& r) {
    const int w = r.right - r.left, h = r.bottom - r.top;
    const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    uint32_t* px = nullptr;
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&px), nullptr, 0);
    const HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, w, h, screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    for (int i = 0; i < w * h; i++) px[i] |= 0xff000000;
    std::vector<uint32_t> out(px, px + w * h);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return out;
}
void save(const std::wstring& path, std::vector<uint32_t> px, int w, int h) {
    using winrt::check_hresult;
    winrt::com_ptr<IWICImagingFactory> wic;
    winrt::com_ptr<IWICStream> stream;
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    check_hresult(wic->CreateStream(stream.put()));
    check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    check_hresult(frame->Initialize(nullptr));
    check_hresult(frame->SetSize(w, h));
    check_hresult(frame->SetPixelFormat(&format));
    check_hresult(frame->WritePixels(h, w * 4, w * h * 4, reinterpret_cast<BYTE*>(px.data())));
    check_hresult(frame->Commit());
    check_hresult(encoder->Commit());
}

// ---------- driving the program ----------
App* app;
Frame last;                         // the frame drawn last
unsigned frames = 0, wrong = 0;     // frames drawn, and those whose text and sizes did not belong together
std::string firstWrong;
unsigned lines = 0, flashes = 0;    // new lyric lines drawn, and those whose first frame was at full brightness
std::wstring titleDrawn, lineDrawn;

bool turnFor(double length) {
    const double until = seconds() + length;
    while (seconds() < until)
        if (!app->turn(until)) return false;
    return true;
}
// Runs until ok(), for that long at most. The seconds it took, or -1.
template <class F> double turnUntil(double most, F ok) {
    const double start = seconds(), until = start + most;
    while (!ok())
        if (seconds() >= until || !app->turn(until)) return -1;
    return seconds() - start;
}

POINT screenAt(float x, float y) {
    const float s = app->window.pxPerDip();
    return { GetSystemMetrics(SM_CXSCREEN) / 2 + std::lround(x * s), std::lround(y * s) };
}
void send(UINT message) {   // to our own window, at the pointer
    RECT r;
    GetWindowRect(app->window.input(), &r);
    SendMessageW(app->window.input(), message, 0, MAKELPARAM(cursorAt.x - r.left, cursorAt.y - r.top));
}
void point(float x, float y) { cursorAt = screenAt(x, y); send(WM_MOUSEMOVE); }   // moves over the island
void away() { cursorAt = screenAt(0, 380); }   // off the island, and clear of where its tallest menu was: no window hears of it, the program reads it
void click(float x, float y) {
    point(x, y);
    turnFor(.05);
    send(WM_LBUTTONDOWN);
    turnFor(.05);
    send(WM_LBUTTONUP);
    turnFor(.05);
}
void choose(Command command) {   // as the menu does
    PostMessageW(app->window.input(), kChosen, static_cast<WPARAM>(command), 0);
    turnFor(.05);
}
// The pointer gets somewhere while nothing reads it: no window and not the program hears of it.
void park(float x, float y) {
    turnUntil(2, [] { return !app->pointing; });
    cursorAt = screenAt(x, y);
}
// Windows reports a still pointer again when a window appears or changes under it: that, for that long.
void stillFor(double length) {
    const double until = seconds() + length;
    while (seconds() < until) {
        turnFor(.05);
        send(WM_MOUSEMOVE);
    }
}
// what the menu's Claude entries ask for, without their 3 s of grace
void claudeNow(Claude which) { app->demo.claude(which, seconds() - 3); }
// True: within a second the loop said that the program is over.
bool ends() {
    const double until = seconds() + 1;
    while (seconds() < until)
        if (!app->turn(until)) return true;
    return false;
}
float circleX() { return last.left + last.w - 18.35f + 44.2f * last.split; }
float lyricPill() {
    float widest = 0;
    for (const wchar_t* words : kWords) widest = std::max(widest, app->renderer.lineWidth(words));
    return std::clamp(std::ceil(widest) + 42.8f + 8 + 122, 193.f, 420.f);
}

// Every frame: the text on it is what the logic shows, of the song that plays, and the sizes the logic was given are the
// sizes of that text.
void everyFrame(const Frame& f) {
    last = f;
    ++frames;
    const Content& c = app->content;
    const Song& song = kSongs[app->demo.song];
    if (c.title == titleDrawn && c.line != lineDrawn && !app->reducedMotion) {   // without animations nothing fades in
        ++lines;
        flashes += f.lineAge > .05f;
    }
    titleDrawn = c.title, lineDrawn = c.line;
    const std::vector<Session> shown = app->logic.shown();
    bool sessions = shown.empty() || shown.size() == c.sessions.size();
    for (size_t i = 0; sessions && i < shown.size(); ++i) sessions = shown[i].id == c.sessions[i].id && shown[i].state == c.sessions[i].state;
    float widest = 0;
    if (song.lyrics)
        for (const wchar_t* words : kWords) widest = std::max(widest, app->renderer.lineWidth(words));
    const Metrics m = app->renderer.measure(c);
    const Metrics& told = app->metrics;
    const bool sizes = told.claudeSlim == m.claudeSlim && told.claudeLarge == m.claudeLarge && told.title == m.title && told.widestLine == widest;
    if (c.title == song.title && sessions && sizes) return;
    ++wrong;
    if (firstWrong.empty())
        firstWrong = c.title != song.title ? "the title of another song" : !sessions ? "sessions the logic does not show" : "sizes of another text";
}

// ---------- the checks ----------
void hover() {
    park(-70, 29);   // the program starts under a resting pointer, on what will be the cover
    stillFor(1.2);
    check(last.look == Look::Slim && last.front == Front::Music && std::fabs(last.w - 193) < .1f,
          "playing: the slim pill, " + num(last.w) + " wide, not opened by the pointer that was there at the start");
    point(-68, 29);   // it moves
    double took = turnUntil(1, [] { return last.look == Look::Large; });
    check(took > .23 && took < .34, "rest on the pill: open after " + num(took * 1000, 0) + " ms");
    turnFor(.8);
    away();
    took = turnUntil(1, [] { return last.look != Look::Large; });
    check(took > .29 && took < .42, "leave: closed after " + num(took * 1000, 0) + " ms (the pointer is read every 50)");
    turnFor(.9);
    point(0, 29);   // on the pause button
    turnFor(.6);
    check(last.look == Look::Slim, "rest on a button: stays slim");
    click(0, 29);
    turnFor(.4);
    check(app->demo.music == Music::Paused && last.look == Look::Slim, "one click is one action: paused");
    click(0, 29);
    check(app->demo.music == Music::Playing, "and the next one plays again");
    away();
    turnFor(.5);
}

// On pause, over to next, away: what the screen shows of the two, against itself with no mouse.
void buttonUnderThePointer() {
    const auto light = [](float x) {   // of a 30 DIP square at the buttons' height, black but for the icon
        const POINT a = screenAt(x - 15, 14.65f), b = screenAt(x + 15, 44.65f);
        double sum = 0;
        for (const uint32_t p : grab({ a.x, a.y, b.x, b.y })) sum += std::max({ p & 255, p >> 8 & 255, p >> 16 & 255 });
        return sum;
    };
    const double pause = light(0), next = light(40);
    const auto shows = [&](Control lit, double onPause, double onNext, const char* what) {
        turnFor(.3);
        const double a = light(0) / pause, b = light(40) / next;
        check(onlyOurs() && last.lit == lit && last.look == Look::Slim && std::fabs(a - onPause) < .06 && std::fabs(b - onNext) < .06,
              std::string(what) + ": pause at " + num(a, 2) + " of its light, next at " + num(b, 2));
    };
    point(0, 29);
    shows(Control::Toggle, 1.21, .5, "the mouse on pause: it grows, next steps back");
    point(40, 29);
    shows(Control::Next, .5, 1.21, "over to next: the other way round");
    away();
    shows(Control::None, 1, 1, "away: both as they were");
}

// The pointer gets under a window over the island, unread. Ten seconds later the island is back over it, and Windows
// reports the pointer to it.
void backOnTop() {
    const HWND cover = backdropWindow(area);   // a second white sheet, this one over the island
    park(-70, 29);
    for (int look = 0; look < 11; ++look) SendMessageW(app->window.input(), WM_TIMER, 1, 0);   // window.cpp's look, all at once
    check(isAbove(app->window.input(), cover), "covered for ten looks: the island is back on top");
    stillFor(.7);
    check(last.look == Look::Slim, "and the pointer that got there while it was covered did not open it");
    DestroyWindow(cover);
    away();
    turnFor(.5);
}

// two clicks by a pointer that was there before the circle came up under it
void circleUnderAStillPointer() {
    park(100, 29);   // beside the music pill
    claudeNow(Claude::Working);
    turnUntil(2, [] { return last.split > .99f && last.stretch == 1; });   // at rest: it swings out past its place
    stillFor(.3);
    const float x = circleX();
    const auto pressAndRelease = [] {   // and no move
        send(WM_LBUTTONDOWN);
        turnFor(.05);
        send(WM_LBUTTONUP);
        turnFor(.9);
    };
    pressAndRelease();
    check(last.front == Front::Claude && std::fabs(circleX() - x) < 1,
          "a click by a pointer that has not moved swaps, and the circle stays: " + num(x) + " to " + num(circleX()));
    pressAndRelease();
    check(last.front == Front::Music, "and a second one swaps back");
    away();
    claudeNow(Claude::None);
    turnFor(1);
}

void lyricsToWave() {
    point(-70, 29);
    turnFor(.9);
    click(163.4f, 91.3f);
    turnFor(.9);
    check(app->lyrics && last.look == Look::Large && std::fabs(last.h - 250.5f) < 1, "the mode button: lyrics, " + num(last.h) + " high");
    click(163.4f, 91.3f);
    turnFor(1.1);   // the pointer lies still on the microphone, which has not moved
    check(!app->lyrics && last.look == Look::Large && std::fabs(last.h - 200.5f) < 1, "back to wave under a still pointer: stays open");
    point(160.8f, 240);
    const double took = turnUntil(1, [] { return last.look != Look::Large; });
    check(took > .25, "and closes after the pointer moves away, " + num(took * 1000, 0) + " ms later");
    away();
    turnFor(.6);
}

void needsYou() {
    park(-112, 29);   // beside the music pill, where Claude's wider one will be
    choose(Command::Needs);
    double took = turnUntil(4, [] { return last.spark < .9f; });
    check(took > 2.8 && last.front == Front::Music, "needs you, 3 s after the choice: the spark, the player still in front");
    took = turnUntil(2, [] { return last.front == Front::Claude; });
    check(took > .7 && took < 1.1, "takeover after " + num(took, 2) + " s of spark");
    stillFor(1);
    check(std::fabs(last.w - app->metrics.claudeSlim) < .5f, "Claude's pill is as wide as its text: " + num(last.w));
    check(last.look == Look::Slim, "and widening under a resting pointer did not open it");
    away();
    took = turnUntil(9, [] { return last.front == Front::Music; });
    check(took > 6 && took < 7.5, "music returns 8 s after the takeover began");
    turnFor(1.2);
    check(last.split > .99f && app->content.sessions.size() == 1 && app->content.sessions[0].state == ClaudeState::Needs, "with the circle beside it");
    const float x = circleX(), y = last.top + 18.35f;
    const POINT ring = screenAt(x - 11.6f, y);   // the circle's ring, left of the burst
    const uint32_t colour = grab({ ring.x, ring.y, ring.x + 1, ring.y + 1 })[0];
    const int r = colour >> 16 & 255, g = colour >> 8 & 255, b = colour & 255;
    check(r > 200 && g > 110 && g < 200 && b < 90, "and it is orange: " + std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b));
    click(x, y);
    turnFor(.9);
    check(last.front == Front::Claude && std::fabs(circleX() - x) < 1, "a click on the circle swaps them, and the circle stays");
    click(x, y);
    turnFor(.9);
    check(last.front == Front::Music, "a second click at the same spot swaps back");
}

void sessionChange() {
    const float x = circleX(), y = last.top + 18.35f;
    click(x, y);   // Claude in front
    turnFor(.6);   // its pill is wider than the player's: the logo comes to rest further left
    point(last.left + 20, 29);
    turnFor(1.2);
    const float one = last.h;
    check(last.look == Look::Large && last.front == Front::Claude && std::fabs(one - app->metrics.claudeLarge) < .5f,
          "the open card is as high as its text: " + num(one));
    claudeNow(Claude::Two);
    turnFor(.8);
    check(app->content.sessions.size() == 2 && std::fabs(last.h - app->metrics.claudeLarge) < .5f && last.h > one + 20,
          "a second session: the card grows with it, " + num(last.h));
    away();
    turnFor(1);
}

void songAndModeChange() {
    turnUntil(2, [] { return last.split > .99f; });
    if (last.front == Front::Claude) click(circleX(), 29);   // the new question holds the pill: the circle ends that
    turnFor(.6);
    check(last.front == Front::Music, "the circle brings the player back during a takeover");
    click(last.left + last.w / 2 - 40, 29);   // wave to lyrics on the slim pill
    away();
    turnFor(1.1);
    check(app->lyrics && std::fabs(last.w - lyricPill()) < .5f, "the lyric pill is as wide as the song's longest line: " + num(last.w));
    choose(Command::SongPlain);
    turnFor(1.1);
    check(std::fabs(last.w - 193) < .5f, "a song without lyrics: " + num(last.w) + " wide");
    park(-150, 29);   // beside the narrow pill, where the lyric pill will be
    choose(Command::SongLong);
    stillFor(1.1);
    check(std::fabs(last.w - lyricPill()) < .5f, "a long title with lyrics: " + num(last.w) + " wide");
    check(last.look == Look::Slim, "and widening under a resting pointer did not open it");
    click(last.left + last.w - 104, 29);   // and back to the wave
    away();
    turnFor(1);
    check(!app->lyrics && std::fabs(last.w - 193) < .5f, "the wave again: " + num(last.w) + " wide");
}

// ---------- the right-click menu: the island itself ----------
bool starts = false;                // "Start with Windows", answered from here: the registry is never read or written
std::vector<bool> written;          // every time the program asked to change it

void rightButton() { send(WM_RBUTTONDOWN); send(WM_RBUTTONUP); }
void rightClickAt(float x, float y) {
    point(x, y);
    rightButton();
    turnFor(.05);
}
// a spot on the open menu's card, and the middle of a choice
float cardX(float x) { return x - kMenuWidth / 2; }
float cardY(float y) { return last.top + y; }
void onto(Control c) {
    const MenuBox b = menuBox(c);
    point(cardX(b.x + b.w / 2), cardY(b.y + b.h / 2));
}
void clickOn(Control c) {
    const MenuBox b = menuBox(c);
    click(cardX(b.x + b.w / 2), cardY(b.y + b.h / 2));
    turnFor(.9);
}
uint32_t pixelAt(float x, float y) {
    const POINT p = screenAt(cardX(x), cardY(y));
    return grab({ p.x, p.y, p.x + 1, p.y + 1 })[0];
}
bool isWhite(uint32_t p) { return (p & 0xff) > 230 && (p >> 8 & 0xff) > 230; }
// the light of a row's text: its box without the ends, where the card's corners would show what lies behind
double lightOf(Control c) {
    const MenuBox b = menuBox(c);
    const POINT a = screenAt(cardX(20), cardY(b.y)), z = screenAt(cardX(280), cardY(b.y + b.h));
    double sum = 0;
    for (const uint32_t p : grab({ a.x, a.y, z.x, z.y })) sum += std::max({ p & 255, p >> 8 & 255, p >> 16 & 255 });
    return sum;
}

// Where the owner clicks: a real right click there lands on the island's input window, and opens the menu.
void rightClickFinds(float x, float y, const std::string& where) {
    point(x, y);
    check(WindowFromPoint(cursorAt) == app->window.input(), where + ": a real click there is the island's");
    rightButton();
    turnFor(.9);
    check(last.look == Look::Large && last.front == Front::Menu, where + ": and the right button opens the menu");
    rightClickAt(cardX(30), cardY(36));
    away();
    turnFor(1.2);
}
void rightClickAnywhere() {   // with the pointer away and the island at rest
    rightClickFinds(last.left + 20, 29, "the pill");
    point(-70, 29);
    turnUntil(1, [] { return last.look == Look::Large; });
    turnFor(.9);
    rightClickFinds(0, 100, "the open island");
    claudeNow(Claude::Working);
    turnUntil(2, [] { return last.split > .99f; });
    turnFor(.6);
    rightClickFinds(circleX(), 29, "the circle");
    claudeNow(Claude::None);
    choose(Command::NoMusic);
    turnUntil(3, [] { return last.look == Look::Strip && std::fabs(last.h - 4) < .1f && !app->pointing; });
    turnFor(.5);
    rightClickFinds(0, 2, "the 4 px line");
    choose(Command::Playing);
    turnFor(1.2);
}

void theMenu() {
    claudeNow(Claude::None);
    away();
    turnFor(1.2);
    const float whole = app->window.pxPerDip();
    written.clear();
    starts = true;   // as if it had been switched on before
    rightClickAt(last.left + 20, 29);
    turnFor(.9);
    check(last.look == Look::Large && last.front == Front::Menu && std::fabs(last.w - 300) < .5f && std::fabs(last.h - 504) < .5f && onlyOurs(),
          "a right click: the island opens into its menu, " + num(last.w) + " x " + num(last.h) + " with the demo choices");
    check((pixelAt(248, 156) & 0x00ff00) > 0x00b000 && !isWhite(pixelAt(248, 156)), "the switch is green, as it was read when the menu opened");
    {   // the mouse is still where it clicked, on no choice: the word at the left of the sizes is there
        const POINT a = screenAt(cardX(16), cardY(16)), z = screenAt(cardX(100), cardY(56));
        const std::vector<uint32_t> word = grab({ a.x, a.y, z.x, z.y });
        const auto lit = std::count_if(word.begin(), word.end(), isWhite);
        check(app->logic.step(seconds()).lit == Control::None && lit > 30, "\"Size\" is there with the mouse on nothing: " + std::to_string(lit) + " white pixels");
    }

    const double pause = lightOf(Control::Pause), quit = lightOf(Control::Quit);
    onto(Control::Pause);
    turnFor(.3);
    double a = lightOf(Control::Pause) / pause, b = lightOf(Control::Quit) / quit;
    check(std::fabs(a - 1) < .03 && std::fabs(b - .5) < .04, "the mouse on a row: it stays (" + num(a, 2) + "), the others step back (" + num(b, 2) + ")");
    send(WM_LBUTTONDOWN);
    turnFor(.3);
    a = lightOf(Control::Pause) / pause;
    check(std::fabs(a - .6) < .04, "held down: " + num(a, 2));
    point(cardX(30), cardY(36));   // let go beside every choice
    send(WM_LBUTTONUP);
    turnFor(.3);

    clickOn(Control::Startup);
    check(written == std::vector<bool>{ false } && last.front == Front::Menu && !isWhite(pixelAt(272, 156)) && (pixelAt(272, 156) & 0xff) < 90,
          "Start with Windows: a click switches it off, grey, and the menu stays");
    clickOn(Control::Startup);
    check(written == std::vector<bool>{ false, true } && (pixelAt(248, 156) & 0x00ff00) > 0x00b000, "and the next one on again");

    clickOn(Control::Size80);
    const float small_ = app->window.pxPerDip();
    check(std::fabs(small_ / whole - .8f) < .001f && last.look == Look::Large && last.front == Front::Menu,
          "80 %: every length " + num(small_ / whole, 2) + " times as large, and the menu is still there");
    check(isWhite(pixelAt(121, 25)) && !isWhite(pixelAt(213, 25)), "drawn anew in that size: 80 is the white one now, 100 no longer");
    check(readPrefs(app->folder).size == 80, "and written down: " + std::to_string(readPrefs(app->folder).size));

    rightClickAt(cardX(150), cardY(76));   // a second right click
    turnFor(.9);
    check(last.look == Look::Slim && last.front == Front::Music, "a second right click closes it, and the resting pointer opens nothing");
    turnFor(.5);
    for (const bool lyrics : { true, false }) {   // the microphone on the slim pill: to lyrics and back
        click(last.lyrics ? last.left + last.w - 104 : last.left + last.w / 2 - 40, 29);
        away();
        turnFor(1);
        check(app->lyrics == lyrics && readPrefs(app->folder).lyrics == lyrics && readPrefs(app->folder).size == 80,
              std::string("the wave/lyrics choice is written down too: ") + (lyrics ? "lyrics" : "wave"));
    }
    rightClickAt(last.left + 20, 29);
    turnFor(.9);
    clickOn(Control::Pause);
    check(last.look == Look::Strip && std::fabs(last.h * .8f - 4) < .1f, "Pause the island: only the line, still 4 px: " + num(last.h * .8f));
    rightClickAt(0, 2);
    turnFor(.9);
    check(last.front == Front::Menu && app->content.menu.paused, "a right click on the line: the menu, now with Resume");
    clickOn(Control::Pause);
    check(!app->islandPaused && last.look != Look::Large, "Resume the island");
    away();
    turnFor(1);
    rightClickAt(last.left + 20, 29);
    turnFor(.9);
    clickOn(Control::Size100);
    check(app->window.pxPerDip() == whole && readPrefs(app->folder).size == 100, "and 100 % again");
    away();
    turnFor(1.2);
    check(last.front != Front::Menu && last.look == Look::Slim, "the mouse away: it closes");
    rightClickAnywhere();
}

// missing or rubbish: 100 % and wave
void remembered(const std::filesystem::path& home) {
    const auto read = [&](const char* text) {
        const std::filesystem::path other = home / L"other";
        std::filesystem::create_directories(other);
        if (text) std::ofstream(other / L"settings.txt") << text;
        else std::filesystem::remove(other / L"settings.txt");
        const Prefs p = readPrefs(other);
        return std::to_string(p.size) + (p.lyrics ? " lyrics" : " wave");
    };
    check(read(nullptr) == "100 wave" && read("rubbish\n7\n") == "100 wave" && read("85\nLyrics\n") == "100 wave" && read("") == "100 wave",
          "no settings or rubbish: 100 % and wave");
    check(read("110\nwave\n") == "110 wave" && read("90\nlyrics\n") == "90 lyrics", "two plain lines are read back");
}

// build\menu.png: the open menu at 100 % with the mouse on "Pause the island" (as the owner will have it, and with the demo
// choices), and the pill at the four sizes, over a grey sheet of our own.
void menuPicture(const std::wstring& to) {
    const HBRUSH grey = CreateSolidBrush(RGB(0x5e, 0x60, 0x70));
    SetClassLongPtrW(backdrop, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(grey));
    InvalidateRect(backdrop, nullptr, TRUE);
    UpdateWindow(backdrop);
    const float s = app->window.pxPerDip();
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2, menuW = static_cast<int>(340 * s), menuH = static_cast<int>(450 * s),
              pillW = static_cast<int>(240 * s), pillH = static_cast<int>(60 * s), gap = 12, w = 2 * menuW + pillW + 2 * gap;
    std::vector<uint32_t> all(static_cast<size_t>(w) * menuH, 0xffffffff);
    bool clear = true;
    const auto take = [&](int width, int height, int x, int y) {
        clear = clear && onlyOurs();
        if (!clear) return;
        const std::vector<uint32_t> px = grab({ middle - width / 2, 0, middle - width / 2 + width, height });
        for (int row = 0; row < height; ++row) std::copy_n(&px[static_cast<size_t>(row) * width], width, &all[static_cast<size_t>(y + row) * w + x]);
    };
    const int sizes[] = { 80, 90, 100, 110 };
    for (int i = 0; i < 4; ++i) {
        away();
        turnFor(1);
        rightClickAt(last.left + 20, 29);
        turnFor(.9);
        clickOn(static_cast<Control>(static_cast<int>(Control::Size80) + i));
        rightClickAt(cardX(30), cardY(36));
        away();
        turnFor(1.2);
        check(last.look == Look::Slim && std::fabs(app->window.pxPerDip() / s - sizes[i] / 100.f) < .001f, "the pill at " + std::to_string(sizes[i]) + " %");
        take(pillW, pillH, 2 * (menuW + gap), i * (pillH + gap));
    }
    rightClickAt(last.left + 20, 29);
    turnFor(.9);
    clickOn(Control::Size100);
    rightClickAt(cardX(30), cardY(36));
    for (int demo = 0; demo < 2; ++demo) {
        away();
        turnFor(1);
        app->content.menu.demo = demo == 1;
        rightClickAt(last.left + 20, 29);
        turnFor(.9);
        onto(Control::Pause);
        turnFor(.4);
        check(last.front == Front::Menu && std::fabs(last.h - (demo ? 504 : 392)) < .5f, "the menu " + std::string(demo ? "with" : "without") + " demo choices");
        take(menuW, menuH, demo * (menuW + gap), 0);
        rightClickAt(cardX(30), cardY(36));
    }
    if (clear) save(to + L"\\menu.png", all, w, menuH);
    else ++failures;
    away();
    turnFor(1);
    DeleteObject(grey);
}

// ---------- out of the way: Ctrl and the wheel ----------
// to our own window, at the pointer; a wheel message is in screen pixels. Above 0: up, as a page goes.
void wheel(int delta, UINT message = WM_MOUSEWHEEL) {
    SendMessageW(app->window.input(), message, MAKEWPARAM(0, static_cast<WORD>(delta)), MAKELPARAM(cursorAt.x, cursorAt.y));
}
int alphaOfTheIsland() {
    BYTE alpha = 0;
    DWORD flags = 0;
    GetLayeredWindowAttributes(app->window.picture(), nullptr, &alpha, &flags);
    return alpha;
}
int greenAt(POINT p) { return grab({ p.x, p.y, p.x + 1, p.y + 1 })[0] >> 8 & 255; }
// How high the pill's black is over the white sheet, in pixels, between its cover and its first button.
int heightOfThePill() {   // in one grab: the squish is over in less than half a second
    const POINT at = screenAt(last.left + 45, 60);
    const std::vector<uint32_t> column = grab({ at.x, 0, at.x + 1, at.y });
    return static_cast<int>(std::count_if(column.begin(), column.end(), [](uint32_t p) { return (p >> 8 & 255) < 128; }));
}
// Down on the pill: it stays, its picture is lower for a moment and then what it was to the pixel. Sideways: nothing.
void squish() {
    point(0, 29);   // on a button: resting there opens nothing
    turnFor(.6);
    const RECT pill{ screenAt(last.left - 8, 0).x, 0, screenAt(last.left + last.w - 40, 0).x, screenAt(0, 60).y };   // all but the wave
    const std::vector<uint32_t> asItWas = grab(pill);
    const int high = heightOfThePill();
    wheel(-WHEEL_DELTA);
    turnFor(.08);
    const int low = heightOfThePill();
    turnFor(.8);
    check(onlyOurs() && low < high - 3 * app->window.pxPerDip() && last.look == Look::Slim && last.squish == 0 && grab(pill) == asItWas,
          "a turn down on the pill: it stays, " + std::to_string(high) + " px high, " + std::to_string(low) + " for a moment, then to the pixel as before");
    wheel(-WHEEL_DELTA, WM_MOUSEHWHEEL);
    wheel(WHEEL_DELTA, WM_MOUSEHWHEEL);
    check(turnUntil(.3, [] { return last.squish != 0 || last.look != Look::Slim; }) < 0, "a sideways wheel does nothing");
}

void outOfTheWay() {   // with the pointer away and the island at rest
    const POINT black = screenAt(-60, 29), cover = screenAt(last.left + 21, 29);
    const int wasBlack = greenAt(black), wasCover = greenAt(cover);
    ctrlDown = true;
    point(-20, 29);
    turnFor(.3);
    check(WindowFromPoint(black) == backdrop && alphaOfTheIsland() == 51 && last.look == Look::Slim,
          "Ctrl with the pointer on the pill: alpha " + std::to_string(alphaOfTheIsland()) + " of 255, and a click there is the window's below");
    // over the white sheet one fade leaves 204 and a fifth of what was there; parts faded one by one would leave less
    check(onlyOurs() && std::abs(greenAt(black) - 204 - wasBlack / 5) <= 3 && std::abs(greenAt(cover) - 204 - wasCover / 5) <= 3,
          "one fade for the whole island: black " + std::to_string(wasBlack) + " to " + std::to_string(greenAt(black)) + ", the cover " +
              std::to_string(wasCover) + " to " + std::to_string(greenAt(cover)));
    ctrlDown = false;
    turnFor(.3);
    check(WindowFromPoint(black) == backdrop, "letting go of Ctrl does not end it");
    SendMessageW(app->window.input(), WM_DISPLAYCHANGE, 32, 0);   // everything is made again, as after a lost device
    choose(Command::Pause);
    turnFor(.9);
    check(WindowFromPoint(black) == backdrop && alphaOfTheIsland() == 51, "nor do a display change and a pause of the island");
    away();
    turnFor(.4);
    check(WindowFromPoint(screenAt(0, 2)) == app->window.input() && alphaOfTheIsland() == 255,
          "the pointer gone: solid, and clicks are the island's again");
    choose(Command::Pause);
    turnFor(1);
    point(0, 29);   // the pause button, and Ctrl so shortly before the click that no poll has seen it
    turnFor(.05);
    ctrlDown = true;
    send(WM_LBUTTONDOWN);
    send(WM_LBUTTONUP);
    turnFor(.3);
    check(app->demo.music == Music::Playing && alphaOfTheIsland() == 51, "a click with Ctrl just down does nothing but make it see-through");
    ctrlDown = false;
    away();
    turnFor(.6);

    point(20, 29);   // a right click with Ctrl just down
    turnFor(.05);
    ctrlDown = true;
    rightButton();
    turnFor(.3);
    check(last.front != Front::Menu && alphaOfTheIsland() == 51, "a right click with Ctrl just down opens no menu");
    ctrlDown = false;
    away();
    turnFor(.6);

    // the menu is one more large card: the wheel leaves it alone, Ctrl closes it, and none opens while see-through
    rightClickAt(20, 29);
    turnFor(.9);
    wheel(WHEEL_DELTA);
    turnFor(.5);
    check(last.front == Front::Menu, "with the menu open the wheel does nothing");
    ctrlDown = true;
    point(19, 29);
    turnFor(.9);
    check(last.look == Look::Slim && WindowFromPoint(black) == backdrop && alphaOfTheIsland() == 51,
          "Ctrl on the menu: see-through, and the menu closes");
    rightButton();
    turnFor(.9);
    check(last.look == Look::Slim && last.front == Front::Music, "see-through: a right click opens nothing");
    ctrlDown = false;
    away();
    turnFor(.4);
    check(WindowFromPoint(black) == app->window.input() && alphaOfTheIsland() == 255, "and solid again afterwards");

    squish();

    // Our real mouse is elsewhere, so Windows would say "left" at once, and no spot would ever be kept for it.
    void* const tracking = redirect("TrackMouseEvent", reinterpret_cast<void*>(trackStub));
    point(-20, 29);
    turnFor(.05);
    const float high = last.h;
    const double turned = seconds();
    wheel(WHEEL_DELTA);
    const double moved = turnUntil(1, [&] { return last.h < high - .1f; }) < 0 ? 9 : seconds() - turned;
    const double still = turnUntil(1, [] { return !app->logic.pointerMatters(); }) < 0 ? 9 : seconds() - turned;
    check(moved < .03 && still < .45,
          "the wheel: the first moved frame after " + num(moved * 1000, 0) + " ms, at rest after " + num(still * 1000, 0) + " ms");
    turnFor(.8);
    check(last.look == Look::Strip && std::fabs(last.h - 4) < .1f, "a turn up on the pill: only the line");
    check(WindowFromPoint(cursorAt) == backdrop, "and where the mouse still lies, a click is the window's below");
    redirect("TrackMouseEvent", tracking);
    send(WM_MOUSELEAVE);
    point(0, 5);
    turnFor(.1);
    check(last.look == Look::Slim, "the pointer on the line brings the pill out");
    wheel(-WHEEL_DELTA);
    turnFor(.05);
    away();
    turnFor(1);
    check(last.look == Look::Slim, "and a turn down there brings it back to stay");
}

void pauseTheIsland() {
    choose(Command::Pause);
    turnFor(.9);
    check(last.look == Look::Strip && std::fabs(last.h - 4) < .1f, "Pause the island: only the line");
    point(0, 5);
    turnFor(.7);
    check(last.look == Look::Strip, "hover does nothing");
    away();
    claudeNow(Claude::Needs);
    bool quiet = true;
    turnUntil(1.2, [&] { quiet = quiet && last.spark >= .9f && last.look == Look::Strip; return false; });
    check(quiet, "no alert and no spark");
    choose(Command::Pause);
    turnFor(1.2);
    check(last.look == Look::Slim && last.front == Front::Music && last.split > .99f &&
              app->content.sessions.size() == 1 && app->content.sessions[0].state == ClaudeState::Needs,
          "a second choice wakes it, showing what is going on now");
}

void secondStart() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring exe = path;
    exe.resize(exe.find_last_of(L'\\') + 1);
    exe += L"island.exe";
    STARTUPINFOW how{ sizeof how };
    how.dwFlags = STARTF_FORCEOFFFEEDBACK;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &process)) {
        check(false, "build\\island.exe could not be started (run build.cmd first)");
        return;
    }
    children.push_back(process.dwProcessId);
    DWORD code = 99;
    const bool ended = turnFor(.1) && WaitForSingleObject(process.hProcess, 5000) == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &code);
    if (!ended) TerminateProcess(process.hProcess, 1);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    check(ended && code == 0, "a second start ends at once, exit code " + std::to_string(code));
}

// WhatsApp, with messages of the test's own making: nothing is heard of the owner's, and nothing is opened.
void whatsApp() {
    int asked = 0;
    unsigned arrived = 0;
    app->openWhatsApp = [&] { ++asked; };
    const auto message = [&] {   // as App::tell() passes one on
        app->logic.chat(++arrived, true, seconds());
        app->dirty = true;
    };
    away();
    choose(Command::Playing);
    claudeNow(Claude::Working);
    turnFor(1.5);
    message();
    const double first = seconds();
    check(turnUntil(.5, [] { return last.spark < .9f; }) >= 0, "a WhatsApp message: the spark");
    turnFor(6.8);   // its own pill has come over the song and gone again
    const float x = circleX(), y = last.top + 18.35f;
    const POINT ring = screenAt(x - 11.6f, y);
    const uint32_t colour = grab({ ring.x, ring.y, ring.x + 1, ring.y + 1 })[0];
    const int r = colour >> 16 & 255, g = colour >> 8 & 255, b = colour & 255;
    check(last.front == Front::Music && last.split > .99f && last.circleSign > .99f, "beside the song the circle is WhatsApp's");
    check(g > 170 && r < 90 && b < 150, "and its ring is green: " + std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b));
    click(x, y);
    turnFor(.9);
    check(asked == 1 && app->demo.music == Music::Playing && last.front == Front::Music && last.split > .99f && last.circleSign == 0,
          "a click on it asks to open WhatsApp and nothing else: no swap, and the circle is Claude's again");

    away();
    claudeNow(Claude::None);
    choose(Command::NoMusic);
    turnUntil(3, [] { return last.look == Look::Strip && std::fabs(last.h - 4) < .1f && !app->pointing; });
    turnFor(first + 5.1 - seconds());   // no spark within 5 s of the last one
    message();
    check(turnUntil(.5, [] { return last.spark < .9f; }) >= 0 && last.look == Look::Strip, "nothing else on: the spark on the line");
    const double took = turnUntil(2, [] { return last.look == Look::Slim && last.front == Front::Chat; });
    check(took > .7 && took < 1.1, "then WhatsApp's own pill, after " + num(took, 2) + " s");
    const double came = seconds();
    turnFor(1);
    check(std::fabs(last.w - kChatPill) < .5f, "as wide as its words: " + num(last.w));
    turnUntil(6, [] { return last.look == Look::Strip; });
    const double stayed = seconds() - came;
    check(last.look == Look::Strip && std::fabs(stayed - 5) < .3, "and back into the line after " + num(stayed) + " s");
    app->openWhatsApp = nullptr;
}

// The word of a session at work in the pill is Claude Code's blue and pulsates, 1 to .72 and back every 2.8 s. On the 4 px
// line nothing blue is seen, and the program is not woken for it.
void workingPulses() {
    away();
    choose(Command::NoMusic);
    claudeNow(Claude::Working);
    turnFor(1.5);
    uint32_t full = 0, low = 0xffffffff;   // the word's brightest pixel, at its strongest and its weakest; blue is its low byte
    for (const double end = seconds() + 3; seconds() < end;) {
        turnFor(.05);
        const POINT a = screenAt(last.left + last.w - 74, last.top + 8), b = screenAt(last.left + last.w - 14, last.top + 29);
        uint32_t brightest = 0;
        for (const uint32_t p : grab({ a.x, a.y, b.x, b.y }))
            if ((p & 255) > (brightest & 255)) brightest = p;
        if ((brightest & 255) > (full & 255)) full = brightest;
        if ((brightest & 255) < (low & 255)) low = brightest;
    }
    const int r = full >> 16 & 255, g = full >> 8 & 255, b = full & 255;
    const double share = (low & 255) / std::max(1., static_cast<double>(b));
    check(onlyOurs() && last.look == Look::Slim && last.front == Front::Claude && b > 180 && r < 80 &&
              (app->reducedMotion ? share > .96 : share > .68 && share < .76),
          "\"Working\" is blue, " + std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b) + ", and goes down to " + num(share, 2) +
              " of it within 3 s");
    choose(Command::Pause);
    turnUntil(2, [] { return last.look == Look::Strip && std::fabs(last.h - 4) < .1f && !app->pointing; });
    turnFor(.5);
    const unsigned wakes = app->wakes, drawn = frames;
    turnFor(3);
    const double each = (app->wakes - wakes) / 3.0;
    check(last.look == Look::Strip && !app->logic.shown().empty() && each <= 1.6 && frames == drawn,
          "at work behind the 4 px line: " + num(each, 2) + " wakes a second, " + std::to_string(frames - drawn) + " frames");
    choose(Command::Pause);
}

// The notes, the timer and the dot, with news of the test's own making: nothing of the owner's is heard of or opened,
// and no sound is made.
void notes() {
    int rang = 0, opened = 0, dragged = 0;
    std::string joined;
    app->ring = [&] { ++rang; };
    app->openShot = [&] { ++opened; };
    app->dragShot = [&] { ++dragged; };
    app->openMeeting = [&](const std::string& id) { joined = id; };
    const auto told = [] { app->dirty = true; };   // as App::tell() ends
    const auto rest = [] { return turnUntil(9, [] { return last.look == Look::Strip && std::fabs(last.h - 4) < .1f && !app->pointing; }) >= 0; };
    const auto pill = [](NoteKind kind, float wide) {
        return last.look == Look::Slim && last.front == Front::Note && last.note == kind && std::fabs(last.w - wide) < .5f;
    };
    away();
    choose(Command::NoMusic);
    claudeNow(Claude::None);
    rest();

    app->content.power = { 82, true, false };
    app->logic.notice(NoteKind::Power, 4, seconds()), told();
    turnFor(1);
    check(pill(NoteKind::Power, 125), "charging: the pill, " + num(last.w) + " wide");
    check(rest(), "and back into the line");

    app->content.device = L"Made-up headphones", app->content.devicePercent = 70;
    app->logic.notice(NoteKind::Headphones, 5, seconds()), told();
    turnFor(1);
    check(pill(NoteKind::Headphones, 193), "headphones: their pill");
    click(0, 29);
    away();
    check(rest(), "a click sends it away");

    app->content.shot = app->renderer.shot(std::vector<uint32_t>(64 * 64, 0xff3366cc).data(), 64);
    app->logic.shot(1, true, seconds()), told();
    turnFor(1);
    check(pill(NoteKind::Shot, 193), "a screenshot: its pill");
    point(-60, 29);
    turnFor(.05);
    send(WM_LBUTTONDOWN);
    point(-60, 90);
    turnFor(.1);
    send(WM_LBUTTONUP);
    turnFor(.1);
    check(dragged == 1 && opened == 0, "pressed and moved: dragged, not opened");
    click(0, 29);
    away();
    check(opened == 1 && rest(), "a click opens it, and it is gone");

    app->content.meeting = L"A made-up meeting", app->content.meetingTime = L"14:00 - 14:30";
    const double start = seconds() + 300;
    app->logic.meeting("made up", start, start + 1800, seconds()), told();
    turnFor(1.2);
    check(pill(NoteKind::Meeting, 193) && last.meetingIn == 5, "a meeting in 5 minutes: its pill");
    point(-60, 29);
    turnFor(1.2);
    check(last.look == Look::Large && last.front == Front::Note, "resting on it: its card");
    click(kNoteMain - 204, last.top + kNoteCard / 2);
    away();
    check(joined == "made up" && rest(), "its button asks for the meeting, and the note goes");

    rightClickAt(0, 2);
    turnFor(.9);
    clickOn(Control::Timer5);
    away();
    turnFor(1);
    check(pill(NoteKind::Timer, 193) && last.timerLeft > 290 && last.timerLeft <= 300, "Timer 5 in the menu: it runs in the pill");
    app->logic.timer(1, seconds()), told();
    turnFor(1.5);
    check(rang == 1 && last.timerEnded, "at its end the sound, once: " + std::to_string(rang));
    click(0, 29);
    away();
    check(rest(), "and a click sends it away");

    app->logic.device(true, false, seconds()), told();
    turnFor(.5);
    check(last.dot > .99f && !last.dotGreen && last.look == Look::Strip, "the microphone: an orange dot on the line");
    app->logic.device(false, false, seconds()), told();
    turnFor(.5);
    check(last.dot == 0, "and gone with it");
    app->ring = nullptr, app->openShot = nullptr, app->dragShot = nullptr, app->openMeeting = nullptr;
    choose(Command::Playing);
    turnFor(1);
}

// Claude's card with a made-up request. A click that a program sends, as this test's are, must answer nothing; the hand's
// is told to the logic as the window tells one that comes from the hardware.
void buttons() {
    std::vector<Asks::Request> waiting{ { 7, "made up", L"git push" } };
    std::vector<std::pair<unsigned, bool>> answers;
    app->requests = [&] { return waiting; };
    app->answer = [&](unsigned id, bool allow) { answers.emplace_back(id, allow), waiting.clear(); };
    away();
    choose(Command::NoMusic);
    claudeNow(Claude::None);
    app->changed = app->dirty = true;
    turnUntil(3, [] { return last.look == Look::Slim && last.front == Front::Claude; });
    turnFor(1);
    point(-20, 29);
    turnFor(1.2);
    const std::vector<Session>& shown = app->content.sessions;
    check(last.look == Look::Large && last.front == Front::Claude && shown.size() == 1 && shown[0].request == 7,
          "a request with no session file: Claude's card");
    const MenuBox allow = answerBox(Control::Allow, cardTop(shown[0], app->metrics.claudeLines));
    const float x = allow.x + allow.w / 2 - 204, y = last.top + allow.y + allow.h / 2;
    point(x, y);
    turnFor(.8);
    click(x, y);
    turnFor(.3);
    check(answers.empty(), "a click that a program sends answers nothing");
    app->logic.pointer(x + 1, y, seconds(), true);
    app->logic.press(x + 1, y, seconds(), true);
    turnFor(.1);
    app->logic.release(x + 1, y, seconds(), true);
    app->dirty = true;
    turnFor(.5);
    check(answers.size() == 1 && answers[0] == std::pair{ 7u, true }, "the hand's click on Allow answers it");
    app->requests = nullptr, app->answer = nullptr;
    away();
    choose(Command::Playing);
    turnFor(1);
}

void atRest() {
    choose(Command::NoMusic);
    claudeNow(Claude::None);
    turnUntil(2, [] { return last.look == Look::Strip && std::fabs(last.h - 4) < .1f && !app->pointing; });
    turnFor(.5);    // and once more reshapes its windows, 200 ms after the last frame
    check(last.look == Look::Strip, "nothing going on: the line");
    const unsigned wakes = app->wakes, drawn = frames, looked = reads;
    turnFor(3);
    const double each = (app->wakes - wakes) / 3.0;
    check(each <= 1.6 && frames == drawn && reads == looked,
          "at rest: " + num(each, 2) + " wakes a second (the one look, and our own end), " + std::to_string(frames - drawn) +
              " frames, the pointer read " + std::to_string(reads - looked) + " times");
    PROCESS_MEMORY_COUNTERS_EX2 memory{};
    memory.cb = sizeof memory;
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
    check(memory.PrivateWorkingSetSize < 25 * 1048576,
          "memory: private working set " + num(memory.PrivateWorkingSetSize / 1048576.) + " MB, private bytes " + num(memory.PrivateUsage / 1048576.) + " MB");

    park(-100, 30);  // below the line, which was visited and left before: here Claude's pill will come up
    claudeNow(Claude::Needs);
    turnUntil(2, [] { return last.front == Front::Claude; });
    stillFor(1);
    check(last.look == Look::Slim && last.front == Front::Claude, "needs you under a resting pointer: the pill, not the card");
    point(0, 30);    // its name
    const double took = turnUntil(1, [] { return last.look == Look::Large; });
    check(took > .23 && took < .34, "resting on the name opens it, after " + num(took * 1000, 0) + " ms");
    away();
}

// shuffle, loop and the "+" of the made-up player: each click arrives, and the card shows what it did (--signs: only this)
void signButtons() {
    point(-70, 29);
    turnFor(.3);
    point(-68, 29);   // it moves: a pointer that was there at the start opens nothing
    turnFor(.9);
    click(-160.8f, 168.7f);
    click(160.8f, 168.7f);
    click(122, 66.7f);
    turnFor(.6);
    check(last.look == Look::Large && last.extras.shuffle && last.extras.loop == Repeat::All && last.extras.saved == Saved::Yes,
          "shuffle, loop and the \"+\": on, all, saved");
    click(160.8f, 168.7f);
    turnFor(.3);
    check(last.extras.loop == Repeat::One, "loop again: one song");
    click(-160.8f, 168.7f);
    click(160.8f, 168.7f);
    click(122, 66.7f);
    turnFor(.6);
    check(!last.extras.shuffle && last.extras.loop == Repeat::Off && last.extras.saved == Saved::No, "and clicked on, all as before");
    away();
    turnFor(.6);
}

int checks(bool chat) {   // chat: WhatsApp's part alone (--chat)
    const double began = seconds();
    if (chat) whatsApp();
    else {
        hover();
        buttonUnderThePointer();
        backOnTop();
        lyricsToWave();
        signButtons();
        circleUnderAStillPointer();
        needsYou();
        sessionChange();
        songAndModeChange();
        theMenu();
        outOfTheWay();
        pauseTheIsland();
        secondStart();
        workingPulses();
        notes();
        buttons();
        atRest();
    }
    check(wrong == 0, "no frame with a size that does not fit its text: " + std::to_string(wrong) + " of " + std::to_string(frames) +
                          (firstWrong.empty() ? "" : " (" + firstWrong + ")"));
    if (!chat)
        check(app->reducedMotion || (lines > 0 && !flashes),
              "no new lyric line at full brightness in its first frame: " + std::to_string(flashes) + " of " + std::to_string(lines));
    PostMessageW(app->window.input(), kChosen, static_cast<WPARAM>(Command::Quit), 0);
    check(ends(), "Quit ends the program");
    // taskkill without /F, or anyone else, asks a window to close: that ends the program, and neither window goes alone
    for (const HWND h : { app->window.picture(), app->window.input() }) {
        const std::string which = h == app->window.picture() ? "picture" : "input";
        PostMessageW(h, WM_CLOSE, 0, 0);
        const bool ended = ends();
        check(ended && IsWindow(app->window.picture()) && IsWindow(app->window.input()),
              "a close request to the " + which + " window ends the program, both windows still in place");
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    check(!tookFocus && pid != GetCurrentProcessId(), "keyboard focus never came to this program or what it started");
    printf("%s: %d failure(s), %.0f s\n", failures ? "FAILED" : "OK", failures, seconds() - began);
    return failures ? 1 : 0;
}

// ---------- pictures of the running program ----------
std::wstring folder;
void picture(const wchar_t* name) {
    if (onlyOurs()) save(folder + L"\\" + name + L".png", grab(area), area.right - area.left, area.bottom - area.top);
    else ++failures;
}
// Ten shots about 45 ms apart, of that part of the area, in two columns.
void sheet(const wchar_t* name, const RECT& part) {
    const int w = part.right - part.left, h = part.bottom - part.top, gap = 4, columns = 2, rows = 5;
    std::vector<std::vector<uint32_t>> shots;
    for (int i = 0; i < 10; ++i) {
        turnFor(.045);
        shots.push_back(grab(part));
    }
    std::vector<uint32_t> all(static_cast<size_t>(columns * (w + gap)) * rows * (h + gap), 0xffff00ff);
    for (int i = 0; i < 10; ++i)   // read down the left column, then down the right one
        for (int y = 0; y < h; ++y)
            std::copy_n(&shots[i][static_cast<size_t>(y) * w], w,
                        &all[static_cast<size_t>((i % rows) * (h + gap) + y) * columns * (w + gap) + (i / rows) * (w + gap)]);
    if (onlyOurs()) save(folder + L"\\" + name + L".png", all, columns * (w + gap), rows * (h + gap));
    else ++failures;
}

int pictures() {
    CreateDirectoryW(folder.c_str(), nullptr);
    turnFor(1.2);
    picture(L"slim-wave");
    // the mouse on pause, over the grey of prototype/hover-variants.png, to hold the two side by side
    const auto sheetColour = [](HBRUSH brush) {
        SetClassLongPtrW(backdrop, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(brush));
        InvalidateRect(backdrop, nullptr, TRUE);
        UpdateWindow(backdrop);
    };
    const HBRUSH grey = CreateSolidBrush(RGB(0x5e, 0x60, 0x70)), white = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    sheetColour(grey);
    point(10, 38.65f);
    turnFor(.4);
    picture(L"hover-slim");
    sheetColour(white);
    point(-70, 29);
    turnUntil(1, [] { return last.look == Look::Large; });
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    const float s = app->window.pxPerDip();
    sheet(L"sheet-opening", { middle - static_cast<int>(230 * s), 0, middle + static_cast<int>(230 * s), static_cast<int>(240 * s) });
    turnFor(1);
    picture(L"large-wave");
    sheetColour(grey);
    point(15, 182.7f);
    turnFor(.4);
    picture(L"hover-large");
    sheetColour(white);
    DeleteObject(grey);
    click(163.4f, 91.3f);
    turnFor(1);
    picture(L"large-lyrics");
    away();
    turnFor(1);
    picture(L"slim-lyrics");
    choose(Command::SongLong);
    point(last.left + 20, 29);
    turnFor(1);
    picture(L"large-long-title");
    click(0, 219.7f);   // pause
    turnFor(1);
    picture(L"large-paused");
    click(163.4f, 91.3f);    // wave
    click(0, 169.7f);        // play
    choose(Command::SongPlain);
    turnFor(1);
    picture(L"large-no-lyrics");
    away();
    turnFor(1);
    picture(L"slim-no-lyrics");
    choose(Command::Working);   // the circle is born 3 s later
    turnUntil(4, [] { return !app->content.sessions.empty(); });
    sheet(L"sheet-split", { middle - static_cast<int>(150 * s), 0, middle + static_cast<int>(170 * s), static_cast<int>(62 * s) });
    turnFor(.8);
    picture(L"circle");
    click(circleX(), 29);
    turnFor(.9);
    picture(L"circle-swapped-claude-working");
    away();
    choose(Command::Needs);
    turnUntil(4, [] { return last.spark < .9f; });
    turnFor(.3);
    picture(L"spark");
    turnFor(1.6);
    picture(L"claude-slim-needs");
    point(last.left + 20, 29);
    turnFor(1.2);
    picture(L"claude-large-needs");
    choose(Command::TwoSessions);
    turnFor(4);
    picture(L"claude-large-two-sessions");
    away();
    choose(Command::NoMusic);
    choose(Command::Done);
    turnFor(5);
    picture(L"claude-slim-done");
    point(last.left + 20, 29);
    turnFor(1.2);
    picture(L"claude-large-done");
    choose(Command::Working);
    turnFor(4);
    picture(L"claude-large-working");
    away();
    choose(Command::NoClaude);
    turnFor(4);
    picture(L"strip");
    point(0, 5);
    turnFor(1);
    picture(L"open-spotify");
    away();
    turnFor(1);
    choose(Command::Playing);
    turnFor(1);
    choose(Command::Pause);
    turnFor(1);
    picture(L"island-paused");
    choose(Command::Pause);
    turnFor(1);
    rightClickAt(-70, 29);
    turnFor(.9);
    picture(L"menu");
    rightClickAt(-70, 29);
    turnFor(.5);
    printf("pictures in %ls: %d failure(s)\n", folder.c_str(), failures);
    return failures ? 1 : 0;
}

// ---------- out of the way, as the owner would see it ----------
const wchar_t* caption = L"";
// a made-up browser, tabs where the pill lies, drawn on our own sheet
LRESULT CALLBACK browserProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m != WM_PAINT) return DefWindowProcW(h, m, w, l);
    PAINTSTRUCT paint;
    const HDC dc = BeginPaint(h, &paint);
    RECT all;
    GetClientRect(h, &all);
    const auto fill = [&](RECT r, COLORREF colour) {
        const HBRUSH brush = CreateSolidBrush(colour);
        FillRect(dc, &r, brush);
        DeleteObject(brush);
    };
    const auto words = [&](RECT r, const wchar_t* text, int size, COLORREF colour) {
        const HFONT font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        const HGDIOBJ old = SelectObject(dc, font);
        SetTextColor(dc, colour);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, text, -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
    };
    fill(all, RGB(255, 255, 255));
    fill({ 0, 0, all.right, 46 }, RGB(0xde, 0xe1, 0xe6));
    const wchar_t* const tabs[] = { L"Inbox (3) - Mail", L"Q3 budget - Sheets", L"Pull requests \x00b7 island", L"Weather today", L"Lemon tart recipe", L"Design system" };
    for (int i = 0; i < 6; ++i) {
        const int x = 6 + i * 112;
        fill({ x, 9, x + 109, 46 }, i == 2 ? RGB(255, 255, 255) : RGB(0xee, 0xf0, 0xf3));
        words({ x + 9, 19, x + 103, 42 }, tabs[i], 15, RGB(0x1f, 0x1f, 0x1f));
    }
    fill({ 70, 53, all.right - 30, 80 }, RGB(0xf1, 0xf3, 0xf4));
    words({ 84, 56, all.right - 40, 80 }, L"github.com/example/island/pulls", 15, RGB(0x45, 0x45, 0x45));
    words({ 40, 100, all.right, 134 }, caption, 22, RGB(0, 0, 0));
    EndPaint(h, &paint);
    return 0;
}

int aside(const std::wstring& path) {
    turnFor(1);
    outOfTheWay();
    SetWindowLongPtrW(backdrop, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(browserProc));
    claudeNow(Claude::Working);   // for the circle, and lyrics for text in the pill
    app->logic.mode(app->lyrics = true);
    app->dirty = true;
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    const RECT part{ middle - 300, 0, middle + 300, 150 };
    const int w = part.right - part.left, h = part.bottom - part.top, gap = 8;
    std::vector<uint32_t> all(static_cast<size_t>(3 * w + 2 * gap) * h, 0xff000000);
    const auto shot = [&](int i, const wchar_t* what) {
        caption = what;
        InvalidateRect(backdrop, nullptr, TRUE);
        turnFor(.3);
        const std::vector<uint32_t> px = grab(part);
        for (int y = 0; y < h; ++y) std::copy_n(&px[static_cast<size_t>(y) * w], w, &all[static_cast<size_t>(y) * (3 * w + 2 * gap) + i * (w + gap)]);
    };
    turnFor(1.5);
    shot(0, L"1. Normal");
    ctrlDown = true;
    point(last.left + 20, 29);
    turnFor(.4);
    shot(1, L"2. Ctrl, pointer on it: see-through, clicks go below");
    ctrlDown = false;
    away();
    turnFor(.6);
    point(last.left + 20, 29);
    turnFor(.05);
    wheel(WHEEL_DELTA);
    away();
    turnFor(1);
    shot(2, L"3. Scrolled up: the line");
    if (onlyOurs()) save(path, all, 3 * w + 2 * gap, h);
    else ++failures;
    printf("%s: %d failure(s), picture %ls\n", failures ? "FAILED" : "OK", failures, path.c_str());
    return failures ? 1 : 0;
}

// ---------- smoothness ----------
double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[static_cast<size_t>((v.size() - 1) * p)];
}
void report(const char* who, const std::vector<double>& gaps) {
    int slow = 0, late = 0;
    for (double g : gaps) slow += g > 9, late += g > 12.5;
    printf("%-12s %4zu intervals: median %.2f ms, 95%% %.2f ms, worst %.2f ms, over 9 ms %d (%.1f %%), a refresh late %d (%.1f %%)\n",
        who, gaps.size(), percentile(gaps, .5), percentile(gaps, .95), percentile(gaps, 1), slow, 100.0 * slow / std::max<size_t>(1, gaps.size()),
        late, 100.0 * late / std::max<size_t>(1, gaps.size()));
}

// A window that only moves a rectangle, the way the compositor moves the island: one change per screen refresh.
struct Bare {
    HWND window;
    winrt::Windows::UI::Composition::Compositor c;
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{ nullptr };
    winrt::Windows::UI::Composition::SpriteVisual rectangle{ nullptr };

    Bare(const RECT& r) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"IslandBare";
        RegisterClassW(&wc);
        window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT,
            wc.lpszClassName, L"bare", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
        SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
        winrt::check_hresult(c.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>()->CreateDesktopWindowTarget(
            window, TRUE, reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(winrt::put_abi(target))));
        rectangle = c.CreateSpriteVisual();
        rectangle.Brush(c.CreateColorBrush({ 255, 0, 0, 0 }));
        target.Root(rectangle);
    }
    ~Bare() { DestroyWindow(window); }
    void run(double length, std::vector<double>& gaps) {
        ShowWindow(window, SW_SHOWNOACTIVATE);
        const double start = seconds();
        double before = 0;
        while (seconds() - start < length) {
            const float k = static_cast<float>(.5 - .5 * std::cos((seconds() - start) * 12));
            rectangle.Offset({ 120 - 100 * k, 12, 0 });
            rectangle.Size({ 240 + 260 * k, 46 + 200 * k });
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            DwmFlush();
            const double now = seconds();
            if (before > 0) gaps.push_back((now - before) * 1000);
            before = now;
        }
        ShowWindow(window, SW_HIDE);
    }
};

int smooth() {
    DWM_TIMING_INFO timing{ sizeof timing };
    DwmGetCompositionTimingInfo(nullptr, &timing);
    printf("screen: %.1f Hz\n", timing.rateRefresh.uiDenominator ? static_cast<double>(timing.rateRefresh.uiNumerator) / timing.rateRefresh.uiDenominator : 0.);
    turnFor(1.2);
    Bare bare(area);
    std::vector<double> ours, drawnGaps, theirs;
    double drawnAt = 0;
    app->drawn = [&](const Frame& f) {
        last = f;
        drawnAt = seconds();
    };
    for (int round = 0; round < 8; ++round) {
        // the island: opening and closing, each measured while its springs move fast
        for (const bool open : { true, false }) {
            if (open) point(-70, 29);
            else away();
            turnUntil(1, [&] { return (last.look == Look::Large) == open; });
            // two moments of each step: when the screen lets the loop go on, which is when the rectangle is timed too,
            // and when the frame was drawn, which shows work before it that would make it late
            const double until = seconds() + .5;
            for (double woke = 0, done = 0; seconds() < until;) {
                drawnAt = 0;
                app->turn(until);
                const double now = seconds();
                if (woke > 0) ours.push_back((now - woke) * 1000);
                woke = now;
                if (drawnAt > 0 && done > 0) drawnGaps.push_back((drawnAt - done) * 1000);
                if (drawnAt > 0) done = drawnAt;
            }
            turnFor(.3);
        }
        ShowWindow(app->window.picture(), SW_HIDE);   // the same minute, the same place, one of them at a time
        bare.run(1, theirs);
        ShowWindow(app->window.picture(), SW_SHOWNOACTIVATE);
    }
    report("the island", ours);
    report("its drawing", drawnGaps);
    report("a rectangle", theirs);
    return 0;
}

// ---------- the real sources: a made-up player of our own, and session files we write ----------
const wchar_t* const kPlayer = L"island_live_player.exe";

std::filesystem::path sessionFolder;       // what the program is given in place of the owner's
std::vector<std::string> opened;           // the sessions a click asked for: open() itself takes the focus
int spotifyOpened = 0, shellCalls = 0;
BOOL WINAPI shellStub(SHELLEXECUTEINFOW*) { ++shellCalls; return TRUE; }   // nothing is ever really opened

// as the add-on writes them, with this program as theirs; ago: seconds since this status began
void session(const std::string& id, const char* status, const char* more = "", int ago = 0) {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    const long long at = ((static_cast<long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) - 116444736000000000) / 10000;
    std::ofstream(sessionFolder / (id + ".json"), std::ios::binary)
        << "{\"v\":1,\"session\":\"" << id << "\",\"project\":\"test-project-" << id << "\",\"entry\":\"cli\",\"pid\":" << GetCurrentProcessId()
        << ",\"status\":\"" << status << "\",\"since\":" << at - ago * 1000 << ",\"at\":" << at << more << "}";
}

// the screen at this place of the island, 0xffRRGGBB
uint32_t pixel(float x, float y) {
    const POINT p = screenAt(x, y);
    return grab({ p.x, p.y, p.x + 1, p.y + 1 })[0];
}
bool nearly(uint32_t a, uint32_t b) {
    for (int k = 0; k < 24; k += 8)
        if (std::abs(static_cast<int>(a >> k & 255) - static_cast<int>(b >> k & 255)) > 12) return false;
    return true;
}
bool grey(const float (&c)[3]) { return c[0] == c[1] && c[1] == c[2]; }

// the owner's picture: the island as it is now, one under another
std::vector<uint32_t> shots;
int shotWidth = 0, shotHeight = 0;
void shot(int tall = 232) {
    const float s = app->window.pxPerDip();
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2, half = static_cast<int>(230 * s);
    const RECT r{ middle - half, 0, middle + half, static_cast<int>(tall * s) };
    if (!onlyOurs()) return check(false, "another window is over the test area: no picture");
    const std::vector<uint32_t> px = grab(r);
    shotWidth = r.right - r.left;
    if (shotHeight) shots.insert(shots.end(), static_cast<size_t>(shotWidth) * 8, 0xff808080);
    shots.insert(shots.end(), px.begin(), px.end());
    shotHeight = static_cast<int>(shots.size()) / shotWidth;
}

// ---------- --bar: the time bar, as the planner will look at it ----------
int timeBar(const std::wstring& path) {
    turnFor(1);
    point(-70, 29);
    turnFor(.3);
    point(-68, 29);   // it moves: a pointer that was there at the start opens nothing
    turnFor(.9);
    const auto onto = [](double at, float down) {   // the mouse to that time of the song, on the bar
        point(last.left + kBarLeft + (kBarRight - kBarLeft) * static_cast<float>(at / last.dur), last.top + kBarY + down);
    };
    const auto take = [](auto shows, const char* what) {
        turnFor(.4);
        check(last.look == Look::Large && shows(), what);
        shot(272);   // the card with lyrics ends 262 down
    };
    point(-150, 60);   // on the card, off the bar
    take([] { return last.hover < 0; }, "1: at rest");
    onto(240, 0);
    take([] { return last.hover > last.pos; }, "2: the mouse on the bar, after the dot");
    onto(60, 0);
    take([] { return last.hover >= 0 && last.hover < last.pos; }, "3: before the dot");
    send(WM_LBUTTONDOWN);
    turnFor(.05);
    onto(100, 0);
    take([] { return last.pressed == Control::Seek && std::fabs(last.pos - 100) < 1; }, "4: held at a new place");
    send(WM_LBUTTONUP);
    turnFor(.2);
    click(163.4f, 91.3f);   // to the lyrics
    turnFor(1);
    onto(240, 50);
    take([] { return last.lyrics && last.hover > last.pos; }, "5: with lyrics open, the mouse on the bar");

    // Claude, beside a song that has long been paused: one that goes from no music to paused has no 30 s left
    away();
    choose(Command::NoMusic);
    choose(Command::Paused);
    claudeNow(Claude::Working);
    turnFor(1.5);
    check(last.look == Look::Slim && last.front == Front::Claude && last.split > .99f, "6: Claude working, the song in the circle");
    shot(272);
    click(last.left + 19, 29);   // on the logo
    turnFor(.8);
    take([] { return last.front == Front::Claude && std::fabs(last.h - 83) < .5f; }, "7: the card without a question, 83 high");
    claudeNow(Claude::Needs);
    turnFor(1.5);                // the spark has run
    take([] { return last.front == Front::Claude && last.h > 100; }, "8: the card with a question only");
    if (shotWidth) save(path, shots, shotWidth, static_cast<int>(shots.size()) / shotWidth);
    printf("%s: %d failure(s), picture %ls\n", failures ? "FAILED" : "OK", failures, path.c_str());
    return failures ? 1 : 0;
}

// ---------- --real: a lyrics service of our own on 127.0.0.1, with invented texts ----------
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {   // never another host
    return wcscmp(host, L"127.0.0.1") ? nullptr : realConnect(session, host, port, reserved);
}

// By what is in the title: "Silent" has no lyrics, "Slow" is answered after 1.5 s.
struct LyricsService {
    SOCKET listener;
    unsigned short port = 0;
    std::thread worker;
    LyricsService() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 8);
        getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n);
        port = ntohs(a.sin_port);
        worker = std::thread([this] {
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                std::string in;
                char buffer[4096];
                for (int k; in.find("\r\n\r\n") == std::string::npos && (k = recv(s, buffer, sizeof buffer, 0)) > 0;) in.append(buffer, k);
                const bool silent = in.find("Silent") != std::string::npos, slow = in.find("Slow") != std::string::npos;
                if (slow) Sleep(1500);
                const std::string body = silent ? "" : slow ? R"({"syncedLyrics":"[00:00.00] slow to come"})"
                    : R"({"syncedLyrics":"[00:00.00] an invented first line that the pill has to widen for\n[00:14.00] the second line\n[00:18.00] and the third\n[00:40.00] after the jump"})";
                const std::string out = std::string("HTTP/1.1 ") + (silent ? "404 X" : "200 OK") + "\r\nContent-Length: " +
                                        std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                ::send(s, out.data(), static_cast<int>(out.size()), 0);
                shutdown(s, SD_SEND);
                closesocket(s);
            }
        });
    }
    ~LyricsService() {
        closesocket(listener);
        worker.join();
        WSACleanup();
    }
};

// 5: the lyrics of a made-up song from that service, and the wave of a player that makes no sound
void lyricsAndWave(const std::filesystem::path& home) {
    LyricsService service;
    LyricsSetup setup;
    setup.address = L"http://127.0.0.1:" + std::to_wstring(service.port);
    setup.settle = .2;
    check(!app->texts && app->sound, "5: a player that is not Spotify: its sound is listened to, its songs are asked about nowhere");
    app->texts = std::make_unique<Lyrics>(home / L"lyrics", [to = app->window.input()] { PostMessageW(to, kNews, 0, 0); }, setup);
    app->logic.mode(app->lyrics = true);
    away();
    madeup::Player player(kPlayer);
    const auto play = [&](const char* title, double pos, double dur) {   // as Windows reports a new song: the length first
        player.time(pos, dur);
        player.song(title, "Album Five", "two", "The Made-Up Players");
        player.status("playing");
    };
    const auto pill = [](const wchar_t* words) { return std::clamp(std::ceil(app->renderer.lineWidth(words)) + 42.8f + 8 + 122, 193.f, 420.f); };

    const wchar_t* const first = L"an invented first line that the pill has to widen for";
    play("Sung Song", 10, 200);
    turnUntil(5, [&] { return app->content.line == first; });
    turnFor(1);
    check(last.lyrics && app->content.line == first && std::fabs(last.w - pill(first)) < .5f,
          "5: the song's lyrics reach the pill, " + num(last.w) + " wide");
    double took = turnUntil(6, [] { return app->content.line == L"the second line"; });
    check(took >= 0 && std::fabs(last.pos - 14) < .25, "5: the next line in time, at " + num(last.pos, 2) + " s");
    turnFor(.8);
    const unsigned wakes = app->wakes, listened = app->sound->wakes();
    turnFor(2);
    check(app->wakes - wakes <= 8 && app->sound->wakes() == listened,
          "5: between two lines it sleeps, " + std::to_string(app->wakes - wakes) + " wakes in 2 s, and nothing listens behind the lyric pill");
    took = turnUntil(4, [] { return app->content.line == L"and the third"; });
    check(took >= 0 && std::fabs(last.pos - 18) < .25, "5: and the one after it, at " + num(last.pos, 2) + " s");
    player.time(41, 200);
    took = turnUntil(2, [] { return app->content.line == L"after the jump"; });
    check(took >= 0 && took < .5, "5: a jump in the song: the right line after " + num(took * 1000, 0) + " ms");

    // a jump by the time bar: the player has not answered, and the line is already that of the dot
    player.say("takes|seek");
    turnUntil(2, [] { return last.extras.canSeek; });
    point(last.left + 20, 29);
    turnUntil(2, [] { return last.look == Look::Large; });
    turnFor(.9);
    const auto jump = [](double at) {
        click(last.left + kBarLeft + (kBarRight - kBarLeft) * static_cast<float>(at / 200), last.top + kBarY + 50);
    };
    jump(15);
    check(app->content.line == L"the second line" && std::fabs(last.pos - 15) < .5,
          "5: a drag of the time bar: dot and line at once, at " + num(last.pos, 2) + " s");
    player.time(15, 200);   // now it answers, as Spotify does
    player.status("paused");
    turnUntil(2, [] { return last.music == Music::Paused; });
    turnFor(.3);
    jump(19);
    check(last.music == Music::Paused && app->content.line == L"and the third" && std::fabs(last.pos - 19) < .5,
          "5: and the same while paused, at " + num(last.pos, 2) + " s");
    away();
    turnFor(1);

    const float wide = last.w;
    play("Slow Song", 0, 180);
    turnUntil(2, [] { return app->content.title == L"Slow Song"; });
    turnFor(.7);
    check(last.lyrics && std::fabs(last.w - wide) < .5f && app->content.line == L"\u266A",
          "5: a new song keeps the look while its answer is coming: " + num(last.w) + " wide, a note for the line");
    bool kept = true;
    took = turnUntil(4, [&] { kept = kept && last.lyrics; return app->content.line == L"slow to come"; });
    turnFor(1);
    check(took >= 0 && kept && std::fabs(last.w - pill(L"slow to come")) < .5f,
          "5: then its own line, " + num(last.w) + " wide, and no fall back to the wave on the way");

    play("Silent Song", 0, 190);
    turnUntil(2, [] { return app->content.title == L"Silent Song"; });
    took = turnUntil(3, [] { return !last.lyrics && !last.hasLyrics; });
    turnFor(1);
    check(took >= 0 && took < 2 && std::fabs(last.w - 193) < .5f, "5: \"none\" brings the wave back after " + num(took, 2) + " s");
    float low = 1, high = 0;
    turnUntil(2.5, [&] { low = std::min(low, last.bars[2]); high = std::max(high, last.bars[2]); return false; });
    check(high - low > .15f, "5: the player is silent and the bars still move, " + num(low, 2) + " to " + num(high, 2));
    app->logic.mode(app->lyrics = false);
    app->texts.reset();
}

int realSources() {
    setvbuf(stdout, nullptr, _IONBF, 0);   // so that what was checked is seen even if it ends badly
    const double began = seconds();
    const std::wstring exe = madeup::here(L"island_live_player.exe");
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!CopyFileW(self, exe.c_str(), FALSE)) return printf("could not copy the made-up player\n"), 1;
    // the program's folder, in place of the owner's. With a client id of our own the "+" is there and asks for a login;
    // without a login nothing is ever asked of Spotify, and the browser is the stub.
    const std::filesystem::path home = madeup::here(L"real");
    sessionFolder = home / L"claude";
    std::error_code ec;
    std::filesystem::remove_all(home, ec);
    std::filesystem::create_directories(sessionFolder, ec);
    std::ofstream(home / L"spotify-client-id.txt") << "0123456789abcdef0123456789abcdef";
    void* const getFront = redirect("GetForegroundWindow", reinterpret_cast<void*>(frontStub));
    void* const setFront = redirect("SetForegroundWindow", reinterpret_cast<void*>(setFrontStub));
    redirect("ShellExecuteExW", reinterpret_cast<void*>(shellStub));
    realConnect = reinterpret_cast<decltype(&WinHttpConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));
    inFront = nullptr;

    auto program = std::make_unique<App>(kPlayer, home);
    app = program.get();
    app->startsWithWindows = [] { return false; };
    app->startWithWindows = [](bool) {};
    app->openSpotify = [] { ++spotifyOpened; };
    app->openSession = [](const std::string& id) { opened.push_back(id); };
    app->drawn = [](const Frame& f) { last = f; };
    away();

    // 1
    turnFor(.6);
    check(last.look == Look::Strip && app->content.title.empty() && app->content.artist.empty() && app->logic.shown().empty(),
          "1: no player and no session file: the line, and nothing made up");

    // 7: a session that finishes sparks and has the pill, whatever window is in front, and one click goes to it
    session("one", "busy");
    double took = turnUntil(2, [] { return last.front == Front::Claude; });
    check(took >= 0 && took < .5, "7, 8: a session file, while all is at rest: shown after " + num(took * 1000, 0) + " ms");
    inFront = backdrop;   // a window of ours, and the session's program is ours: "its" window is in front
    session("one", "idle", ",\"finished\":true", 2);
    const bool sparked = turnUntil(1.5, [] { return last.spark < .9f; }) >= 0;
    turnFor(1.2);         // the spark has run, and the pill says what it announced
    check(sparked && last.look == Look::Slim && last.front == Front::Claude && !app->content.sessions.empty() &&
              app->content.sessions[0].state == ClaudeState::Done, "7: done with its window in front: the spark, and the pill");
    click(last.left + last.w / 2, 29);
    turnFor(.9);
    check(opened == std::vector<std::string>{ "one" } && spotifyOpened == 0 && shellCalls == 0 && last.look != Look::Large &&
              last.front == Front::None && app->logic.shown().empty(),
          "7: one click on the pill asks for that conversation and nothing else, and the green is gone");
    opened.clear();
    inFront = nullptr;
    away();

    // 7: the click on one that asks
    session("one", "waiting", ",\"ask\":\"May the test run its own checks once more?\"");
    session("two", "busy");
    turnUntil(2, [] { return app->content.sessions.size() == 2 && app->content.sessions[0].state == ClaudeState::Needs; });
    turnFor(.6);
    point(last.left + 20, 29);   // the logo
    turnUntil(1, [] { return last.look == Look::Large; });
    turnFor(.8);
    shot();               // the third of the picture, put at its end below
    const std::vector<uint32_t> card = std::move(shots);
    shots.clear(), shotHeight = 0;
    away();
    turnFor(.9);
    click(last.left + last.w / 2, 29);   // the name: the card, and no session
    turnFor(.9);
    check(opened.empty() && last.look == Look::Large && last.front == Front::Claude, "7: a click on Claude's pill opens the card and no session");
    click(last.left + last.w - 46, last.top + 41.5f);   // its arrow
    check(opened == std::vector<std::string>{ "one" }, "7: the arrow asks for that one to be opened");
    away();
    turnFor(.5);

    // 3
    auto player = std::make_unique<madeup::Player>(kPlayer);
    player->song("A Song of the Test", "Album One", "two", "The Made-Up Players");
    player->time(10, 200);
    const double from = seconds();
    player->status("playing");
    turnUntil(3, [] { return last.music == Music::Playing && !grey(app->content.waveTop); });
    turnFor(1);
    check(app->content.title == L"A Song of the Test" && app->content.artist == L"The Made-Up Players" && last.music == Music::Playing &&
              last.dur == 200 && std::fabs(last.pos - 10 - (seconds() - from)) < .6,
          "3: the player's song, artist, length and position: " + num(last.pos) + " of " + num(last.dur, 0) + " s");
    shot();
    click(last.left + last.w / 2, 29);   // pause
    for (const double end = seconds() + 2; player->pressed.empty() && seconds() < end;) turnFor(.05), player->say("ping");
    turnFor(.2);
    const bool waited = last.music == Music::Playing;
    player->status("paused");
    took = turnUntil(1, [] { return last.music == Music::Paused; });
    check(player->pressed == std::vector<std::string>{ "pause" } && waited && took >= 0,
          "3: pause goes to the player, and the island shows it when the player says so");
    player->status("playing");
    away();
    turnFor(.3);
    point(last.left + 20, 29);
    turnUntil(2, [] { return last.look == Look::Large; });
    turnFor(.9);
    shot();

    // 3: shuffle and loop are what Windows says, and a click asks the player. The "+" is the library's.
    player->say("takes|shuffle"), player->say("takes|repeat");
    check(turnUntil(2, [] { return last.extras.canShuffle && last.extras.canLoop; }) >= 0, "3: the player takes shuffle and loop: both allowed");
    player->pressed.clear();
    click(-160.8f, 168.7f);
    click(160.8f, 168.7f);
    for (const double end = seconds() + 2; player->pressed.size() < 2 && seconds() < end;) turnFor(.05), player->say("ping");
    check(player->pressed == std::vector<std::string>{ "shuffle on", "repeat all" } && !last.extras.shuffle && last.extras.loop == Repeat::Off,
          "3: the clicks go to the player, not to the island");
    player->say("shuffle|on"), player->say("repeat|all");
    check(turnUntil(2, [] { return last.extras.shuffle && last.extras.loop == Repeat::All; }) >= 0, "3: and are shown when the player says so");
    check(last.extras.saved == Saved::Login && shellCalls == 0, "the \"+\" is there, and nothing was opened for it yet");
    click(122, 66.7f);
    check(turnUntil(2, [] { return shellCalls == 1; }) >= 0, "a click on it asks for the login page");
    point(last.left + 20, 29);   // back onto the cover, where no button is lit
    turnFor(.3);

    // 4: the large cover's middle, and the place of the remaining time
    const auto coverAt = [] { return pixel(last.left + 56, last.top + 56); };
    player->song("The Second Song", "Album Two", "-", "The Made-Up Players");
    turnUntil(1.5, [] { return app->content.title == L"The Second Song"; });
    turnFor(.8);
    check(nearly(coverAt(), 0xff2c2c2e) && grey(app->content.waveTop) && grey(app->content.waveFoot),
          "4: until its cover is there: a dark square and grey bars");
    const float shown = last.marquee;
    player->song("The Second Song", "Album Two", "1450c8", "The Made-Up Players");
    turnUntil(2, [] { return !grey(app->content.waveTop); });
    turnFor(.3);
    check(nearly(coverAt(), 0xff1450c8) && last.marquee > shown, "4: the cover that comes later is the same new song");
    player->time(3, 0);
    player->song("An Advert", "", "-", "", "");
    turnUntil(2, [] { return app->content.title == L"An Advert" && last.dur == 0; });
    turnFor(.5);
    const POINT a = screenAt(last.left + 350, last.top + 106), b = screenAt(last.left + 385, last.top + 120);
    int bright = 0;
    for (const uint32_t p : grab({ a.x, a.y, b.x, b.y })) bright += (p >> 8 & 255) > 60;
    check(last.dur == 0 && bright == 0, "4: no length: no remaining time, " + std::to_string(bright) + " lit pixels where it would stand");
    player->song(std::string(300, 'W'), "Album Three", "-", "\xf0\x9f\x8e\xb5 \xe4\xb8\xad\xe6\x96\x87");
    turnUntil(2, [] { return app->content.title.size() == 300; });
    turnFor(.3);
    check(app->content.title.size() == 300 && app->content.artist == L"\U0001F3B5 \u4E2D\u6587", "4: 300 characters, emoji and Chinese");

    // 3: Spotify closes under the open card
    player.reset();
    took = turnUntil(3, [] { return app->content.title.empty(); });
    turnFor(.6);
    check(took >= 0 && app->content.artist.empty() && grey(app->content.waveTop) && last.music == Music::None,
          "3: Spotify closed under the open card: no old song is left");

    // 1, 3: nothing left, so the line; its pill opens Spotify, and its menu has no Demo
    std::filesystem::remove(sessionFolder / "one.json", ec);
    std::filesystem::remove(sessionFolder / "two.json", ec);
    away();
    turnUntil(3, [] { return last.look == Look::Strip && !app->pointing; });
    point(0, 5);
    turnFor(.8);
    click(0, 29);
    check(spotifyOpened == 1, "3: the click on Open Spotify goes to Spotify");
    rightButton();
    turnFor(.9);
    check(last.front == Front::Menu && std::fabs(last.h - 392) < .5f, "1: the menu has no Demo: " + num(last.h) + " high");
    rightClickAt(cardX(30), cardY(36));
    away();

    turnFor(1);
    lyricsAndWave(home);

    // 8: quit while a huge cover is being read and session files keep changing
    auto heavy = std::make_unique<madeup::Player>(kPlayer);
    heavy->song("A Heavy One", "Album Four", "808080:4096x4096");
    heavy->status("playing");
    turnUntil(5, [] { return app->content.title == L"A Heavy One"; });
    std::atomic<bool> stop = false;
    std::thread writer([&] {
        for (int i = 0; !stop; ++i) session("one", i % 2 ? "busy" : "waiting"), Sleep(1);
    });
    turnFor(.2);
    const double quit = seconds();
    PostMessageW(app->window.input(), kChosen, static_cast<WPARAM>(Command::Quit), 0);
    const bool over = ends();
    program.reset();
    took = seconds() - quit;
    check(over && took < 1, "8: quit with both sources busy: gone after " + num(took * 1000, 0) + " ms");
    stop = true;
    writer.join();
    heavy.reset();

    redirect("GetForegroundWindow", getFront);
    redirect("SetForegroundWindow", setFront);
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    check(!tookFocus && pid != GetCurrentProcessId() && shellCalls == 1, "nothing else was opened and the focus never came here");
    if (!card.empty() && shotWidth) {
        shots.insert(shots.end(), static_cast<size_t>(shotWidth) * 8, 0xff808080);
        shots.insert(shots.end(), card.begin(), card.end());
        save(madeup::here(L"real.png"), shots, shotWidth, static_cast<int>(shots.size()) / shotWidth);
    }
    printf("%s: %d failure(s), %.0f s\n", failures ? "FAILED" : "OK", failures, seconds() - began);
    return failures ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--player")) return madeup::player();
    if (!claimIsland()) {
        printf("an island is running already: not testing over it\n");
        return 2;
    }
    void* const real = redirect("GetCursorPos", reinterpret_cast<void*>(cursorStub));
    void* const realKeys = redirect("GetAsyncKeyState", reinterpret_cast<void*>(keyStub));
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, onForeground, 0, 0, WINEVENT_OUTOFCONTEXT);
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    area = { middle - 340, 0, middle + 340, std::max(370, static_cast<int>(370 * GetDpiForSystem() / 96)) };   // the menu ends 356 down
    backdrop = backdropWindow(area);   // first, so that the island lands above it
    // settings of the test's own, next to it: never the owner's
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const std::filesystem::path home = std::filesystem::path(self).parent_path() / L"live" / L"home";
    std::filesystem::remove_all(home);
    const bool menuOnly = argc > 2 && !wcscmp(argv[1], L"--menu");
    if (menuOnly) {
        std::filesystem::create_directories(home);
        std::ofstream(home / L"settings.txt") << "90\nlyrics\n";
    }
    int result = 2;
    if (argc > 1 && !wcscmp(argv[1], L"--real")) result = realSources();
    else {
        App program(nullptr, home);
        app = &program;
        app->drawn = everyFrame;
        app->startsWithWindows = [] { return starts; };
        app->startWithWindows = [](bool on) { written.push_back(on), starts = on; };
        if (menuOnly) {
            const double began = seconds();
            turnFor(1.2);
            const float s = app->window.pxPerDip() / (GetDpiForSystem() / 96.f);
            check(std::fabs(s - .9f) < .001f && app->lyrics && app->content.menu.size == 90, "starts as remembered: " + num(s, 2) + " and lyrics");
            click(last.left + last.w - 104, 29);   // to the wave
            away();
            turnFor(1);
            rightClickAt(last.left + 20, 29);
            turnFor(.9);
            clickOn(Control::Size100);
            rightClickAt(cardX(30), cardY(36));
            theMenu();
            remembered(home);
            menuPicture(argv[2]);
            rightClickAt(last.left + 20, 29);
            turnFor(.9);
            const MenuBox quit = menuBox(Control::Quit);
            point(cardX(quit.x + quit.w / 2), cardY(quit.y + quit.h / 2));
            send(WM_LBUTTONDOWN);
            turnFor(.05);
            send(WM_LBUTTONUP);
            check(ends(), "Quit ends the program");
            DWORD pid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &pid);
            check(!tookFocus && pid != GetCurrentProcessId(), "keyboard focus never came to this program");
            printf("%s: %d failure(s), %.0f s\n", failures ? "FAILED" : "OK", failures, seconds() - began);
            result = failures ? 1 : 0;
        } else if (argc > 2 && !wcscmp(argv[1], L"--pictures")) {
            folder = argv[2];
            result = pictures();
        } else if (argc > 2 && !wcscmp(argv[1], L"--aside")) result = aside(argv[2]);
        else if (argc > 2 && !wcscmp(argv[1], L"--bar")) result = timeBar(argv[2]);
        else if (argc > 1 && !wcscmp(argv[1], L"--smooth")) result = smooth();
        else if (argc > 1 && !wcscmp(argv[1], L"--signs")) signButtons(), result = failures != 0;
        else result = checks(argc > 1 && !wcscmp(argv[1], L"--chat"));
    }
    redirect("GetCursorPos", real);
    redirect("GetAsyncKeyState", realKeys);
    DestroyWindow(backdrop);
    return result;
}
