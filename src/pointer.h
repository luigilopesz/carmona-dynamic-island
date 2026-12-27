// The big pointer: shaken, the mouse pointer becomes a large Mac arrow and shrinks back (see shake.h for when and how
// large). The real pointer is hidden meanwhile and comes back: no hook, no setting, no pointer scheme is touched.
// The same raw input hears the wheel near the island, where no window of ours would.
#pragma once
#include <windows.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class BigPointer {
public:
    // Its own thread listens and draws. wheel: a step of the wheel with the pointer in the area of listenIn(), called on
    // that thread. delta: as Windows has it, 120 a notch; touchpad: no device came with it; at: the pointer.
    explicit BigPointer(std::function<void(int delta, bool touchpad, POINT at)> wheel = {});
    ~BigPointer();           // the real pointer is back before this returns
    void allow(bool on);     // off in full screen and while the island is paused; at once. From any thread.
    void listenIn(const RECT& area);   // screen pixels: where it also listens while the mouse moves. From any thread.
    // A step now comes to wheel: the island window's own message of it is the same step, and is not to count.
    bool hears() const;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// The arrow itself, drawn in memory.
namespace arrow {

constexpr float kNormal = 19;   // DIP: the arrow's height at 1x, about that of Windows' own
struct Picture {
    int width = 0, height = 0, tipX = 0, tipY = 0;   // tip: where the pointer's place falls, a pixel's top left corner
    std::vector<uint32_t> pixels;                     // premultiplied BGRA, rows from the top
};
Picture draw(float high);   // high: the white tip to the lowest corner, px

}
