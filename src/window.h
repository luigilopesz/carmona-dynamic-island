// The two windows: a click-through picture window, and a nearly invisible input window shaped like the island.
// They report what happens and decide nothing. All calls and callbacks are on the thread that pumps messages.
#pragma once
#include "frame.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// A monitor as Windows has it, in the desk's pixels. name: its device interface path, the same after a restart, which
// \\.\DISPLAY1 and a number are not.
struct Screen { RECT area; UINT dpi; std::wstring name; bool primary; };
// The monitors that are there now. The tests put made-up ones here, before any Window is made.
extern std::vector<Screen> (*listScreens)();

// What a window that is seen says of a full screen on the monitor `area`, asked from the front; nothing: ask the one
// behind it. desktop: it is the desktop itself.
std::optional<bool> saysFull(const RECT& area, const RECT& window, DWORD style, DWORD exStyle, bool desktop);

struct Events {
    std::function<void(float x, float y)> move, press, release;  // DIP, island coordinates
    std::function<void()> cancel;                                // the mouse was taken: no release will come
    // The shape is about to change, and the pointer lies here, not on it. What Windows then says about it is no move.
    std::function<void(float x, float y)> seen;
    std::function<void()> leave;
    std::function<void(int x, int y)> menu;                      // right click, screen pixels
    std::function<void(float x, float y, int delta)> wheel;      // DIP; 120 is one notch
    // the next four are also called once from the constructor
    // fullScreen: the island's monitor has one. deskFull: Windows' own word, which is of the whole desk.
    std::function<void(bool)> fullScreen, deskFull, darkBehind, reducedMotion;
    std::function<void(float pxPerDip)> redraw;                  // DPI, display or sleep: draw everything again
    std::function<void()> resumed;                               // the PC woke up
    // The monitors as last listed: how many, four at most, and which one the island is on, from the left, from 0 (-1:
    // none of the four). Also once from the constructor.
    std::function<void(int count, int at)> screens;
    // only while the input window has the keys (takeFront): a WM_CHAR, or else up or down (vk)
    std::function<void(wchar_t ch, int vk)> key;
    std::function<void()> lostFront;                             // another window has the front now
};

class Window {
public:
    // Every length goes through islandSize. screen: the name of the chosen monitor; empty, or while that one is not there:
    // Windows' main one.
    explicit Window(Events events, float islandSize = 1, std::wstring screen = {});
    ~Window();
    Window(const Window&) = delete;
    HWND picture() const;    // for the Renderer
    HWND input() const;
    float pxPerDip() const;
    // Whether the move, press or release being reported came from a mouse or pad, not from a program. Only inside those.
    bool real() const;
    // Whether the wheel being reported was turned on a precision touchpad. Only inside that.
    bool touchpad() const;
    void resize(float islandSize);   // from now on every length goes through this one; all is drawn again
    std::wstring screenName(int at) const;   // of the monitor at that place from the left; empty: none there
    void moveTo(std::wstring screen);        // the chosen one from now on: there at once, and all is drawn again
    POINTFLOAT local(POINT screen) const;    // a point of the desk in island coordinates
    POINT onDesk(float x, float y) const;    // and back
    void update(const Frame& f);   // fits both windows to this frame; call it before drawing the frame
    // on: the island fades to 20 % (0.12 s) and the mouse goes to the window below
    void seeThrough(bool on);
    void raise();                  // back over the other windows, those that lie over the others too
    // The input window comes to the front and has the keys, and the window that was there is remembered. Only after a
    // click on the island: else Windows does not allow it. false: it did not.
    bool takeFront();
    void giveFront();              // back to that one, unless another window has the front by now
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
