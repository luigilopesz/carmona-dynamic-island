// The big pointer: shaken, the mouse pointer becomes a large Mac arrow and shrinks back (see shake.h for when and how
// large). The real pointer is hidden meanwhile and comes back: no hook, no setting, no pointer scheme is touched.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

class BigPointer {
public:
    BigPointer();            // its own thread listens and draws
    ~BigPointer();           // the real pointer is back before this returns
    void allow(bool on);     // off in full screen and while the island is paused; at once. From any thread.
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
