// The ring round the thing the assistant means: a window of its own that every click goes
// through, there only while something is ringed.
#pragma once
#include <windows.h>
#include <cstdint>
#include <memory>
#include <vector>

class Ring {
public:
    Ring();
    ~Ring();
    void show(const RECT& box);   // desk pixels: it comes, or glides there; empty: it goes. From any thread
    void still(bool on);          // Windows' animations are off: no movement
    HWND window() const;          // while there is one

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// The ring itself, drawn in memory.
namespace ring {

struct Picture {
    int width = 0, height = 0, edge = 0;   // edge: px from each side of the picture to the box
    std::vector<uint32_t> pixels;          // premultiplied BGRA, rows from the top
};
Picture draw(int wide, int high, float scale);   // round a box of wide x high px, at `scale` px per DIP

}
