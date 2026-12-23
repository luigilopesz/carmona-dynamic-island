// The island's outline, ported from squircle(), neck() and circlePath() in the mockup. DIP, frame coordinates.
#pragma once
#include "frame.h"
#include <d2d1_1.h>
#include <cstdint>
#include <vector>
#include <winrt/base.h>

namespace shape {

// 'M','L': x y.  'C': x1 y1 x2 y2 x y.  'A': rx ry largeArc clockwise x y.  'Z'.
struct Seg { char op; float v[6]; };
using Path = std::vector<Seg>;

constexpr float kFar = 44.2f;        // pill end to circle centre once the circle is apart
constexpr float kPill = 36.7f;       // slim pill height, and the circle's size

// Radius of the second circle; it shrinks away as the pill grows to the large one.
float circleRadius(const Frame& f);
// Its middle, DIP below the pill's top.
float circleMiddle(const Frame& f);

Path squircle(float x, float y, float w, float h, float rTop, float rBottom);
Path outline(const Frame& f);                    // pill, neck and circle, as one path
Path sparkHalf(const Frame& f, int side);        // top edge from the screen's middle; side -1 left, 1 right

winrt::com_ptr<ID2D1PathGeometry> geometry(ID2D1Factory* factory, const Path& path);

// The spark: a line of light just inside the top edge and a glow around it. Its strength is this one set of numbers.
struct Spark {
    float line;    // the line's width, DIP
    float reach;   // how far the glow goes to each side of the line's middle, DIP; that middle is .9 inside the edge
    float glow;    // the glow's brightness at the line, of full white
};
constexpr Spark kSpark{ 3, 16.5f, .825f };

// Both sparkHalf lines and what is around them as device pixels, so that one light can be drawn down the two.
struct Light {
    // at: index in the picture; cover: of the line; glow: by the light around it; along: DIP from the middle, on a half of `way`
    struct Pixel { int at; float cover, glow, along; };
    int left = 0, top = 0, width = 1, height = 1;   // the picture, in device pixels from the screen's middle and top
    float way = 1;                                  // DIP: the mean of the two halves, which differ beside the circle
    std::vector<Pixel> pixels;                      // those on the line and in its glow
};
Light sparkLight(const Frame& f, float pxPerDip, const Spark& spark = kSpark);
// The light `t` seconds in: white, premultiplied, width x height pixels.
std::vector<uint32_t> sparkPicture(const Light& light, float t);

}
