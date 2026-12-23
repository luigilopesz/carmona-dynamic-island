// Draws one Frame with one Content into the picture window. It decides nothing about behaviour.
// The program must carry the Inter font as a resource: INTER RCDATA "assets/fonts/Inter[opsz,wght].ttf"
#pragma once
#include "frame.h"
#include <windows.h>
#include <cstdint>
#include <memory>

class Renderer {
public:
    // Call everything from the one thread that pumps the window's messages. pxPerDip: Window::pxPerDip().
    Renderer(HWND picture, float pxPerDip);
    ~Renderer();

    // Makes these pixels the current cover and returns the number to put in Content::cover.
    unsigned cover(const uint32_t* premultipliedBgra, int width, int height);
    float lineWidth(const std::wstring& line);      // a lyric line in the slim pill, DIP
    Metrics measure(const Content& c);              // widestLine covers only c.line and c.nextLine
    void draw(const Frame& f, const Content& c);    // changes reach the screen when the thread next pumps

    void redraw(float pxPerDip);                    // DPI or device change: everything is drawn again
    void darkBehind(bool dark);                     // the thin inner line
    void reducedMotion(bool on);                    // large content is not scaled with the island
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
