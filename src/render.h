// Draws one Frame with one Content into the picture window. It decides nothing about behaviour.
// The program must carry the Inter font as a resource: INTER RCDATA "assets/fonts/Inter-slim.ttf"
#pragma once
#include "frame.h"
#include <windows.h>
#include <cstdint>
#include <memory>
struct ID2D1DeviceContext;

constexpr uint32_t kBlue = 0x257de0;   // Claude Code's own: the signs of a session at work, which pulsate by Frame::pulse

class Renderer {
public:
    // Call everything from the one thread that pumps the window's messages. pxPerDip: Window::pxPerDip().
    // picture null (render_demo --blue): it draws as ever, and nothing is shown.
    Renderer(HWND picture, float pxPerDip);
    ~Renderer();

    // Makes these pixels the current cover and returns the number to put in Content::cover. Under 384 px a side they are
    // not copied: the renderer holds what it is given.
    unsigned cover(std::shared_ptr<const std::vector<uint32_t>> premultipliedBgra, int width, int height);
    unsigned cover(const uint32_t* premultipliedBgra, int width, int height);   // the tests': a copy
    unsigned shot(const uint32_t* premultipliedBgra, int side);   // the same for the screenshot and Content::shot
    float lineWidth(const std::wstring& line);      // a lyric line in the slim pill, DIP
    Metrics measure(const Content& c);              // widestLine covers only c.line and c.nextLine
    void draw(const Frame& f, const Content& c);    // changes reach the screen when the thread next pumps

    void redraw(float pxPerDip);                    // DPI or device change: everything is drawn again
    void darkBehind(bool dark);                     // the thin inner line
    void reducedMotion(bool on);                    // large content is not scaled with the island
    void moving(bool on);                           // a frame at every refresh follows: the caches are not emptied now

    // For render_demo --chat and --blue: the words of a slim pill painted into dc with no window, DIP from the pill's
    // corner. claude null: WhatsApp's own pill. Needs the INTER resource, as the renderer does. atWork, strength: the
    // colour of a session at work and how far its pulse has it.
    static void paintSlim(ID2D1DeviceContext* dc, float width, const Session* claude, uint32_t atWork = kBlue, float strength = 1);
    // The same for the Claude card, as claude() has it (also render_demo --card). whole: every line in one piece, as it
    // was before it pulsated.
    static void paintCard(ID2D1DeviceContext* dc, const std::vector<Session>& sessions, uint32_t atWork, float strength, bool whole = false,
        const Limits& limits = {});
    // The same for what a note puts on the circle (Frame::sign), in its box of shape::kPill (render_demo --notes).
    static void paintSign(ID2D1DeviceContext* dc, const Frame& f);

    void* stage() const;   // for render_demo --notes: the composition visual everything hangs on, as an IVisual
    // For render_demo --blue: the surfaces drawn so far, and how many pictures are seen at exactly this opacity.
    unsigned draws() const;
    int seenAt(float opacity) const;
    unsigned emptied() const;   // for render_demo --quiet: how often the drawing's caches were emptied
    bool awake() const;         // and whether the drawing's device is there
    int offscreen() const;      // and: how many groups have an off-screen picture, which only a blur may
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
