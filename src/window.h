// The two windows: a click-through picture window, and a nearly invisible input window shaped like the island.
// They report what happens and decide nothing. All calls and callbacks are on the thread that pumps messages.
#pragma once
#include "frame.h"
#include <windows.h>
#include <functional>
#include <memory>

struct Events {
    std::function<void(float x, float y)> move, press, release;  // DIP, island coordinates
    std::function<void()> cancel;                                // the mouse was taken: no release will come
    // The shape is about to change, and the pointer lies here, not on it. What Windows then says about it is no move.
    std::function<void(float x, float y)> seen;
    std::function<void()> leave;
    std::function<void(int x, int y)> menu;                      // right click, screen pixels
    std::function<void(float x, float y, int delta)> wheel;      // DIP; 120 is one notch
    // the next three are also called once from the constructor
    std::function<void(bool)> fullScreen, darkBehind, reducedMotion;
    std::function<void(float pxPerDip)> redraw;                  // DPI, display or sleep: draw everything again
    std::function<void()> resumed;                               // the PC woke up
};

class Window {
public:
    explicit Window(Events events, float islandSize = 1);        // every length goes through islandSize
    ~Window();
    Window(const Window&) = delete;
    HWND picture() const;    // for the Renderer
    HWND input() const;
    float pxPerDip() const;
    // Whether the move, press or release being reported came from a mouse or pad, not from a program. Only inside those.
    bool real() const;
    void resize(float islandSize);   // from now on every length goes through this one; all is drawn again
    void update(const Frame& f);   // fits both windows to this frame; call it before drawing the frame
    void seeThrough(bool on);      // the island fades to 20 % (0.12 s), and the mouse goes to the window below
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
