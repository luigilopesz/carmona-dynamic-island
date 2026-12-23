// Plays hand-made frames (there is no logic here).
//   render_demo --check            the outline against the mockup's own paths; then the mouse on every button, drawn over
//                                  our own black sheet at 100, 125 and 150 % (about 30 s on screen); then the second circle's
//                                  middle over a white one, and the spark, both measured
//   render_demo --shots <folder>   every case on our own backdrop, one PNG of just that area each
//   render_demo --spark <png>      no window: the spark's light measured in memory, one picture of it, what it costs
//   render_demo --centre <png>     no window: ring, logo and cover measured in the second circle's middle, and a picture
//   render_demo --split <png>      no window: how the circle comes out of the pill, and how the large player takes it in,
//                                  frame by frame, in four pictures; and the outline check
//   render_demo --signs            only shuffle, loop, the "+", the microphone and the time bar: every state, and the
//                                  mouse on each button (part of --check)
//   render_demo --hit              which window Windows finds beside and inside the shape; callbacks; keyboard focus;
//                                  when the island goes back on top of other windows
//   render_demo --demo <seconds>   every look in turn: memory, frame times, keyboard focus, graphics adapters
//   render_demo --cpu              processor use at rest and with the wave moving, dwm included (50 s)
#include "../src/demo.h"
#include "../src/logic.h"
#include "../src/render.h"
#include "../src/shape.h"
#include "../src/window.h"
#include <d2d1_3.h>
#include <d2d1svg.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")

using winrt::com_ptr;

// ---------- the mockup's paths, printed by its own squircle(), neck(), circlePath() and drawSpark() ----------
struct OutlineCase { const char* name; float left, top, w, h, rTop, rBottom, split, stretch; const char* path; };
static const OutlineCase kOutlines[] = {
    { "strip", -60.0000f, 0.0f, 120.0f, 4.0f, 0.0f, 4.0f, 0.0f, 1.0f,
      "M60.000 0.000L60.000 0.000C60.000 0.000 60.000 0.000 60.000 0.000L60.000 0.000C60.000 0.000 60.000 0.000 60.000 0.000L60.000 0.000C60.000 0.000 60.000 0.000 60.000 0.000L60.000 0.000C60.000 0.702 59.815 1.392 59.464 2.000L59.464 2.000C59.113 2.608 58.608 3.113 58.000 3.464L58.000 3.464C57.392 3.815 56.702 4.000 56.000 4.000L-56.000 4.000C-56.702 4.000 -57.392 3.815 -58.000 3.464L-58.000 3.464C-58.608 3.113 -59.113 2.608 -59.464 2.000L-59.464 2.000C-59.815 1.392 -60.000 0.702 -60.000 0.000L-60.000 0.000C-60.000 0.000 -60.000 0.000 -60.000 0.000L-60.000 0.000C-60.000 0.000 -60.000 0.000 -60.000 0.000L-60.000 0.000C-60.000 0.000 -60.000 0.000 -60.000 0.000Z" },
    { "slim", -96.5000f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.0f, 1.0f,
      "M78.150 11.300L78.150 11.300C81.371 11.300 84.535 12.148 87.325 13.758L87.325 13.758C90.115 15.369 92.431 17.685 94.042 20.475L94.042 20.475C95.652 23.265 96.500 26.429 96.500 29.650L96.500 29.650C96.500 32.871 95.652 36.035 94.042 38.825L94.042 38.825C92.431 41.615 90.115 43.931 87.325 45.542L87.325 45.542C84.535 47.152 81.371 48.000 78.150 48.000L-78.150 48.000C-81.371 48.000 -84.535 47.152 -87.325 45.542L-87.325 45.542C-90.115 43.931 -92.431 41.615 -94.042 38.825L-94.042 38.825C-95.652 36.035 -96.500 32.871 -96.500 29.650L-96.500 29.650C-96.500 26.429 -95.652 23.265 -94.042 20.475L-94.042 20.475C-92.431 17.685 -90.115 15.369 -87.325 13.758L-87.325 13.758C-84.535 12.148 -81.371 11.300 -78.150 11.300Z" },
    { "large music", -204.0000f, 11.3f, 408.0f, 200.5f, 44.0f, 44.0f, 0.0f, 1.0f,
      "M136.739 11.300L136.739 11.300C156.106 11.300 165.790 11.300 174.523 14.182L176.214 14.596C187.596 18.739 196.561 27.704 200.704 39.086L201.118 40.777C204.000 49.510 204.000 59.194 204.000 78.561L204.000 144.539C204.000 163.906 204.000 173.590 201.118 182.323L200.704 184.014C196.561 195.396 187.596 204.361 176.214 208.504L174.523 208.918C165.790 211.800 156.106 211.800 136.739 211.800L-136.739 211.800C-156.106 211.800 -165.790 211.800 -174.523 208.918L-176.214 208.504C-187.596 204.361 -196.561 195.396 -200.704 184.014L-201.118 182.323C-204.000 173.590 -204.000 163.906 -204.000 144.539L-204.000 78.561C-204.000 59.194 -204.000 49.510 -201.118 40.777L-200.704 39.086C-196.561 27.704 -187.596 18.739 -176.214 14.596L-174.523 14.182C-165.790 11.300 -156.106 11.300 -136.739 11.300Z" },
    { "short card, corners blend to circle", -204.0000f, 11.3f, 408.0f, 97.0f, 44.0f, 44.0f, 0.0f, 1.0f,
      "M155.500 11.300L155.500 11.300C165.476 11.300 173.469 12.940 180.554 16.612L180.881 16.692C188.477 20.608 194.692 26.823 198.608 34.419L198.688 34.746C202.360 41.831 204.000 49.824 204.000 59.800L204.000 59.800C204.000 69.776 202.360 77.769 198.688 84.854L198.608 85.181C194.692 92.777 188.477 98.992 180.881 102.908L180.554 102.988C173.469 106.660 165.476 108.300 155.500 108.300L-155.500 108.300C-165.476 108.300 -173.469 106.660 -180.554 102.988L-180.881 102.908C-188.477 98.992 -194.692 92.777 -198.608 85.181L-198.688 84.854C-202.360 77.769 -204.000 69.776 -204.000 59.800L-204.000 59.800C-204.000 49.824 -202.360 41.831 -198.688 34.746L-198.608 34.419C-194.692 26.823 -188.477 20.608 -180.881 16.692L-180.554 16.612C-173.469 12.940 -165.476 11.300 -155.500 11.300Z" },
    // The six necks are no longer the mockup's in their middle: the waist thins as Apple's does.
    { "neck 0.3", -103.1300f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.3f, 1.0f,
      "M-84.780 11.300H71.52000000000001A18.35 18.35 0 0 1 74.892 11.613C76.049 11.829 77.100 12.333 78.150 12.333C79.200 12.333 80.251 11.829 81.408 11.613A18.35 18.35 0 1 1 81.408 47.687C80.251 47.471 79.200 46.967 78.150 46.967C77.100 46.967 76.049 47.471 74.892 47.687A18.35 18.35 0 0 1 71.520 48.000H-84.78A18.35 18.35 0 0 1 -84.780 11.300Z" },
    { "neck 0.5", -107.5500f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.5f, 1.0f,
      "M-89.200 11.300H67.1A18.35 18.35 0 0 1 72.927 12.250C75.403 13.079 76.777 14.280 78.150 14.280C79.523 14.280 80.897 13.079 83.373 12.250A18.35 18.35 0 1 1 83.373 47.050C80.897 46.221 79.523 45.020 78.150 45.020C76.777 45.020 75.403 46.221 72.927 47.050A18.35 18.35 0 0 1 67.100 48.000H-89.19999999999999A18.35 18.35 0 0 1 -89.200 11.300Z" },
    { "neck 0.65", -110.8650f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.65f, 1.0f,
      "M-92.515 11.300H63.78499999999999A18.35 18.35 0 0 1 71.760 13.124C74.638 14.512 76.394 16.584 78.150 16.584C79.906 16.584 81.662 14.512 84.540 13.124A18.35 18.35 0 1 1 84.540 46.176C81.662 44.788 79.906 42.716 78.150 42.716C76.394 42.716 74.638 44.788 71.760 46.176A18.35 18.35 0 0 1 63.785 48.000H-92.51500000000001A18.35 18.35 0 0 1 -92.515 11.300Z" },
    { "neck 0.75", -113.0750f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.75f, 1.0f,
      "M-94.725 11.300H61.574999999999996A18.35 18.35 0 0 1 71.379 14.139C74.241 15.947 76.195 18.675 78.150 18.675C80.105 18.675 82.059 15.947 84.921 14.139A18.35 18.35 0 1 1 84.921 45.161C82.059 43.353 80.105 40.625 78.150 40.625C76.195 40.625 74.241 43.353 71.379 45.161A18.35 18.35 0 0 1 61.575 48.000H-94.725A18.35 18.35 0 0 1 -94.725 11.300Z" },
    { "neck 0.85", -115.2850f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.85f, 1.0f,
      "M-96.935 11.300H59.365A18.35 18.35 0 0 1 72.340 16.675C74.394 18.729 76.272 21.456 78.150 21.456C80.028 21.456 81.906 18.729 83.960 16.675A18.35 18.35 0 1 1 83.960 42.625C81.906 40.571 80.028 37.844 78.150 37.844C76.272 37.844 74.394 40.571 72.340 42.625A18.35 18.35 0 0 1 59.365 48.000H-96.935A18.35 18.35 0 0 1 -96.935 11.300Z" },
    { "neck 0.92", -116.8320f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 0.92f, 1.0f,
      "M-98.482 11.300H57.818000000000005A18.35 18.35 0 0 1 70.793 16.675C73.394 19.276 75.772 24.153 78.150 24.153C80.528 24.153 82.906 19.276 85.507 16.675A18.35 18.35 0 1 1 85.507 42.625C82.906 40.024 80.528 35.147 78.150 35.147C75.772 35.147 73.394 40.024 70.793 42.625A18.35 18.35 0 0 1 57.818 48.000H-98.482A18.35 18.35 0 0 1 -98.482 11.300Z" },
    { "apart", -118.6000f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 1.0f, 1.0f,
      "M56.050 11.300L56.050 11.300C59.271 11.300 62.435 12.148 65.225 13.758L65.225 13.758C68.015 15.369 70.331 17.685 71.942 20.475L71.942 20.475C73.552 23.265 74.400 26.429 74.400 29.650L74.400 29.650C74.400 32.871 73.552 36.035 71.942 38.825L71.942 38.825C70.331 41.615 68.015 43.931 65.225 45.542L65.225 45.542C62.435 47.152 59.271 48.000 56.050 48.000L-100.250 48.000C-103.471 48.000 -106.635 47.152 -109.425 45.542L-109.425 45.542C-112.215 43.931 -114.531 41.615 -116.142 38.825L-116.142 38.825C-117.752 36.035 -118.600 32.871 -118.600 29.650L-118.600 29.650C-118.600 26.429 -117.752 23.265 -116.142 20.475L-116.142 20.475C-114.531 17.685 -112.215 15.369 -109.425 13.758L-109.425 13.758C-106.635 12.148 -103.471 11.300 -100.250 11.300ZM81.900 29.650A18.35 18.35 0 1 1 118.600 29.650A18.35 18.35 0 1 1 81.900 29.650Z" },
    { "just snapped, stretched", -118.6000f, 11.3f, 193.0f, 36.7f, 18.35f, 18.35f, 1.0f, 1.13f,
      "M56.050 11.300L56.050 11.300C59.271 11.300 62.435 12.148 65.225 13.758L65.225 13.758C68.015 15.369 70.331 17.685 71.942 20.475L71.942 20.475C73.552 23.265 74.400 26.429 74.400 29.650L74.400 29.650C74.400 32.871 73.552 36.035 71.942 38.825L71.942 38.825C70.331 41.615 68.015 43.931 65.225 45.542L65.225 45.542C62.435 47.152 59.271 48.000 56.050 48.000L-100.250 48.000C-103.471 48.000 -106.635 47.152 -109.425 45.542L-109.425 45.542C-112.215 43.931 -114.531 41.615 -116.142 38.825L-116.142 38.825C-117.752 36.035 -118.600 32.871 -118.600 29.650L-118.600 29.650C-118.600 26.429 -117.752 23.265 -116.142 20.475L-116.142 20.475C-114.531 17.685 -112.215 15.369 -109.425 13.758L-109.425 13.758C-106.635 12.148 -103.471 11.300 -100.250 11.300ZM79.514 29.650A20.7355 18.35 0 1 1 120.986 29.650A20.7355 18.35 0 1 1 79.514 29.650Z" },
    { "growing, circle shrinking", -140.0000f, 11.3f, 260.0f, 52.0f, 25.0f, 25.0f, 0.4f, 1.0f,
      "M94.000 11.300L94.000 11.300C98.889 11.300 103.290 12.368 107.179 14.520L107.251 14.538C111.253 16.744 114.556 20.047 116.762 24.049L116.780 24.121C118.932 28.010 120.000 32.411 120.000 37.300L120.000 37.300C120.000 42.189 118.932 46.590 116.780 50.479L116.762 50.551C114.556 54.553 111.253 57.856 107.251 60.062L107.179 60.080C103.290 62.232 98.889 63.300 94.000 63.300L-114.000 63.300C-118.889 63.300 -123.290 62.232 -127.179 60.080L-127.251 60.062C-131.253 57.856 -134.556 54.553 -136.762 50.551L-136.780 50.479C-138.932 46.590 -140.000 42.189 -140.000 37.300L-140.000 37.300C-140.000 32.411 -138.932 28.010 -136.780 24.121L-136.762 24.049C-134.556 20.047 -131.253 16.744 -127.251 14.538L-127.179 14.520C-123.290 12.368 -118.889 11.300 -114.000 11.300ZM110.339 29.650A8.991500000000002 8.991500000000002 0 1 1 128.322 29.650A8.991500000000002 8.991500000000002 0 1 1 110.339 29.650Z" },
};
// slim left, slim right, strip left, strip right
static const char* kSparks[] = {
    "M0.000 12.200L-78.150 12.200C-81.213 12.200 -84.222 13.006 -86.875 14.538L-86.875 14.538C-89.528 16.069 -91.731 18.272 -93.262 20.925L-93.262 20.925C-94.794 23.578 -95.600 26.587 -95.600 29.650",
    "M0.000 12.200L78.150 12.200C81.213 12.200 84.222 13.006 86.875 14.538L86.875 14.538C89.528 16.069 91.731 18.272 93.262 20.925L93.262 20.925C94.794 23.578 95.600 26.587 95.600 29.650",
    "M0.000 0.900L-59.100 0.900C-59.100 0.900 -59.100 0.900 -59.100 0.900L-59.100 0.900C-59.100 0.900 -59.100 0.900 -59.100 0.900L-59.100 0.900C-59.100 0.900 -59.100 0.900 -59.100 0.900",
    "M0.000 0.900L59.100 0.900C59.100 0.900 59.100 0.900 59.100 0.900L59.100 0.900C59.100 0.900 59.100 0.900 59.100 0.900L59.100 0.900C59.100 0.900 59.100 0.900 59.100 0.900",
};

static shape::Path parse(const char* s) {
    shape::Path path;
    float x = 0, y = 0;
    while (*s) {
        char op = *s++;
        shape::Seg seg{ op, {} };
        auto num = [&] { char* end; float v = std::strtof(s, &end); s = end; return v; };
        if (op == 'M' || op == 'L') { seg.v[0] = x = num(); seg.v[1] = y = num(); }
        else if (op == 'H') { seg.op = 'L'; seg.v[0] = x = num(); seg.v[1] = y; }
        else if (op == 'C') { for (int i = 0; i < 6; i++) seg.v[i] = num(); x = seg.v[4]; y = seg.v[5]; }
        else if (op == 'A') {
            seg.v[0] = num(); seg.v[1] = num(); num(); seg.v[2] = num(); seg.v[3] = num();
            seg.v[4] = x = num(); seg.v[5] = y = num();
        }
        path.push_back(seg);
        while (*s == ' ') s++;
    }
    return path;
}

static int failures = 0;
static void same(const char* name, const shape::Path& got, const shape::Path& want) {
    if (got.size() != want.size()) { printf("FAIL %s: %zu segments, mockup has %zu\n", name, got.size(), want.size()); failures++; return; }
    for (size_t i = 0; i < got.size(); i++) {
        bool ok = got[i].op == want[i].op;
        for (int k = 0; k < 6 && ok; k++) ok = std::fabs(got[i].v[k] - want[i].v[k]) <= 0.01f;
        if (!ok) {
            printf("FAIL %s: segment %zu is %c %.3f %.3f %.3f %.3f %.3f %.3f, mockup has %c %.3f %.3f %.3f %.3f %.3f %.3f\n", name, i,
                got[i].op, got[i].v[0], got[i].v[1], got[i].v[2], got[i].v[3], got[i].v[4], got[i].v[5],
                want[i].op, want[i].v[0], want[i].v[1], want[i].v[2], want[i].v[3], want[i].v[4], want[i].v[5]);
            failures++; return;
        }
    }
}

static Frame shapeFrame(const OutlineCase& c) {
    Frame f;
    f.left = c.left; f.top = c.top; f.w = c.w; f.h = c.h; f.rTop = c.rTop; f.rBottom = c.rBottom; f.split = c.split; f.stretch = c.stretch;
    return f;
}

static int mouse();   // the second half of --check, further down
static int signs();   // and --signs
static bool centreOnScreen();   // and the end of it

static int check() {
    for (const auto& c : kOutlines) same(c.name, shape::outline(shapeFrame(c)), parse(c.path));
    const OutlineCase* base[] = { &kOutlines[1], &kOutlines[0] };
    for (int i = 0; i < 4; i++) same(i < 2 ? "spark on the slim pill" : "spark on the strip", shape::sparkHalf(shapeFrame(*base[i / 2]), i % 2 ? 1 : -1), parse(kSparks[i]));
    int cases = (int)std::size(kOutlines) + 4;
    printf("outline check: %d of %d cases match the mockup\n", cases - failures, cases);
    const int hands = mouse(), buttons = signs();
    const bool centred = centreOnScreen();
    return hands || buttons || !centred || failures;
}

// ---------- the frames: the mockup's own values, frozen at each state ----------
struct Shot {
    const char* name;
    Look look;
    Front front;
    float left, top, w, h, rTop, rBottom, p, lm, ly, split, stretch, ci;
    float layers[12];   // opacity and blur of: large music, large Claude, slim music, slim Claude, slim none, shared
};
static const Shot kShots[] = {
    { "strip", Look::Strip, Front::None, -60.0000f, 0.0000f, 120.0000f, 4.0000f, 0.0000f, 4.0000f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "nothing", Look::Slim, Front::None, -62.5000f, 11.3000f, 125.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "slim-wave", Look::Slim, Front::Music, -96.5000f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "slim-lyrics", Look::Slim, Front::Music, -210.0000f, 11.3000f, 420.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 1.0000f, 1.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "large-wave", Look::Large, Front::Music, -204.0000f, 11.3000f, 408.0000f, 200.5000f, 44.0000f, 44.0000f,
      1.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "large-lyrics", Look::Large, Front::Music, -204.0000f, 11.3000f, 408.0000f, 250.5000f, 44.0000f, 44.0000f,
      1.0000f, 1.0000f, 1.0000f, 0.0000f, 1.0000f, 0.0000f, { 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "large-long", Look::Large, Front::Music, -204.0000f, 11.3000f, 408.0000f, 200.5000f, 44.0000f, 44.0000f,
      1.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "large-paused", Look::Large, Front::Music, -204.0000f, 11.3000f, 408.0000f, 200.5000f, 44.0000f, 44.0000f,
      1.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "claude-needs", Look::Slim, Front::Claude, -120.0000f, 11.3000f, 240.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "claude-done", Look::Slim, Front::Claude, -115.0000f, 11.3000f, 230.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "claude-working", Look::Slim, Front::Claude, -115.0000f, 11.3000f, 230.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "claude-large-needs", Look::Large, Front::Claude, -204.0000f, 11.3000f, 408.0000f, 222.0000f, 44.0000f, 44.0000f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "claude-large-done", Look::Large, Front::Claude, -204.0000f, 11.3000f, 408.0000f, 157.0000f, 44.0000f, 44.0000f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "claude-large-working", Look::Large, Front::Claude, -204.0000f, 11.3000f, 408.0000f, 157.0000f, 44.0000f, 44.0000f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "circle", Look::Slim, Front::Music, -118.6000f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "circle-swapped", Look::Slim, Front::Claude, -137.1000f, 11.3000f, 230.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 1.0000f, 1.0000f, 1.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 6.0000f } },
    { "slim-dark", Look::Slim, Front::Music, -96.5000f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-1", Look::Slim, Front::Music, -100.7179f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.1909f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-2", Look::Slim, Front::Music, -106.0180f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.4307f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-3", Look::Slim, Front::Music, -110.5715f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.6367f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-4", Look::Slim, Front::Music, -114.2135f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.8015f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-5", Look::Slim, Front::Music, -116.9848f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 0.9269f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "neck-6", Look::Slim, Front::Music, -118.9641f, 11.3000f, 193.0000f, 36.7000f, 18.3500f, 18.3500f,
      0.0000f, 0.0000f, 0.0000f, 1.0165f, 1.1229f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "open-100", Look::Large, Front::Music, -138.0470f, 11.3000f, 276.0939f, 100.0060f, 28.2633f, 28.2633f,
      0.3865f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "open-230", Look::Large, Front::Music, -191.4995f, 11.3000f, 382.9991f, 181.4528f, 41.0173f, 41.0173f,
      0.8837f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.3430f, 7.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
    { "open-300", Look::Large, Front::Music, -202.5838f, 11.3000f, 405.1675f, 198.3420f, 43.6621f, 43.6621f,
      0.9868f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f, { 0.8300f, 2.1000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1.0000f, 0.0000f } },
};

// ---------- the invented songs and sessions come from src/demo.cpp ----------
static void colour(float (&to)[3], uint32_t c) { to[0] = (c >> 16 & 255) / 255.f; to[1] = (c >> 8 & 255) / 255.f; to[2] = (c & 255) / 255.f; }

struct Scene { Frame f; Content c; };

static Scene scene(const Shot& s) {
    Scene out;
    Frame& f = out.f;
    Content& c = out.c;
    const std::string name = s.name;
    const bool longTitle = name == "large-long", paused = name == "large-paused";
    f.look = s.look; f.front = s.front;
    f.left = s.left; f.top = s.top; f.w = s.w; f.h = s.h; f.rTop = s.rTop; f.rBottom = s.rBottom;
    f.p = s.p; f.lm = s.lm; f.ly = s.ly; f.split = s.split; f.stretch = s.stretch; f.circleCover = s.ci;
    Layer* layers[] = { &f.largeMusic, &f.largeClaude, &f.slimMusic, &f.slimClaude, &f.slimNone, &f.shared };
    for (int i = 0; i < 6; i++) *layers[i] = { s.layers[2 * i], s.layers[2 * i + 1] };
    f.music = paused ? Music::Paused : Music::Playing;
    f.hasLyrics = true;
    f.extras = { false, true, Repeat::Off, true, Saved::No, true };
    f.lyrics = name.find("lyrics") != std::string::npos;
    f.paused = paused ? 1.f : 0.f;
    f.amp = 1 - f.paused;
    const float outline[6] = { .63f, .38f, .81f, .58f, .47f, .16f };
    for (int i = 0; i < 6; i++) f.bars[i] = outline[i];
    f.pos = longTitle ? 41 : 177;
    const Song& song = kSongs[longTitle ? 2 : 0];
    f.dur = song.dur;
    f.now = 1000;

    c.title = song.title;
    c.artist = song.artist;
    c.line = kWords[2];
    c.nextLine = kWords[3];
    colour(c.waveTop, song.waveTop);
    colour(c.waveFoot, song.waveFoot);
    const ClaudeState state = name.find("done") != std::string::npos ? ClaudeState::Done
        : name.find("working") != std::string::npos || name == "circle-swapped" ? ClaudeState::Working : ClaudeState::Needs;
    c.sessions = {
        { "a", kProjects[0], kAsk, state, 990 },
        { "b", kProjects[1], L"", ClaudeState::Working, f.now - 252 },
        { "c", kProjects[2], L"", ClaudeState::Done, f.now - 48 },
    };
    return out;
}

// ---------- cases the mockup does not have: looked at by eye ----------
struct Extra { const char* name; const char* base; void (*change)(Frame&, Content&); };
static const Extra kExtras[] = {
    // 200 characters with Japanese, Arabic and emoji, and lyrics in both scripts
    { "hard-title", "large-lyrics", [](Frame&, Content& c) {
        c.title.clear();
        while (c.title.size() < 200) c.title += L"Tide \U0001F30A \u591c\u306e\u6e2f \u0644\u064a\u0644\u0629 \U0001F319 ";
        c.artist = L"\u6f6e\u98a8 \u00b7 \u0627\u0644\u0645\u064a\u0646\u0627\u0621 \U0001F3B6";
        c.line = L"Ag \u541b\u306e\u540d\u524d\u3092\u6f6e\u98a8\u306b\u6b8b\u3057\u305f";
        c.nextLine = L"Ag \u0627\u062d\u062a\u0641\u0638\u062a \u0628\u0627\u0633\u0645\u0643 \U0001F30A"; } },
    // a 2000-character question, a name too long for the card and four other sessions
    { "hard-ask", "claude-large-needs", [](Frame&, Content& c) {
        std::wstring q;
        while (q.size() < 2000) q += L"Shall I rewrite the importer so that it streams the file? ";
        c.sessions[0].ask = q;
        c.sessions[0].project = L"a-project-with-a-name-far-too-long-for-any-pill-or-card-to-hold";
        c.sessions.push_back({ "d", L"quiet-harbour-with-another-very-long-name-that-has-to-be-cut", L"", ClaudeState::Needs, 0 });
        c.sessions.push_back({ "e", L"tools", L"", ClaudeState::Done, 400 }); } },
    { "hard-pill", "claude-needs", [](Frame&, Content& c) { c.sessions[0].project = L"a-project-with-a-name-far-too-long-for-any-pill-or-card-to-hold"; } },
    { "marquee", "large-long", [](Frame& f, Content&) { f.marquee = 4.8f; } },
    { "spark", "slim-wave", [](Frame& f, Content&) { f.spark = .3f; } },
    { "pressed", "large-wave", [](Frame& f, Content&) { f.pressed = Control::Next; } },
};
static const Shot& shotNamed(const char* name) {
    for (const Shot& s : kShots)
        if (!strcmp(s.name, name)) return s;
    abort();
}

// ---------- screen ----------
static void pump(DWORD ms, UINT thrownAway = 0) {
    const ULONGLONG end = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            if (!thrownAway || msg.message != thrownAway) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        DwmFlush();
    } while (GetTickCount64() < end);
}

// Our own sheet under the island, so that a picture or a hit test never involves the owner's screen.
static HWND backdropWindow(const RECT& r) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"IslandBackdrop";
    RegisterClassW(&wc);
    const HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"backdrop", WS_POPUP,
        r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return h;
}
static void paintBackdrop(HWND h, COLORREF c) {
    SetClassLongPtrW(h, GCLP_HBRBACKGROUND, (LONG_PTR)CreateSolidBrush(c));
    InvalidateRect(h, nullptr, TRUE);
    UpdateWindow(h);
}
// Nothing but our own windows may sit above the backdrop where we look.
static bool onlyOurs(HWND backdrop, const RECT& area) {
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
static bool isAbove(HWND a, HWND b) {   // in the z-order
    for (HWND h = GetWindow(b, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV))
        if (h == a) return true;
    return false;
}
// The real mouse is never moved: for one case the island's own GetCursorPos is answered from here.
static POINT cursorAt;
static BOOL WINAPI cursorStub(LPPOINT p) { *p = cursorAt; return TRUE; }
// Points this program's import of a function somewhere else and returns where it pointed before.
static void* redirect(const char* function, void* to) {
    BYTE* const base = (BYTE*)GetModuleHandleW(nullptr);
    const auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto* dll = (const IMAGE_IMPORT_DESCRIPTOR*)(base + imports); dll->Name; dll++) {
        auto* name = (const IMAGE_THUNK_DATA*)(base + dll->OriginalFirstThunk);
        for (auto* slot = (IMAGE_THUNK_DATA*)(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) || strcmp(((const IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData))->Name, function)) continue;
            void* const before = (void*)slot->u1.Function;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = (ULONGLONG)to;
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            return before;
        }
    }
    abort();
}
// What the screen shows there, rows from the top, 0xffRRGGBB.
static std::vector<uint32_t> grab(const RECT& area) {
    const int w = area.right - area.left, h = area.bottom - area.top;
    const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    uint32_t* px = nullptr;
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, (void**)&px, nullptr, 0);
    const HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, w, h, screen, area.left, area.top, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    for (int i = 0; i < w * h; i++) px[i] |= 0xff000000;
    std::vector<uint32_t> out(px, px + w * h);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return out;
}
static bool save(const std::wstring& path, const RECT& area) {
    const int w = area.right - area.left, h = area.bottom - area.top;
    std::vector<uint32_t> px = grab(area);
    com_ptr<IWICImagingFactory> wic;
    com_ptr<IWICStream> stream;
    com_ptr<IWICBitmapEncoder> encoder;
    com_ptr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    winrt::check_hresult(wic->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->SetSize(w, h));
    winrt::check_hresult(frame->SetPixelFormat(&format));
    winrt::check_hresult(frame->WritePixels(h, w * 4, w * h * 4, (BYTE*)px.data()));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
    return true;
}

// The island on screen with nothing deciding about it.
struct Stage {
    RECT area;
    HWND backdrop;
    Window window;
    Renderer renderer{ window.picture(), window.pxPerDip() };
    unsigned version = 0;

    static RECT top(int width, int height) {
        const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
        return { middle - width / 2, 0, middle + width / 2, height };
    }
    Stage(HWND back, const RECT& r, Events events = {}, float size = 1) : area(r), backdrop(back), window(std::move(events), size) {}
    void show(Scene& s) {
        const auto px = art(kSongs[s.c.title.size() > 20 ? 2 : 0]);
        s.c.cover = renderer.cover(px.data(), 192, 192);
        s.c.version = ++version;
        window.update(s.f);
        renderer.draw(s.f, s.c);
    }
};

// The large card's shadow over white against the mockup's box-shadow "0 4px 24px 1px rgba(0,0,0,.42)" (its box is 1px
// inside the shape, so both edges are the same). Outside a straight edge CSS darkens by .42 of a Gaussian's tail whose
// sigma is half the blur radius, 12. And the picture window must not cut it: white again, or all but, at its edge.
static bool shadowLikeTheMockup(const char* name, const Frame& f, const Stage& stage) {
    const std::vector<uint32_t> px = grab(stage.area);
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    const double s = stage.window.pxPerDip(), edge = middle + f.left * s, foot = (f.top + f.h) * s;
    const int mid = (int)((f.top + f.h / 2) * s);
    auto grey = [&](int x, int y) { return (int)(px[(size_t)(y - stage.area.top) * (stage.area.right - stage.area.left) + x - stage.area.left] & 255); };
    auto css = [](double d) { return 255 * (1 - .42 * .5 * std::erfc(d / (12 * std::sqrt(2.)))); };
    double worst = 0;
    for (int out : { 4, 10, 17, 24 }) {   // pixels outside the card: beside it, and under it (4 DIP of offset)
        const int x = (int)std::floor(edge) - out, y = (int)std::floor(foot) + out;
        worst = std::max({ worst, std::fabs(grey(x, mid) - css((edge - x - .5) / s)), std::fabs(grey(middle, y) - css((y + .5 - foot) / s - 4)) });
    }
    RECT r;
    GetWindowRect(stage.window.picture(), &r);
    int atEdge = std::min(grey(r.left, mid), grey(r.right - 1, mid));
    if (r.bottom <= stage.area.bottom) atEdge = std::min(atEdge, grey(middle, r.bottom - 1));
    const bool ok = worst <= 4 && atEdge >= 253;
    printf("%-22s shadow: at most %.1f of 255 from the mockup's, %d at the window's edge: %s\n", name, worst, atEdge, ok ? "ok" : "FAIL");
    return ok;
}

// ---------- the spark: one light, measured on the screen and in memory ----------
static float soft(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }

// What is wanted on the line `behind` DIP behind the head, where the way is `way` DIP long. The line's head is soft over 6
// DIP and full white behind it; the glow's over 18, from 6 ahead. Both then fall in one curve, level at both ends, to
// nothing at .65 of the way further back.
static float wanted(float behind, float way) {
    const float fall = 1 - soft((behind - 6) / (.65f * way));
    const float line = soft(behind / 6) * fall, glow = shape::kSpark.glow * soft((behind + 6) / 18) * fall;
    return line + glow * (1 - line);
}

// And on top of that, by the place alone, so that it melts away into the sides: all there up to 55 of the way's 100, then
// one smooth fall, level at both ends, to nothing at its end. `at` is the share of the way.
static float sides(float at) {
    const float t = std::clamp((at - .55f) / .45f, 0.f, 1.f);
    return (1 - t) * (1 - t) * (1 - t) * (1 + 3 * t);
}

// The light along one half of the line, one value for each device pixel on the way: the column (where the line runs
// more across than down) or row that it crosses there, as a share of white. off 0: the pixel the line's middle is in;
// else between the pixels, `off` px to a side of the line, where only the glow is.
// pos: DIP along the edge from the middle. `half` is in the picture's pixels.
struct Sample { float pos, light; };
static std::vector<Sample> along(ID2D1Geometry* half, const std::vector<uint32_t>& lit, const std::vector<uint32_t>& base, int width, int height,
    float s, float off = 0) {
    std::vector<Sample> out;
    float total = 0;
    winrt::check_hresult(half->ComputeLength(nullptr, .001f, &total));
    auto added = [&](int x, int y) {   // white light on what was there
        if (x < 0 || y < 0 || x >= width || y >= height) return 0.f;
        const int under = base[(size_t)y * width + x] & 255, over = lit[(size_t)y * width + x] & 255;
        return under < 200 ? (over - under) / (255.f - under) : 0.f;
    };
    int was = INT_MAX;
    for (float l = 0; l < total - 2; l += .25f) {
        D2D1_POINT_2F p, t;
        winrt::check_hresult(half->ComputePointAtLength(l, nullptr, .001f, &p, &t));
        const bool flat = std::fabs(t.x) >= std::fabs(t.y);
        const float on = flat ? p.x : p.y, step = flat ? t.x : t.y;
        const int at = (int)std::floor(on), key = flat ? at : -1 - at;
        if (key == was) continue;
        was = key;
        const float pos = l + (at + .5f - on) / step;   // where the middle of that column or row lies
        if (pos < 0) continue;
        D2D1_POINT_2F there, way;                       // and which way the line runs there
        winrt::check_hresult(half->ComputePointAtLength(pos, nullptr, .001f, &there, &way));
        float light, where = pos;
        if (!off) {
            const int x = flat ? at : (int)std::floor(there.x), y = flat ? (int)std::floor(there.y) : at;
            light = added(x, y);
            where += (x + .5f - there.x) * way.x + (y + .5f - there.y) * way.y;   // that pixel's own place along the line
        } else {
            const float x = there.x - way.y * off - .5f, y = there.y + way.x * off - .5f;
            const int ix = (int)std::floor(x), iy = (int)std::floor(y);
            const float fx = x - ix, fy = y - iy;
            light = (added(ix, iy) * (1 - fx) + added(ix + 1, iy) * fx) * (1 - fy) + (added(ix, iy + 1) * (1 - fx) + added(ix + 1, iy + 1) * fx) * fy;
        }
        out.push_back({ where / s, light });
    }
    return out;
}

static void sparkHalves(ID2D1Factory* d2f, const Frame& f, float s, float x, float y, com_ptr<ID2D1TransformedGeometry> (&half)[2]) {
    for (int side = 0; side < 2; side++) {
        const auto g = shape::geometry(d2f, shape::sparkHalf(f, side ? 1 : -1));
        winrt::check_hresult(d2f->CreateTransformedGeometry(g.get(), D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(x, y), half[side].put()));
    }
}

static const float kMoments[] = { .03f, .07f, .12f, .18f, .24f, .31f, .38f, .45f, .52f, .6f, .62f, .68f, .76f, .84f };   // .62: the head at the sides

// Along the edge: from one device pixel to the next the light changes by at most .04 more than the wanted curve does,
// and that difference bends by no more either; it is never far from the curve; where the sides do not fade it yet it
// only falls behind the head; the last 6 px of the way are below 4 % of white; and the two halves agree in the middle.
struct Measured { float jump = 0, bend = 0, off = 0, rises = 0, ends = 0, seam = 0; };
// One moment into `m`. lit and base: width x height device px, the island's axis and the screen's top at (x, y) in them.
static void measure(Measured& m, ID2D1Factory* d2f, const Frame& f, float s, float x, float y, float t, const std::vector<uint32_t>& lit,
    const std::vector<uint32_t>& base, int width, int height) {
    com_ptr<ID2D1TransformedGeometry> half[2];
    sparkHalves(d2f, f, s, x, y, half);
    float way[2] = {};
    for (int side = 0; side < 2; side++) {
        winrt::check_hresult(half[side]->ComputeLength(nullptr, .001f, &way[side]));
        way[side] /= s;
    }
    const float mean = (way[0] + way[1]) / 2;   // one head for both halves, which differ beside the circle
    const float opacity = std::min(t / .1f, 1.f) * std::min((.9f - t) / .3f, 1.f);
    const float head = (1 - std::pow(1 - t / .9f, 1.6f)) * 1.18f;
    float middle[2] = {};
    for (int side = 0; side < 2; side++) {
        const std::vector<Sample> v = along(half[side].get(), lit, base, width, height, s);
        middle[side] = v.empty() ? 0 : v[0].light;
        float before = 0, miss = 0, missBefore = 0;
        for (size_t i = 0; i < v.size(); i++) {
            const float at = v[i].pos / way[side], behind = (head - at) * mean;
            const float want = opacity * wanted(behind, mean) * sides(at);
            const float now = v[i].light - want;
            m.off = std::max(m.off, std::fabs(now));
            if (way[side] - v[i].pos <= 6) m.ends = std::max(m.ends, v[i].light);
            if (i) {
                m.jump = std::max(m.jump, std::fabs(v[i].light - v[i - 1].light) - std::fabs(want - before));
                if (behind >= 6 && at <= .55f) m.rises = std::max(m.rises, v[i - 1].light - v[i].light);
            }
            if (i > 1) m.bend = std::max(m.bend, std::fabs(now - 2 * miss + missBefore));
            missBefore = miss, miss = now, before = want;
        }
    }
    m.seam = std::max(m.seam, std::fabs(middle[0] - middle[1]));
}

static bool judged(const Measured& m, float s, const char* look, bool also, const std::string& verdict) {
    const bool ok = also && m.jump <= .04f && m.bend <= .04f && m.off <= .08f && m.rises <= .02f && m.ends < .04f && m.seam <= .04f;
    printf("%-4s spark %3.0f %% %-11s steps %4.1f %% over the curve's, bends %4.1f, off it %4.1f, against the fall %3.1f, "
        "at the ends %4.1f, halves apart %3.1f, %s\n", ok ? "ok" : "FAIL", s * 100, look, m.jump * 100, m.bend * 100, m.off * 100,
        m.rises * 100, m.ends * 100, m.seam * 100, verdict.c_str());
    return ok;
}

// Every look at 100, 125 and 150 %, in 14 moments of the 0.9 s, on the screen: the measures above; on the line the glow
// is seen below it; and without the spark the picture is to the pixel what it was.
static bool sparkCheck() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HWND theirs = FindWindowW(L"CarmonaIsland", nullptr);
    if (theirs && IsWindowVisible(theirs)) {
        printf("spark check: an island is on the screen already: not testing over it, try again\n");
        return false;
    }
    const RECT area = Stage::top(700, 340);
    const int width = area.right - area.left, height = area.bottom - area.top;
    const HWND backdrop = backdropWindow(area);   // first, so that the island lands above it
    paintBackdrop(backdrop, RGB(0, 0, 0));
    Stage stage(backdrop, area, {}, 1.5f / (GetDpiForSystem() / 96.f));   // windows big enough for every scale below
    com_ptr<ID2D1Factory> d2f;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2f.put_void()));
    bool all = true;
    for (float s : { 1.f, 1.25f, 1.5f }) {
        stage.renderer.redraw(s);
        for (const char* look : { "strip", "slim-wave", "circle", "slim-lyrics", "large-wave" }) {
            Scene sc = scene(shotNamed(look));
            stage.show(sc);
            pump(300);
            if (!onlyOurs(backdrop, area)) return false;
            const std::vector<uint32_t> base = grab(area);
            const bool line = sc.f.look == Look::Strip;
            Measured m;
            float below = 0;   // 3 DIP under the 4 px line, outside its shape: only the glow gets there
            for (float t : kMoments) {
                sc.f.spark = t;
                stage.window.update(sc.f);   // as the program does before each frame
                stage.renderer.draw(sc.f, sc.c);
                pump(50);
                const std::vector<uint32_t> lit = grab(area);
                measure(m, d2f.get(), sc.f, s, width / 2.f, 0, t, lit, base, width, height);
                below = std::max(below, (lit[(size_t)(7 * s) * width + width / 2 + (int)(10 * s)] & 255) / 255.f);
            }
            sc.f.spark = 9;
            stage.window.update(sc.f);
            stage.renderer.draw(sc.f, sc.c);
            pump(100);
            const bool clean = grab(area) == base;
            if (!onlyOurs(backdrop, area)) return false;   // something came over us meanwhile: the numbers say nothing
            const std::string under = line ? ", " + std::to_string((int)std::lround(below * 100)) + " % below the line" : "";
            all = judged(m, s, look, clean && (!line || below > .04f), (clean ? "no trace" : "LEFT A TRACE") + under) && all;
        }
    }
    return all;
}

// The same measures on the light itself, without a window, and what needs no island around it: 6 DIP to each side of the
// line the glow is there and has no step (none over .15 of its own level), and where the light ends it is nearly nothing.
// Both limits follow the strength.
static bool sparkLights(ID2D1Factory* d2f) {
    bool all = true;
    for (float s : { 1.f, 1.25f, 1.5f })
        for (const char* look : { "strip", "slim-wave", "circle", "slim-lyrics", "large-wave" }) {
            const Frame f = scene(shotNamed(look)).f;
            const shape::Light light = shape::sparkLight(f, s);
            const int width = light.width, height = light.height;
            const std::vector<uint32_t> none((size_t)width * height);
            Measured m;
            float seen = 0, step = 0, rim = 0;
            for (float t : kMoments) {
                const std::vector<uint32_t> lit = shape::sparkPicture(light, t);
                measure(m, d2f, f, s, (float)-light.left, (float)-light.top, t, lit, none, width, height);
                com_ptr<ID2D1TransformedGeometry> half[2];
                sparkHalves(d2f, f, s, (float)-light.left, (float)-light.top, half);
                for (int side = 0; side < 4; side++) {
                    const std::vector<Sample> v = along(half[side & 1].get(), lit, none, width, height, s, (side < 2 ? 6 : -6) * s);
                    for (size_t i = 0; i < v.size(); i++) {
                        seen = std::max(seen, v[i].light);
                        if (i) step = std::max(step, std::fabs(v[i].light - v[i - 1].light));
                    }
                }
                auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= width || y >= height ? 0u : lit[(size_t)y * width + x] & 255; };
                for (int y = 0; y < height; y++)
                    for (int x = 0; x < width; x++)
                        if (!at(x - 1, y) || !at(x + 1, y) || !at(x, y - 1) || !at(x, y + 1)) rim = std::max(rim, at(x, y) / 255.f);
            }
            char verdict[120];
            snprintf(verdict, sizeof verdict, "glow %4.1f %%, its steps %3.1f, at its rim %4.1f", seen * 100, step * 100, rim * 100);
            all = judged(m, s, look, seen > .1f * shape::kSpark.glow && step <= .15f * seen && rim <= .035f * shape::kSpark.glow, verdict) && all;
        }
    return all;
}

// The light as it was up to 24d734a, a thin line without a glow: only for the picture's "now".
static std::vector<uint32_t> sparkBefore(const shape::Light& light, float t) {
    const float way = light.way, head = (1 - std::pow(std::max(0.f, 1 - t / .9f), 1.6f)) * 1.18f * way;
    const float opacity = std::min(t / .1f, 1.f) * std::min((.9f - t) / .3f, 1.f);
    std::vector<uint32_t> picture((size_t)light.width * light.height);
    for (const auto& p : light.pixels) {
        const float behind = head - p.along, rise = soft(behind / 6), left = std::max(0.f, 1 - (behind - 6) / (.44f * way));
        picture[p.at] = 0x01010101u * (uint32_t)std::lround(255 * opacity * p.cover * .88f * std::pow(left, 1.35f) * rise * sides(p.along / way));
    }
    return picture;
}

static void savePng(IWICImagingFactory* wic, IWICBitmapSource* bitmap, const wchar_t* path) {
    com_ptr<IWICStream> stream;
    com_ptr<IWICBitmapEncoder> encoder;
    com_ptr<IWICBitmapFrameEncode> frame;
    winrt::check_hresult(wic->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(path, GENERIC_WRITE));
    winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->WriteSource(bitmap, nullptr));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}

// Drawn with Direct2D into memory, no window: the slim pill, the 4 px line and the top of the large card, each over a
// white and over a dark page, at four moments. Three columns: now, new (what the program draws) and stronger.
static void sparkSheet(ID2D1Factory* d2f, const wchar_t* path) {
    constexpr float s = 1.25f;
    const int column = (int)(460 * s), head = (int)(30 * s);
    const struct { const char* look; int high; } rows[] = { { "slim-wave", 70 }, { "strip", 34 }, { "large-wave", 140 } };
    int width = 3 * column, height = head;
    for (const auto& r : rows) height += 8 * (int)(r.high * s);

    com_ptr<IWICImagingFactory> wic;
    com_ptr<IWICBitmap> bitmap;
    com_ptr<ID2D1RenderTarget> dc;
    com_ptr<ID2D1SolidColorBrush> brush;
    com_ptr<IDWriteFactory> dw;
    com_ptr<IDWriteTextFormat> words;
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    winrt::check_hresult(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    winrt::check_hresult(d2f->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), dc.put()));
    winrt::check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(0), brush.put()));
    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.put())));
    winrt::check_hresult(dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 14, L"en", words.put()));
    dc->SetDpi(96, 96);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    auto ink = [&](uint32_t colour) { brush->SetColor(D2D1::ColorF(colour)); return brush.get(); };
    auto write = [&](const std::wstring& text, float x, float y, uint32_t colour) {
        dc->DrawText(text.c_str(), (UINT32)text.size(), words.get(), D2D1::RectF(x, y, x + 260, y + 20), ink(colour));
    };

    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0x808080));
    const wchar_t* captions[] = { L"now", L"new", L"stronger" };
    for (int c = 0; c < 3; c++) {
        dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation((float)c * column, 0));
        write(captions[c], 210, 5, 0x000000);
    }
    int top = head;
    for (const auto& r : rows) {
        const Scene sc = scene(shotNamed(r.look));
        const Frame& f = sc.f;
        const Song& song = kSongs[0];
        const auto island = shape::geometry(d2f, shape::outline(f));
        const shape::Spark more{ 3, shape::kSpark.reach * 1.5f, shape::kSpark.glow * 1.5f };
        const shape::Light lights[] = { shape::sparkLight(f, s, { 1.2f, 1, 0 }), shape::sparkLight(f, s), shape::sparkLight(f, s, more) };
        for (uint32_t page : { 0xffffffu, 0x202020u })
            for (float t : { .15f, .35f, .55f, .75f }) {
                const int high = (int)(r.high * s);
                for (int c = 0; c < 3; c++) {
                    const float x = (float)(c * column + column / 2), y = (float)top;
                    dc->SetTransform(D2D1::Matrix3x2F::Identity());
                    dc->PushAxisAlignedClip(D2D1::RectF((float)c * column + 1, y, (float)(c + 1) * column - 1, y + high - 1), D2D1_ANTIALIAS_MODE_ALIASED);
                    dc->FillRectangle(D2D1::RectF(x - column / 2, y, x + column / 2, y + high), ink(page));
                    dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(x, y));
                    dc->FillGeometry(island.get(), ink(0x000000));
                    if (f.look == Look::Large) {
                        dc->FillRoundedRectangle({ { f.left + 24, f.top + 24, f.left + 88.7f, f.top + 88.7f }, 12, 12 }, ink(0x2f6f8f));
                        write(song.title, f.left + 106, f.top + 30, 0xffffff);
                        write(song.artist, f.left + 106, f.top + 52, 0x9a9a9a);
                    } else if (f.look == Look::Slim) {
                        dc->FillRoundedRectangle({ { f.left + 9.4f, f.top + 6.65f, f.left + 32.8f, f.top + 30.05f }, 6, 6 }, ink(0x2f6f8f));
                        write(L"a lyric line", f.left + 52, f.top + 8, 0xffffff);
                    }
                    dc->SetTransform(D2D1::Matrix3x2F::Identity());
                    const shape::Light& light = lights[c];
                    const std::vector<uint32_t> lit = c ? shape::sparkPicture(light, t) : sparkBefore(light, t);
                    com_ptr<ID2D1Bitmap> glow;
                    winrt::check_hresult(dc->CreateBitmap({ (UINT32)light.width, (UINT32)light.height }, lit.data(), light.width * 4,
                        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), glow.put()));
                    dc->DrawBitmap(glow.get(), D2D1::RectF(x + light.left, y + light.top, x + light.left + light.width, y + light.top + light.height),
                        1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
                    wchar_t when[16];
                    swprintf_s(when, L"%.2f s", t);
                    dc->SetTransform(D2D1::Matrix3x2F::Translation((float)c * column, y));
                    write(when, 6, high - 24.f, 0x808080);
                    dc->PopAxisAlignedClip();
                }
                top += high;
            }
    }
    winrt::check_hresult(dc->EndDraw());
    savePng(wic.get(), bitmap.get(), path);
}

// render_demo --spark <png>: the checks that need no window, the picture, and what a frame of the spark costs.
static int spark(const wchar_t* path) {
    com_ptr<ID2D1Factory> d2f;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2f.put_void()));
    const bool ok = sparkLights(d2f.get());
    sparkSheet(d2f.get(), path);
    for (const char* look : { "slim-wave", "large-wave" }) {
        const Frame f = scene(shotNamed(look)).f;
        LARGE_INTEGER rate, a, b, c;
        QueryPerformanceFrequency(&rate);
        QueryPerformanceCounter(&a);
        shape::Light light;
        for (int i = 0; i < 20; i++) light = shape::sparkLight(f, 1.5f);
        QueryPerformanceCounter(&b);
        unsigned lit = 0;
        for (int i = 0; i < 200; i++) lit += shape::sparkPicture(light, .004f * i)[light.pixels[0].at];
        QueryPerformanceCounter(&c);
        printf("cost at 150 %%, %-10s: the light once per outline %.2f ms, one frame of it %.2f ms (%d x %d px, %u)\n", look,
            (b.QuadPart - a.QuadPart) * 1000.0 / rate.QuadPart / 20, (c.QuadPart - b.QuadPart) * 1000.0 / rate.QuadPart / 200,
            light.width, light.height, lit & 1);
    }
    return ok ? 0 : 1;
}

// ---------- the second circle: ring, logo and cover in its middle ----------
namespace onCircle {   // from src/render.cpp: what paints them, here into memory
struct Patch { float left, top; int width, height; D2D1_MATRIX_3X2_F place; };
Patch patch(float s, float across, float down, float side, float z);
void ring(ID2D1DeviceContext* dc, uint32_t colour);
void cover(ID2D1DeviceContext* dc, ID2D1Factory* d2f, const std::vector<uint32_t>& bgra, D2D1_SIZE_U size, float at, float side, float radius);
}

// Where the middle of the weight lies, px, of the pixels nearer to (x, y) than `to` and no nearer than `from`.
struct Middle { double x = 0, y = 0; };
template <class W> static Middle middleOf(int width, int height, double x, double y, double from, double to, W weight) {
    double sum = 0, sx = 0, sy = 0;
    for (int j = 0; j < height; j++)
        for (int i = 0; i < width; i++) {
            const double d = std::hypot(i + .5 - x, j + .5 - y), w = d >= from && d < to ? weight(i, j) : 0;
            sum += w, sx += w * (i + .5), sy += w * (j + .5);
        }
    return { sx / sum, sy / sum };
}

// What draw() leaves on width x height clear pixels, premultiplied.
template <class F> static std::vector<uint32_t> inMemory(ID2D1Factory* d2f, IWICImagingFactory* wic, int width, int height, F draw) {
    com_ptr<IWICBitmap> bitmap;
    com_ptr<ID2D1RenderTarget> target;
    winrt::check_hresult(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    winrt::check_hresult(d2f->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
    target->SetDpi(96, 96);
    const auto dc = target.as<ID2D1DeviceContext>();
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0.f));
    draw(dc.get());
    winrt::check_hresult(dc->EndDraw());
    std::vector<uint32_t> px((size_t)width * height);
    winrt::check_hresult(bitmap->CopyPixels(nullptr, width * 4, width * height * 4, (BYTE*)px.data()));
    return px;
}

// The logo painted very large: how far the middle of its ink's box lies from the ring's middle, and how far the middle of
// its weight lies from the box's, both DIP. With the second the box is found from a small picture to a hundredth of a px.
struct Logo { double offX, offY, leanX, leanY; };
static Logo logoInk(ID2D1Factory* d2f, IWICImagingFactory* wic) {
    constexpr float k = 32, mid = shape::kPill / 2 * k;
    const int n = (int)std::ceil(shape::kPill * k);
    const auto px = inMemory(d2f, wic, n, n, [&](ID2D1DeviceContext* dc) {
        dc->SetTransform(D2D1::Matrix3x2F::Scale(k, k));
        onCircle::ring(dc, 0x848484);
    });
    int left = n, top = n, right = 0, bottom = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (px[(size_t)y * n + x] >> 24 >= 128 && std::hypot(x + .5 - mid, y + .5 - mid) < 9.3 * k)
                left = std::min(left, x), top = std::min(top, y), right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
    const Middle weight = middleOf(n, n, mid, mid, 0, 9.3 * k, [&](int x, int y) { return (double)(px[(size_t)y * n + x] >> 24); });
    const double bx = (left + right) / 2., by = (top + bottom) / 2.;
    return { (bx - mid) / k, (by - mid) / k, (weight.x - bx) / k, (weight.y - by) / k };
}

static constexpr float kWidths[] = { 193, 201.3f, 230.4f, 251.7f, 300 };
static Frame circleFrame(float w) {   // the slim pill with its circle apart
    Frame f = scene(shotNamed("circle")).f;
    f.w = w;
    f.left = -(w + shape::kFar) / 2;
    f.split = f.stretch = 1;
    return f;
}

// Ring, logo box and cover from the black circle's middle, px, sideways and up or down: the worst of what was looked at.
struct Off {
    double v[3][2] = {};
    void add(int what, Middle got, Middle want) {
        v[what][0] = std::max(v[what][0], std::fabs(got.x - want.x));
        v[what][1] = std::max(v[what][1], std::fabs(got.y - want.y));
    }
    void add(const Off& o) {
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 2; j++) v[i][j] = std::max(v[i][j], o.v[i][j]);
    }
    bool print(const char* what) const {
        const bool ok = std::max({ v[0][0], v[0][1], v[1][0], v[1][1] }) <= .1 && std::max(v[2][0], v[2][1]) <= .15;
        printf("%-4s %-34s off the circle's middle, sideways / up-down px: ring %.3f / %.3f, logo %.3f / %.3f, cover %.3f / %.3f\n",
            ok ? "ok" : "FAIL", what, v[0][0], v[0][1], v[1][0], v[1][1], v[2][0], v[2][1]);
        return ok;
    }
};

// One circle: its black disc, and the ring with the logo or the cover on it, as pixels of one n x n square.
struct Circle {
    int n, left, top;                    // left, top: of the square, in the stage's px
    std::vector<uint32_t> disc, on[2];   // on: ring and logo; the cover
};
// The pictures as render.cpp has them at rest: its node on a whole pixel and what is left over painted into them.
// before: as up to 20c42fa, the node rounded to a whole pixel and nothing painted in sideways, the cover not up or down either.
static Circle circleAt(ID2D1Factory* d2f, IWICImagingFactory* wic, float s, float w, float z, bool before) {
    const Frame f = circleFrame(w);
    const float x = std::ceil(260 * s) + (f.left + f.w - shape::kPill + shape::kFar) * s, top = f.top * s;
    const float node = before ? std::round(x) : std::floor(x), across = x - node, y = std::floor(top), down = top - y;
    const int room = (int)std::ceil(shape::kPill * s * .05f) + 3, n = (int)std::ceil(shape::kPill * s) + 2 * room;
    const float cornerX = std::floor(x) - room, cornerY = y - room;   // of the square, in the stage's px
    Circle out{ n, (int)cornerX, (int)cornerY };
    const auto outline = shape::geometry(d2f, shape::outline(f));
    out.disc = inMemory(d2f, wic, n, n, [&](ID2D1DeviceContext* dc) {
        com_ptr<ID2D1SolidColorBrush> black;
        winrt::check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(0), black.put()));
        dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(std::ceil(260 * s) - cornerX, -cornerY));
        dc->FillGeometry(outline.get(), black.get());
    });
    const std::vector<uint32_t> flat(64 * 64, 0xffc0c0c0);
    for (int what = 0; what < 2; what++)
        out.on[what] = inMemory(d2f, wic, n, n, [&](ID2D1DeviceContext* dc) {
            onCircle::Patch p = onCircle::patch(s, before ? 0 : across, down, what ? 22 : shape::kPill, z);
            float at = 7.35f;   // the cover's corner in the circle's box
            if (before && what) {   // its surface's corner rounded down, grown rounded, and drawn from (0, 0)
                const float grown = z > 1 ? std::round(-22 * (z - 1) * s / 2) : 0;
                p = { std::floor(7.35f * s) + grown, std::floor(7.35f * s + down) + grown, (int)std::ceil(22 * z * s),
                    (int)std::ceil(22 * z * s), D2D1::Matrix3x2F::Scale(z, z) * D2D1::Matrix3x2F::Scale(s, s) };
                at = 0;
            }
            const float px = node + p.left - cornerX, py = y + p.top - cornerY;
            dc->PushAxisAlignedClip({ px, py, px + p.width, py + p.height }, D2D1_ANTIALIAS_MODE_ALIASED);   // the surface's edges
            dc->SetTransform(*static_cast<D2D1::Matrix3x2F*>(&p.place) * D2D1::Matrix3x2F::Translation(px, py));
            if (what) onCircle::cover(dc, d2f, flat, { 64, 64 }, at, 22, 5.5f);
            else onCircle::ring(dc, 0x848484);
            dc->SetTransform(D2D1::Matrix3x2F::Identity());
            dc->PopAxisAlignedClip();
        });
    return out;
}

// The middles from the pixels. (x, y): about where the circle's middle is; s: px per DIP. weight 0: the black's, 1: ring
// and logo, 2: the cover.
template <class W> static Off judge(int width, int height, double x, double y, float s, float z, const Logo& logo, W weight) {
    const auto middle = [&](int what, Middle about, double from, double to) {
        return middleOf(width, height, about.x, about.y, from * s, to * s, [&](int i, int j) { return weight(what, i, j); });
    };
    const Middle disc = middle(0, { x, y }, 0, 20.35);   // the pill ends 25.85 from there
    // the logo's rays end within 8 DIP of the middle, the ring begins at 10.35: 9.3 between them
    Middle box = middle(1, disc, 0, 9.3 * z);
    box = { box.x - logo.leanX * z * s, box.y - logo.leanY * z * s };
    Off off;
    off.add(0, middle(1, disc, 9.3 * z, 17), disc);
    off.add(1, box, disc);
    off.add(2, middle(2, disc, 0, 17), disc);
    return off;
}

// build/centre.png: the circle with ring and logo and with the cover, before and now, ten times as large.
static void centrePicture(ID2D1Factory* d2f, IWICImagingFactory* wic, const wchar_t* path, const Logo& logo) {
    constexpr float s = 1.25f, w = 193, big = 10;   // the owner's pictures: the narrowest pill at 125 %
    const Circle shown[2] = { circleAt(d2f, wic, s, w, 1, true), circleAt(d2f, wic, s, w, 1, false) };
    const int n = shown[0].n, tile = (int)(n * big), gap = 30, width = 2 * tile + 3 * gap, height = 2 * (tile + gap) + gap;
    com_ptr<IDWriteFactory> dw;
    com_ptr<IDWriteTextFormat> words;
    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.put())));
    winrt::check_hresult(dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 16, L"en", words.put()));
    const auto px = inMemory(d2f, wic, width, height, [&](ID2D1DeviceContext* dc) {
        dc->Clear(D2D1::ColorF(0xffffff));
        com_ptr<ID2D1SolidColorBrush> ink;
        winrt::check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(0), ink.put()));
        for (int now = 0; now < 2; now++)
            for (int what = 0; what < 2; what++) {
                const float x = (float)(gap + now * (tile + gap)), y = (float)(gap + what * (tile + gap));
                for (const std::vector<uint32_t>* layer : { &shown[now].disc, &shown[now].on[what] }) {
                    com_ptr<ID2D1Bitmap> b;
                    winrt::check_hresult(dc->CreateBitmap({ (UINT32)n, (UINT32)n }, layer->data(), n * 4,
                        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), b.put()));
                    dc->DrawBitmap(b.get(), D2D1::RectF(x, y, x + tile, y + tile), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
                }
                const Off off = judge(n, n, n / 2., n / 2., s, 1, logo, [&](int layer, int i, int j) {
                    const std::vector<uint32_t>& v = layer ? shown[now].on[layer - 1] : shown[now].disc;
                    return (double)(v[(size_t)j * n + i] >> 24);
                });
                wchar_t text[120];
                swprintf_s(text, L"%ls, %ls: %.2f px off sideways", now ? L"now" : L"before", what ? L"cover" : L"ring and logo",
                    off.v[what ? 2 : 0][0]);
                dc->DrawText(text, (UINT32)wcslen(text), words.get(), D2D1::RectF(x, y - 24, x + tile, y), ink.get());
            }
    });

    com_ptr<IWICBitmap> bitmap;
    com_ptr<IWICStream> stream;
    com_ptr<IWICBitmapEncoder> encoder;
    com_ptr<IWICBitmapFrameEncode> frame;
    winrt::check_hresult(wic->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, width * 4,
        (UINT)(px.size() * 4), (BYTE*)px.data(), bitmap.put()));
    winrt::check_hresult(wic->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(path, GENERIC_WRITE));
    winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->WriteSource(bitmap.get(), nullptr));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}

// render_demo --centre <png>: every size at every display scale, five widths of the pill, at rest and grown.
static int centre(const wchar_t* path) {
    com_ptr<ID2D1Factory> d2f;
    com_ptr<IWICImagingFactory> wic;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2f.put_void()));
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    const Logo logo = logoInk(d2f.get(), wic.get());
    const bool inked = std::max(std::fabs(logo.offX), std::fabs(logo.offY)) * 1.25 <= .1;
    printf("%-4s logo's ink box off the ring's middle: %.3f, %.3f DIP\n", inked ? "ok" : "FAIL", logo.offX, logo.offY);
    Off all[2];   // before, now
    for (float size : { .8f, .9f, 1.f, 1.1f })
        for (float scale : { 1.f, 1.25f, 1.5f }) {
            const float s = size * scale;
            Off one;
            for (int before = 0; before < 2; before++)
                for (float w : kWidths)
                    for (float z : { 1.f, 1.1f }) {
                        const Circle c = circleAt(d2f.get(), wic.get(), s, w, z, before != 0);
                        const Off off = judge(c.n, c.n, c.n / 2., c.n / 2., s, z, logo, [&](int layer, int i, int j) {
                            const std::vector<uint32_t>& v = layer ? c.on[layer - 1] : c.disc;
                            return (double)(v[(size_t)j * c.n + i] >> 24);
                        });
                        if (!before) one.add(off);
                        all[before ? 0 : 1].add(off);
                    }
            char what[40];
            snprintf(what, sizeof what, "size %.0f %% at %.0f %% display", size * 100, scale * 100);
            one.print(what);
        }
    all[0].print("before, the worst of 120");
    const bool ok = all[1].print("now, the worst of 120");
    centrePicture(d2f.get(), wic.get(), path, logo);
    return ok && inked ? 0 : 1;
}

// The same from the screen, part of --check: over our own white sheet the bare circle, then with ring and logo on it, then
// with a plain cover, at the same five widths and at 100, 125 and 150 %, at rest and grown under the mouse.
static bool centreOnScreen() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (const HWND theirs = FindWindowW(L"CarmonaIsland", nullptr); theirs && IsWindowVisible(theirs)) {
        printf("centre: an island is on the screen already: not testing over it, try again\n");
        return false;
    }
    com_ptr<ID2D1Factory> d2f;
    com_ptr<IWICImagingFactory> wic;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2f.put_void()));
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    const Logo logo = logoInk(d2f.get(), wic.get());
    const RECT area = Stage::top(680, 360);
    const HWND backdrop = backdropWindow(area);
    paintBackdrop(backdrop, RGB(255, 255, 255));
    Stage stage(backdrop, area, {}, 1.5f * 96 / GetDpiForSystem());
    const int width = area.right - area.left, height = area.bottom - area.top, middle = GetSystemMetrics(SM_CXSCREEN) / 2 - area.left;
    const std::vector<uint32_t> flat(192 * 192, 0xffc0c0c0);
    bool all = true;
    for (float k : { 1.f, 1.25f, 1.5f }) {
        stage.renderer.redraw(k);
        Off worst;
        int soft = 0;   // levels of 255 from the same painting on whole pixels
        for (float w : kWidths)
            for (Control lit : { Control::None, Control::Circle }) {
                std::vector<uint32_t> px[3];   // the bare circle, ring and logo on it, the cover on it
                for (int what = 0; what < 3; what++) {
                    Scene s = scene(shotNamed("circle"));
                    s.f = circleFrame(w);
                    s.f.lit = lit;
                    s.f.circleCover = what == 2;
                    s.c.sessions[0].state = ClaudeState::Working;   // the grey ring, as circleAt paints it
                    if (!what) s.c.sessions.clear();   // no ring, and with circleCover 0 no cover
                    stage.show(s);
                    s.c.cover = stage.renderer.cover(flat.data(), 192, 192);
                    s.c.version = ++stage.version;
                    stage.renderer.draw(s.f, s.c);
                    pump(300);
                    if (!onlyOurs(backdrop, area)) ExitProcess(3);
                    px[what] = grab(area);
                }
                const Frame f = circleFrame(w);
                const float z = lit == Control::Circle ? 1.1f : 1;
                worst.add(judge(width, height, middle + (f.left + f.w - shape::kPill / 2 + shape::kFar) * k, (f.top + shape::kPill / 2) * k,
                    k, z, logo, [&](int layer, int i, int j) {
                        const size_t at = (size_t)j * width + i;
                        const int white = px[0][at] >> 8 & 255;   // green: the black's cover of the white, or what was added
                        return (double)(layer ? std::abs((int)(px[layer][at] >> 8 & 255) - white) : 255 - white);
                    }));
                // as sharp as painted: pictures that the compositor moves by a fraction of a pixel are spread over two
                const Circle c = circleAt(d2f.get(), wic.get(), k, w, z, false);
                const int x0 = middle - (int)std::ceil(260 * k) + c.left, room = (c.n - (int)std::ceil(shape::kPill * k)) / 2;
                for (int layer = 1; layer < 3; layer++)
                    for (int j = room; j < c.n - room; j++)
                        for (int i = room; i < c.n - room; i++) {
                            if (std::hypot(i + .5 - c.n / 2., j + .5 - c.n / 2.) > 16 * k) continue;   // well inside the black
                            const size_t at = (size_t)(c.top + j) * width + x0 + i;
                            const int seen = (int)(px[layer][at] >> 8 & 255) - (int)(px[0][at] >> 8 & 255);
                            soft = std::max(soft, std::abs(seen - (int)(c.on[layer - 1][(size_t)j * c.n + i] >> 8 & 255)));
                        }
            }
        char what[40];
        snprintf(what, sizeof what, "on the screen at %.0f %%", k * 100);
        all = worst.print(what) && all;
        // at an edge the two rasterisers differ by up to 16; a picture moved a quarter of a pixel differs by 33 and more
        printf("%-4s %-34s at most %d of 255 from the same pictures painted on whole pixels\n", soft <= 30 ? "ok" : "FAIL", what, soft);
        all = soft <= 30 && all;
    }
    DestroyWindow(backdrop);
    return all;
}

// ---------- how the circle comes out of the pill, frame by frame ----------
// Today's course, as it was up to 325695d, only for the picture's first column: the split spring (.65, damping .7), the
// stretch after the break, the pill's place straight from the split, the circle's size, the neck and when it is drawn.
namespace before {
constexpr double kPi = 3.14159265358979323846;
struct P { double x, y; };
static double lerp(double a, double b, double t) { return a + (b - a) * t; }
static double unit(double v) { return std::clamp(v, 0.0, 1.0); }
static void move(shape::Path& path, P p) { path.push_back({ 'M', { (float)p.x, (float)p.y } }); }
static void line(shape::Path& path, P p) { path.push_back({ 'L', { (float)p.x, (float)p.y } }); }
static void cubic(shape::Path& path, P a, P b, P c) { path.push_back({ 'C', { (float)a.x, (float)a.y, (float)b.x, (float)b.y, (float)c.x, (float)c.y } }); }
static void arc(shape::Path& path, double rx, double ry, bool large, P to) { path.push_back({ 'A', { (float)rx, (float)ry, large ? 1.f : 0.f, 1, (float)to.x, (float)to.y } }); }
static void close(shape::Path& path) { path.push_back({ 'Z', {} }); }

// capsule + circle joined by a liquid neck (metaball), as ONE outline; the waist thins to nothing before it snaps
static shape::Path neck(double x, double y, double w, double h, double r2, double d) {
    const double r1 = h / 2, c1 = x + w - r1, c2 = c1 + d, m = y + r1, v = .5;
    auto A = [](double n) { return std::acos(std::clamp(n, -1.0, 1.0)); };
    const double u1 = d < r1 + r2 ? A((r1 * r1 + d * d - r2 * r2) / (2 * r1 * d)) : 0;
    const double u2 = d < r1 + r2 ? A((r2 * r2 + d * d - r1 * r1) / (2 * r2 * d)) : 0;
    const double s = A((r1 - r2) / d), a1 = u1 + (s - u1) * v, a2 = kPi - u2 - (kPi - u2 - s) * v;
    const P p1{ c1 + r1 * std::cos(a1), r1 * std::sin(a1) }, p2{ c2 + r2 * std::cos(a2), r2 * std::sin(a2) };
    const double k = std::min(v * 2.4, std::hypot(p1.x - p2.x, p1.y - p2.y) / (r1 + r2)) * std::min(1.0, 2 * d / (r1 + r2));
    const P h1{ p1.x + k * r1 * std::sin(a1), p1.y - k * r1 * std::cos(a1) }, h2{ p2.x - k * r2 * std::sin(a2), p2.y + k * r2 * std::cos(a2) };
    // That one curve, cut at its middle; only the three middle points are squeezed to the axis to thin the waist.
    // The handles next to the pill and the circle never leave their tangents, so there is no corner however thin it gets.
    const double thin = 1 - unit((d - r1 - r2 + 3) / 8);
    auto mid = [](P a, P b) { return P{ (a.x + b.x) / 2, (a.y + b.y) / 2 }; };
    auto squeeze = [thin](P a) { return P{ a.x, a.y * thin }; };
    const P in1 = mid(p1, h1), in2 = mid(h2, p2), e1 = mid(in1, mid(h1, h2)), e2 = mid(mid(h1, h2), in2);
    const P curve[7] = { p1, in1, squeeze(e1), squeeze(mid(e1, e2)), squeeze(e2), in2, p2 };
    auto top = [m](P a) { return P{ a.x, m - a.y }; };
    auto foot = [m](P a) { return P{ a.x, m + a.y }; };

    shape::Path path;
    move(path, { x + r1, y });
    line(path, { c1, y });
    arc(path, r1, r1, false, top(p1));
    cubic(path, top(curve[1]), top(curve[2]), top(curve[3]));
    cubic(path, top(curve[4]), top(curve[5]), top(curve[6]));
    arc(path, r2, r2, true, foot(p2));
    cubic(path, foot(curve[5]), foot(curve[4]), foot(curve[3]));
    cubic(path, foot(curve[2]), foot(curve[1]), foot(curve[0]));
    arc(path, r1, r1, false, { c1, y + h });
    line(path, { x + r1, y + h });
    arc(path, r1, r1, false, { x + r1, y });
    close(path);
    return path;
}

static float radius(const Frame& f) { return (float)(18.35 * unit(1 - (f.h - 36.7) / 30)); }
static shape::Path outline(const Frame& f) {
    const float r2 = radius(f), d = shape::kFar * f.split;
    const bool circle = d > 1 && r2 > 1;
    if (circle && f.h < 40.5f && f.h > 30 && d - f.h / 2 - r2 < 5) return neck(f.left, f.top, f.w, f.h, r2, d);
    shape::Path path = shape::squircle(f.left, f.top, f.w, f.h, std::max(0.f, f.rTop), std::max(0.f, f.rBottom));
    if (circle) {
        const double cx = (double)f.left + f.w - shape::kPill / 2 + d, cy = f.top + shape::kPill / 2.0, rx = r2 * f.stretch;
        move(path, { cx - rx, cy });
        arc(path, rx, r2, true, { cx + rx, cy });
        arc(path, rx, r2, true, { cx - rx, cy });
        close(path);
    }
    return path;
}
struct Course {
    double x = 0, v = 0, loose = 0;
    // the new frame's pill with today's circle, `dt` later
    Frame step(Frame f, double dt) {
        for (int i = 0; i < 3 && dt > 0; i++) {
            const double to = f.h > 60 || f.look != Look::Slim ? 0 : 1, w = 2 * kPi / (to > 0 ? .65 : .5), damping = to > 0 ? .7 : 1;
            v += (-w * w * (x - to) - 2 * damping * w * v) * dt / 3;
            x += v * dt / 3;
            if (std::fabs(x - to) <= .001 && std::fabs(v) <= .01) x = to, v = 0;
            loose = 44.2 * x - 36.7 >= 5 ? loose + dt / 3 * 1000 : 0;
        }
        const double at[][2] = { { 0, 0 }, { 40, 1 }, { 170, .75 }, { 270, .15 }, { 450, 0 } };
        double stretch = 0;
        for (int i = 1; i < 5; i++)
            if (loose > at[i - 1][0] && loose <= at[i][0]) stretch = lerp(at[i - 1][1], at[i][1], (loose - at[i - 1][0]) / (at[i][0] - at[i - 1][0]));
        f.split = (float)x;
        f.stretch = (float)(1 + .13 * stretch);
        f.left = (float)(-(f.w + 44.2 * x) / 2);
        return f;
    }
};
}

// A logic brought to where a sheet starts, and that moment. 0: a session starts beside the playing song; 1: the large
// player closes with Claude working, from where it is 60 high; 2: the wheel brings the island out of the line again; 3: the
// large player opens, from where the card starts to grow.
static double splitStart(Logic& logic, int way) {
    double t = 0;
    auto to = [&](double when) {
        while (t + 1.0 / 60 < when) logic.step(t += 1.0 / 60);
        return logic.step(t = when);
    };
    Session working;
    working.id = "a";
    logic.music(Music::Playing, true, 0);
    to(2);
    logic.sessions({ working }, false, t);
    if (way == 0) return t;
    to(4);
    if (way == 3) {
        logic.pointer(-90, 29, t);
        return t + .25;   // a resting mouse opens it after that
    }
    if (way == 1) {
        logic.pointer(-90, 29, t);
        to(6);
        logic.pointer(0, 300, t);
        while (to(t + 1.0 / 120).h > 60) {}
        return t;
    }
    logic.pointer(0, 29, t);
    logic.wheel(120, t);
    to(5);
    logic.pointer(0, 5, t);
    logic.wheel(-120, t);
    logic.pointerGone(t);
    return t;
}

// One row for every 16.7 ms up to 450 and every 50 ms from there to 700. Columns: today's, the new, and the new with the
// pill and circle as they will rest drawn over it in red. Square marks stand for the covers, placed as the program places
// them. Under each: the gap between the pill and the circle, and the circle's width.
static void splitSheet(ID2D1Factory* d2f, int way, const wchar_t* title, const std::wstring& path) {
    constexpr float s = 2, high = 62, head = 26;
    const float wide = way == 3 ? 440.f : 290.f;   // the large card is 408 wide; only its top shows
    std::vector<double> rows;
    for (int i = 0; i < 28; i++) rows.push_back(i * 1000.0 / 60);
    for (int ms = 500; ms <= 700; ms += 50) rows.push_back(ms);

    com_ptr<IWICImagingFactory> wic;
    com_ptr<IWICBitmap> bitmap;
    com_ptr<ID2D1RenderTarget> dc;
    com_ptr<ID2D1SolidColorBrush> brush;
    com_ptr<IDWriteFactory> dw;
    com_ptr<IDWriteTextFormat> words;
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    winrt::check_hresult(wic->CreateBitmap((UINT)(3 * wide * s), (UINT)((head + rows.size() * high) * s), GUID_WICPixelFormat32bppPBGRA,
        WICBitmapCacheOnLoad, bitmap.put()));
    winrt::check_hresult(d2f->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), dc.put()));
    winrt::check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(0), brush.put()));
    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw.put())));
    winrt::check_hresult(dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, 8.5f, L"en", words.put()));
    dc->SetDpi(96, 96);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    auto ink = [&](uint32_t colour, float a = 1) { brush->SetColor(D2D1::ColorF(colour, a)); return brush.get(); };
    auto write = [&](const std::wstring& text, float x, float y, float room = 280) {
        dc->DrawText(text.c_str(), (UINT32)text.size(), words.get(), D2D1::RectF(x, y, x + room, y + 14), ink(0x303030));
    };

    Logic logic;
    const double t0 = splitStart(logic, way);
    Logic later = logic;
    for (double t = t0; t < t0 + 3; t += 1.0 / 120) later.step(t);
    const Frame rest = later.step(t0 + 3);
    const auto resting = shape::geometry(d2f, shape::outline(rest));

    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0xd8d8d8));
    dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s));
    write(title, 4, 1, 3 * wide - 8);   // on one line, above the columns' own
    const wchar_t* captions[] = { L"today", L"new", L"new, over the resting pill and circle (red)" };
    for (int c = 0; c < 3; c++) write(captions[c], c * wide + 4, 13);
    before::Course course;
    if (way == 3) course.x = 1;   // apart at rest
    size_t row = 0;
    for (int k = 0; k <= 84; k++) {   // every 1/120 s, as the screen
        const Frame now = logic.step(t0 + k / 120.0);
        const Frame then = course.step(now, k ? 1.0 / 120 : 0);
        if (row >= rows.size() || k != (int)std::lround(rows[row] * .12)) continue;
        const float y = head + row * high;
        for (int c = 0; c < 3; c++) {
            const Frame& f = c ? now : then;
            const float right = f.left + f.w, low = c ? std::min(1.f, f.h / shape::kPill) : 1, r2 = c ? shape::circleRadius(f) : before::radius(f);
            const float cx = right - shape::kPill / 2 + shape::kFar * f.split - (1 - low) * (shape::kFar * f.split - shape::kPill / 2);
            const float cy = f.top + (c ? shape::circleMiddle(f) : shape::kPill / 2), born = std::clamp((f.split - .15f) / .55f, 0.f, 1.f) * std::min(1.f, r2 / 18.35f);
            const D2D1::Matrix3x2F here = D2D1::Matrix3x2F::Translation(c * wide + wide / 2, y) * D2D1::Matrix3x2F::Scale(s, s);
            dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s));
            dc->PushAxisAlignedClip(D2D1::RectF(c * wide + 1, y, (c + 1) * wide - 1, y + high), D2D1_ANTIALIAS_MODE_ALIASED);
            dc->SetTransform(here);
            dc->FillGeometry(shape::geometry(d2f, c ? shape::outline(f) : before::outline(f)).get(), ink(0x000000));
            if (f.h < 40)
                dc->FillRoundedRectangle({ { f.left + 9.4f, f.top + 6.65f, f.left + 32.8f, f.top + 30.05f }, 6, 6 }, ink(0x2f6f8f, std::clamp((f.h - 14) / 16, 0.f, 1.f)));
            if (born > 0 && r2 > 1)
                dc->FillRoundedRectangle({ { cx - 11 * low, cy - 11 * low, cx + 11 * low, cy + 11 * low }, 5.5f * low, 5.5f * low }, ink(0xd97757, born));
            if (c == 2) dc->DrawGeometry(resting.get(), ink(0xe0202a), .6f);
            dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s));
            wchar_t said[80];
            if (shape::kFar * f.split * low > 1 && r2 > 1) {
                const float rx = r2 * f.stretch;
                swprintf_s(said, L"gap %.1f   width %.1f", cx - rx - right, 2 * rx);
                write(said, c * wide + 190, y + high - 13);
            }
            if (!c) {
                swprintf_s(said, L"%.0f ms", rows[row]);
                write(said, 4, y + high - 13);
            }
            dc->PopAxisAlignedClip();
        }
        dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s));
        dc->DrawLine({ 0, y + high }, { 3 * wide, y + high }, ink(0xb0b0b0), .5f);
        row++;
    }
    winrt::check_hresult(dc->EndDraw());
    savePng(wic.get(), bitmap.get(), path.c_str());
}

// render_demo --split <png>: the outline against the mockup's paths and four pictures, <png> with -song, -closing, -wheel
// and -opening before its ending. No window.
static int split(const std::wstring& png) {
    com_ptr<ID2D1Factory> d2f;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), d2f.put_void()));
    for (const auto& c : kOutlines) same(c.name, shape::outline(shapeFrame(c)), parse(c.path));
    printf("outline check: %d of %d cases match\n", (int)std::size(kOutlines) - failures, (int)std::size(kOutlines));
    const size_t dot = png.rfind(L'.');
    const std::wstring stem = png.substr(0, dot), end = dot == std::wstring::npos ? L".png" : png.substr(dot);
    const wchar_t* const names[] = { L"-song", L"-closing", L"-wheel", L"-opening" };
    const wchar_t* const titles[] = { L"a session starts beside the playing song",
        L"the large player closes with Claude working (0 ms: the card is 60 high; the circle comes out from 45)",
        L"out of the line by the wheel", L"the large player opens (0 ms: the card starts to grow)" };
    for (int way = 0; way < 4; way++) {
        const std::wstring path = stem + names[way] + end;
        splitSheet(d2f.get(), way, titles[way], path);
        printf("%ls\n", path.c_str());
    }
    return failures ? 1 : 0;
}

static int shots(const std::wstring& folder) {
    CreateDirectoryW(folder.c_str(), nullptr);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const RECT area = Stage::top(680, 360);
    const HWND backdrop = backdropWindow(area);   // first, so that the island lands above it
    Stage stage(backdrop, area);
    int saved = 0;
    bool shadows = true;
    for (const Shot& shot : kShots) {
        const bool dark = !strcmp(shot.name, "slim-dark");
        paintBackdrop(backdrop, dark ? RGB(30, 30, 32) : RGB(255, 255, 255));
        stage.renderer.darkBehind(dark);
        Scene s = scene(shot);
        stage.show(s);
        pump(350);
        if (!onlyOurs(backdrop, area)) continue;
        const std::string n = shot.name;
        saved += save(folder + L"\\" + std::wstring(n.begin(), n.end()) + L".png", area);
        if (shot.look == Look::Large && shot.h >= 200) shadows = shadowLikeTheMockup(shot.name, s.f, stage) && shadows;   // tall enough for a straight side
        if (std::string(shot.name).find("claude") == 0) {
            const Metrics m = stage.renderer.measure(s.c);
            printf("%-22s claudeSlim %.0f claudeLarge %.0f\n", shot.name, m.claudeSlim, m.claudeLarge);
        }
    }
    auto extra = [&](const std::string& name, Scene s) {
        stage.show(s);
        pump(350);
        if (onlyOurs(backdrop, area)) saved += save(folder + L"\\" + std::wstring(name.begin(), name.end()) + L".png", area);
    };
    paintBackdrop(backdrop, RGB(255, 255, 255));
    for (const Extra& e : kExtras) {
        Scene s = scene(shotNamed(e.base));
        e.change(s.f, s.c);
        if (s.f.front == Front::Claude) {   // the size follows the text, as the logic will make it
            const Metrics m = stage.renderer.measure(s.c);
            if (s.f.look == Look::Large) s.f.h = m.claudeLarge;
            else { s.f.w = m.claudeSlim; s.f.left = -s.f.w / 2; }
        }
        extra(e.name, s);
    }
    // text after an opening must be as sharp as text drawn directly: compare with large-wave.png
    for (const char* step : { "open-100", "open-230", "open-300" }) { Scene s = scene(shotNamed(step)); stage.show(s); pump(60); }
    extra("after-open", scene(shotNamed("large-wave")));
    const size_t wanted = std::size(kShots) + std::size(kExtras) + 1;

    Scene s = scene(kShots[2]);
    const Metrics m = stage.renderer.measure(s.c);
    printf("title %.3f DIP, widest of the two lines %.3f\n", m.title, m.widestLine);
    printf("saved %d of %zu pictures, scale %.2f\n", saved, wanted, stage.window.pxPerDip());
    return saved == (int)wanted && shadows ? 0 : 1;
}

// ---------- the mouse on a button ----------
// The room each icon has, also at 1.1: DIP from the screen's middle and top. The test's own numbers, not the renderer's.
struct Spot { Control is; float x, y, halfWide, halfHigh; };
static const std::vector<Spot> kSlimSpots = { { Control::Mode, -40, 29.65f, 18, 15 }, { Control::Toggle, 0, 29.65f, 18, 15 }, { Control::Next, 40, 29.65f, 18, 15 } };
static const std::vector<Spot> kLargeSpots = { { Control::Prev, -80, 168.7f, 26, 23 }, { Control::Toggle, 0, 168.7f, 26, 23 },
    { Control::Next, 80, 168.7f, 26, 23 }, { Control::Mode, 163.4f, 91.3f, 20, 20 }, { Control::Shuffle, -160.8f, 168.7f, 20, 20 },
    { Control::Loop, 160.8f, 168.7f, 20, 20 }, { Control::Save, 122, 66.7f, 20, 20 },
    { Control::Seek, 0, 124.25f, 184, 9 } };   // the time bar with its two times: a button on another one dims it
static const std::vector<Spot> kCircleSpots = { { Control::Mode, -62.1f, 29.65f, 18, 15 }, { Control::Toggle, -22.1f, 29.65f, 18, 15 },
    { Control::Next, 17.9f, 29.65f, 18, 15 }, { Control::Circle, 100.25f, 29.65f, 16, 16 } };
static const std::vector<Spot> kBadgeSpots = { { Control::Circle, 118.75f, 29.65f, 16, 16 } };
static const std::vector<Spot> kSpotifySpots = { { Control::Spotify, 0, 29.65f, 55, 12 } };
static const std::vector<Spot> kCardSpots = { { Control::Open, 158, 52.8f, 27, 27 }, { Control::Row0, 0, 174.3f, 183, 14.5f }, { Control::Row1, 0, 204.3f, 183, 14.5f } };
static const char* const kNames[] = { "nothing", "mode", "pause/play", "next", "back", "circle", "arrow", "row 1", "row 2", "row 3", "row 4", "Open Spotify", "the pill", "shuffle", "loop", "the +", "the bar" };

struct Ink { double light = 0, edge = 0; };
// The light in a box (an icon 1.1 as large gives 1.21 as much), and how many pixels an edge takes in it, along rows and
// columns: up to about one as drawn, more once a picture is stretched.
static Ink ink(const std::vector<uint32_t>& px, int width, const RECT& box) {
    auto level = [&](int x, int y) {
        const uint32_t p = px[(size_t)y * width + x];
        return (int)std::max({ p & 255, p >> 8 & 255, p >> 16 & 255 });
    };
    Ink out;
    int peak = 1, between = 0, edges = 0;
    for (int y = box.top; y < box.bottom; y++)
        for (int x = box.left; x < box.right; x++) peak = std::max(peak, level(x, y)), out.light += level(x, y);
    for (int across = 0; across < 2; across++) {
        const int lines = across ? box.right - box.left : box.bottom - box.top, along = across ? box.bottom - box.top : box.right - box.left;
        for (int i = 0; i < lines; i++) {
            bool was = false;
            for (int j = 0; j < along; j++) {
                const double v = (double)level(across ? box.left + i : box.left + j, across ? box.top + j : box.top + i) / peak;
                between += v > .1 && v < .9;
                edges += (v >= .5) != was;
                was = v >= .5;
            }
        }
    }
    out.edge = edges ? (double)between / edges : 0;
    return out;
}

enum class Also { Nothing, NoLyrics, Reduced };
struct Hover { Control lit, pressed = Control::None; };

// One shot with no mouse, then with each of these, then with none again.
static int hovers(Stage& stage, float k, const char* shot, const std::vector<Spot>& spots, const std::vector<Hover>& states, Also also = Also::Nothing) {
    Scene s = scene(shotNamed(shot));
    if (also == Also::NoLyrics) s.f.hasLyrics = false;
    stage.renderer.reducedMotion(also == Also::Reduced);
    const int width = stage.area.right - stage.area.left, middle = GetSystemMetrics(SM_CXSCREEN) / 2 - stage.area.left;
    auto picture = [&] {
        stage.renderer.draw(s.f, s.c);
        pump(230);
        if (!onlyOurs(stage.backdrop, stage.area)) ExitProcess(3);
        return grab(stage.area);
    };
    stage.show(s);
    const std::vector<uint32_t> flat(192 * 192, 0xffc0c0c0);   // a photo's own soft edges would be what is measured
    s.c.cover = stage.renderer.cover(flat.data(), 192, 192);
    s.c.version = ++stage.version;
    pump(230);
    const std::vector<uint32_t> rest = picture();
    std::vector<RECT> boxes;
    for (const Spot& p : spots)
        boxes.push_back({ middle + (LONG)std::floor((p.x - p.halfWide) * k), (LONG)std::floor((p.y - p.halfHigh) * k),
            middle + (LONG)std::ceil((p.x + p.halfWide) * k), (LONG)std::ceil((p.y + p.halfHigh) * k) });
    auto inBox = [&](int x, int y) {
        for (const RECT& b : boxes)
            if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) return true;
        return false;
    };
    auto same = [&](const std::vector<uint32_t>& now, const RECT& b) {
        for (int y = b.top; y < b.bottom; y++)
            if (memcmp(&now[(size_t)y * width + b.left], &rest[(size_t)y * width + b.left], (b.right - b.left) * 4)) return false;
        return true;
    };
    const char* const how = also == Also::NoLyrics ? ", no lyrics" : also == Also::Reduced ? ", reduced motion" : "";
    int bad = 0;
    for (const Hover& h : states) {
        s.f.lit = h.lit;
        s.f.pressed = h.pressed;
        const std::vector<uint32_t> now = picture();
        std::string said, wrong;
        for (size_t i = 0; i < spots.size(); i++) {
            const Control is = spots[i].is;
            const bool row = is >= Control::Row0 && is <= Control::Row3, down = h.pressed == is;
            double size = 1, light = 1;   // what the brief asks of this one
            if (is == h.lit) {
                if (!row && is != Control::Circle) size = down && is != Control::Open ? .84 : also == Also::Reduced ? 1 : 1.1;
                if (is == Control::Circle && also != Also::Reduced) size = 1.1;
                if (down && (row || is == Control::Open)) light = .6;
            } else if (is != Control::Circle && !(is == Control::Mode && also == Also::NoLyrics)) light = .5;
            const Ink before = ink(rest, width, boxes[i]), after = ink(now, width, boxes[i]);
            const double ratio = after.light / std::max(1., before.light);
            char text[96];
            bool ok;
            if (size == 1 && light == 1) {
                ok = same(now, boxes[i]) && before.light > 0;
                snprintf(text, sizeof text, "%s %s", kNames[(int)is], ok ? "as at rest" : "CHANGED");
            } else if (is == h.lit) {
                const double got = std::sqrt(ratio / light);
                ok = std::fabs(got - size) <= .03 * size;
                snprintf(text, sizeof text, "%s %.3f its size", kNames[(int)is], got);
                if (size > 1) {   // drawn for this size: no edge wider than at rest
                    // a straight edge takes more or less of a pixel by where it falls: drawn anew an icon reads up to
                    // .5 px above itself at rest, a stretched picture .8 px and more
                    const bool sharp = after.edge <= before.edge + .65;
                    ok = ok && sharp;
                    snprintf(text + strlen(text), sizeof text - strlen(text), " (edge %.2f px, %.2f at rest%s)", after.edge, before.edge, sharp ? "" : ": BLURRED");
                }
            } else {
                ok = std::fabs(ratio - light) <= .03 * light;
                snprintf(text, sizeof text, "%s %.3f", kNames[(int)is], ratio);
            }
            said += (said.empty() ? "" : ", ") + std::string(text);
            if (!ok) wrong += (wrong.empty() ? "" : ", ") + std::string(text);
        }
        int moved = 0;
        for (int y = 0; y < stage.area.bottom; y++)
            for (int x = 0; x < width; x++) moved += now[(size_t)y * width + x] != rest[(size_t)y * width + x] && !inBox(x, y);
        if (moved) wrong += (wrong.empty() ? "" : ", ") + std::to_string(moved) + " px outside the buttons changed";
        printf("%-4s %3.0f%% %-18s%s: mouse %s %s: %s\n", wrong.empty() ? "ok" : "FAIL", k * 100, shot, how,
            h.pressed == Control::None ? "on" : "holding", kNames[(int)h.lit], wrong.empty() ? said.c_str() : wrong.c_str());
        bad += !wrong.empty();
    }
    s.f.lit = s.f.pressed = Control::None;
    const bool back = picture() == rest;
    if (!back) printf("FAIL %3.0f%% %-18s%s: without a mouse again, the picture is not what it was\n", k * 100, shot, how);
    stage.renderer.reducedMotion(false);
    return bad + !back;
}

static int mouse() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const RECT area = Stage::top(680, 360);
    const HWND backdrop = backdropWindow(area);
    paintBackdrop(backdrop, RGB(0, 0, 0));
    Stage stage(backdrop, area, {}, 1.5f * 96 / GetDpiForSystem());   // windows that fit the largest of the three
    using C = Control;
    int bad = 0;
    {   // the first time on a button every picture is painted again, and a level of rounding may move: before any compare
        Scene s = scene(shotNamed("slim-wave"));
        s.f.lit = C::Toggle;
        stage.show(s);
    }
    for (const float k : { 1.f, 1.25f, 1.5f }) {
        stage.renderer.redraw(k);
        bad += hovers(stage, k, "slim-wave", kSlimSpots, { { C::Mode }, { C::Toggle }, { C::Next } });
        bad += hovers(stage, k, "large-wave", kLargeSpots, { { C::Prev }, { C::Toggle }, { C::Next }, { C::Mode } });
        bad += hovers(stage, k, "large-paused", kLargeSpots, { { C::Toggle } });
        bad += hovers(stage, k, "circle", kCircleSpots, { { C::Circle }, { C::Toggle } });
        bad += hovers(stage, k, "circle-swapped", kBadgeSpots, { { C::Circle } });
        bad += hovers(stage, k, "nothing", kSpotifySpots, { { C::Spotify } });
        bad += hovers(stage, k, "claude-large-needs", kCardSpots, { { C::Open }, { C::Row0 }, { C::Row1 } });
    }
    const float k = 1.25f;
    stage.renderer.redraw(k);
    bad += hovers(stage, k, "large-wave", kLargeSpots, { { C::Next, C::Next }, { C::Toggle, C::Toggle } });
    bad += hovers(stage, k, "claude-large-needs", kCardSpots, { { C::Open, C::Open }, { C::Row0, C::Row0 } });
    bad += hovers(stage, k, "slim-wave", kSlimSpots, { { C::Toggle } }, Also::NoLyrics);
    bad += hovers(stage, k, "large-wave", kLargeSpots, { { C::Toggle } }, Also::NoLyrics);
    bad += hovers(stage, k, "slim-wave", kSlimSpots, { { C::Toggle } }, Also::Reduced);
    DestroyWindow(backdrop);
    printf("mouse check: %d failure(s)\n", bad);
    return bad != 0;
}

// ---------- shuffle, loop, the "+", the microphone and the time bar: each state, read off the screen ----------
// What the screen is to show at a point (DIP from the screen's middle and top): the brightest of 3 x 3 pixels there,
// or for black the one pixel.
struct Dab { const char* what; float x, y; uint32_t colour; };
static constexpr uint32_t kWhite = 0xffffff, kGrey = 0x808080, kGreen = 0x1ed760, kNone = 0;

static int signs() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (const HWND theirs = FindWindowW(L"CarmonaIsland", nullptr); theirs && IsWindowVisible(theirs)) {
        printf("signs: an island is on the screen already: not testing over it, try again\n");
        return 1;
    }
    const RECT area = Stage::top(680, 360);
    const HWND backdrop = backdropWindow(area);
    paintBackdrop(backdrop, RGB(0, 0, 0));
    const float k = 1.5f;
    Stage stage(backdrop, area, {}, k * 96 / GetDpiForSystem());
    const int width = area.right - area.left, middle = GetSystemMetrics(SM_CXSCREEN) / 2 - area.left;
    Scene base = scene(shotNamed("large-wave"));
    base.f.lit = Control::Toggle;   // the pictures are painted anew at the first of these: before any compare
    stage.show(base);
    pump(300);
    int bad = 0;
    const auto look = [&](const char* name, const Frame& f, const std::vector<Dab>& dabs) {
        stage.window.update(f);
        stage.renderer.draw(f, base.c);   // the same words: a new state alone has to reach the screen
        pump(300);
        if (!onlyOurs(backdrop, area)) ExitProcess(3);
        const std::vector<uint32_t> px = grab(area);
        std::string wrong;
        for (const Dab& d : dabs) {
            const int x = middle + (int)std::floor(d.x * k), y = (int)std::floor(d.y * k), reach = d.colour != kNone;
            uint32_t got = 0;
            auto sum = [](uint32_t c) { return (c & 255) + (c >> 8 & 255) + (c >> 16 & 255); };
            for (int j = -reach; j <= reach; j++)
                for (int i = -reach; i <= reach; i++)
                    if (const uint32_t c = px[(size_t)(y + j) * width + x + i] & 0xffffff; sum(c) >= sum(got)) got = c;
            bool ok = true;
            for (int shift : { 0, 8, 16 }) ok = ok && std::abs((int)(got >> shift & 255) - (int)(d.colour >> shift & 255)) <= 8;
            char text[96];
            snprintf(text, sizeof text, " %s is %06x, not %06x;", d.what, got, d.colour);
            if (!ok && wrong.size() < 300) wrong += text;
        }
        printf("%-4s signs: %s%s\n", wrong.empty() ? "ok" : "FAIL", name, wrong.c_str());
        bad += !wrong.empty();
    };
    // the lower row is 50 further down with the lyrics; the "+" and the microphone are where they were
    const auto state = [](const char* shot, const Extras& e, bool hasLyrics = true) {
        Frame f = scene(shotNamed(shot)).f;
        f.extras = e;
        f.hasLyrics = hasLyrics;
        return f;
    };
    look("shuffle and loop off, not saved", state("large-wave", { false, true, Repeat::Off, true, Saved::No }), {
        { "shuffle", -169.3f, 174.2f, kGrey }, { "no dot under shuffle", -160.8f, 182.7f, kNone }, { "loop", 160.8f, 160.9f, kGrey },
        { "no dot under loop", 160.8f, 182.7f, kNone }, { "no 1 in the loop", 161.1f, 167.7f, kNone }, { "the +", 122, 66.7f, kWhite },
        { "microphone", 168.4f, 81.3f, kWhite }, { "no dot under it", 163.4f, 105.3f, kNone } });
    look("lyrics, shuffle on, loop all, saved", state("large-lyrics", { true, true, Repeat::All, true, Saved::Yes }), {
        { "shuffle", -169.3f, 224.2f, kGreen }, { "its dot", -160.8f, 232.7f, kGreen }, { "loop", 160.8f, 210.9f, kGreen },
        { "its dot", 160.8f, 232.7f, kGreen }, { "no 1 in the loop", 161.1f, 217.7f, kNone }, { "the green disc", 122, 66.7f, kGreen },
        { "its black check", 120.4f, 70.4f, kNone }, { "microphone", 168.4f, 81.3f, kGreen }, { "its dot", 163.4f, 105.3f, kGreen } });
    look("loop one song", state("large-wave", { false, true, Repeat::One, true, Saved::No }), {
        { "loop", 160.8f, 160.9f, kGreen }, { "the 1", 161.1f, 167.7f, kGreen }, { "its dot", 160.8f, 182.7f, kGreen },
        { "shuffle", -169.3f, 174.2f, kGrey } });
    look("nothing allowed, no lyrics, saved not known", state("large-wave", { false, false, Repeat::Off, false, Saved::Unknown }, false), {
        { "shuffle at 30 %", -169.3f, 174.2f, 0x262626 }, { "loop at 30 %", 160.8f, 160.9f, 0x262626 }, { "the + at 30 %", 122, 66.7f, 0x4d4d4d },
        { "microphone at 30 %", 168.4f, 81.3f, 0x4d4d4d } });
    look("the pill with the wave", state("slim-wave", {}), { { "microphone", -36.7f, 23.05f, kWhite }, { "no dot", -40, 38.9f, kNone } });
    look("the pill with lyrics", state("slim-lyrics", {}), { { "microphone", 109.3f, 23.05f, kGreen }, { "its dot", 106, 38.9f, kGreen } });

    // The time bar, over a song of 200 s. Its middle is 124.25 down, 50 lower with the lyrics, and the middle of the label
    // 18 above that. From x = -143.5 to 139: the dot at 100 s is at -2.25, the mouse at 150 s at 68.4, at 50 s at -73.4.
    const auto bar = [&](const char* shot, double pos, double hover, bool can = true) {
        Frame f = state(shot, { false, true, Repeat::Off, true, Saved::No, can });
        f.dur = 200;
        f.pos = pos;
        f.hover = hover;
        if (hover >= 0) f.lit = Control::Seek;
        return f;
    };
    constexpr uint32_t kTrack = 0x4d4d4d, kPlayed = 0x1db954, kAhead = 0xcacaca, kLabel = 0x2a2a2a;
    look("the bar at rest", bar("large-wave", 100, -1), {
        { "played part", -104, 124.25f, kWhite }, { "the rest", 96, 124.25f, kTrack }, { "the dot", -2.25f, 119.75f, kWhite },
        { "no label", -104, 106.25f, kNone } });
    look("mouse on the bar, after the dot", bar("large-wave", 100, 150), {
        { "played part", -104, 124.25f, kPlayed }, { "as far as the mouse", 36, 124.25f, kAhead }, { "beyond it", 96, 124.25f, kTrack },
        { "the dot", -2.25f, 119.75f, kWhite }, { "label", 50.4f, 106.25f, kLabel }, { "its other end", 86.4f, 106.25f, kLabel },
        { "beside the label", 96, 98, kNone }, { "shuffle stepped back", -169.3f, 174.2f, 0x404040 } });
    look("mouse on the bar, before the dot", bar("large-wave", 100, 50), {
        { "played part", -104, 124.25f, kPlayed }, { "from the mouse to the dot", -34, 124.25f, kPlayed },
        { "beyond the dot", 36, 124.25f, kTrack }, { "label", -91.4f, 106.25f, kLabel }, { "none after the dot", 50.4f, 106.25f, kNone } });
    {
        Frame held = bar("large-wave", 160, 160);
        held.pressed = Control::Seek;
        look("the bar held", held, { { "played part", 36, 124.25f, kPlayed }, { "beyond the dot", 96, 124.25f, kTrack },
            { "the dot", 82.5f, 119.75f, kWhite }, { "label", 64.5f, 106.25f, kLabel } });
    }
    look("the bar at its start", bar("large-wave", 0, 0), {
        { "the dot", -143.5f, 119.75f, kWhite }, { "the rest", -104, 124.25f, kTrack }, { "label", -161.5f, 106.25f, kLabel },
        { "nothing before the dot", -152, 124.25f, kNone } });
    look("the bar at its end", bar("large-wave", 200, 200), {
        { "the dot", 139, 119.75f, kWhite }, { "played part", 96, 124.25f, kPlayed }, { "label", 121, 106.25f, kLabel },
        { "nothing after the dot", 148, 124.25f, kNone } });
    look("a bar that cannot be moved", bar("large-wave", 100, -1, false), {
        { "no dot", -2.25f, 119.75f, kNone }, { "played part", -5, 124.25f, kWhite }, { "the rest", 1, 124.25f, kTrack } });
    look("the bar with the lyrics, mouse on it", bar("large-lyrics", 100, 150), {
        { "played part", -104, 174.25f, kPlayed }, { "as far as the mouse", 36, 174.25f, kAhead }, { "the dot", -2.25f, 169.75f, kWhite },
        { "label", 50.4f, 156.25f, kLabel } });

    base = scene(shotNamed("large-long"));   // a title longer than the room, and no "+" at all
    base.f.extras.saved = Saved::Off;
    stage.show(base);
    pump(300);
    std::vector<Dab> empty;
    for (float x = 100; x <= 141; x += 1)
        for (float y = 47; y <= 86; y += 1) empty.push_back({ "a pixel where the + would be", x, y, kNone });
    look("no + and a long title, which ends before its place", base.f, empty);

    bad += hovers(stage, k, "large-wave", kLargeSpots, { { Control::Shuffle }, { Control::Loop }, { Control::Save }, { Control::Mode } });
    DestroyWindow(backdrop);
    printf("signs check: %d failure(s)\n", bad);
    return bad != 0;
}

// ---------- what is under a point, and does the keyboard stay where it was ----------
static bool tookFocus = false;
static std::vector<DWORD> children;   // the second processes this program started
static void CALLBACK onForeground(HWINEVENTHOOK, DWORD, HWND h, LONG, LONG, DWORD, DWORD) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() || std::count(children.begin(), children.end(), pid)) tookFocus = true;
}
static void watchFocus() {
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, onForeground, 0, 0, WINEVENT_OUTOFCONTEXT);
}
static bool focusKept() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool kept = !tookFocus && pid != GetCurrentProcessId();
    printf("keyboard focus: %s\n", kept ? "never came to this program" : "TAKEN by this program");
    return kept;
}

struct Probe { const char* shot; const char* what; int edge; float dx, y; bool ours; };   // edge: -1 left, 0 middle, 1 right
static const Probe kProbes[] = {
    { "strip", "the strip", 0, 0, 2, true },
    { "strip", "the zone beside the strip", -1, -15, 8, true },   // 160 wide against the strip's 120
    { "strip", "beside the zone", -1, -25, 5, false },
    { "strip", "under the zone", 0, 0, 13, false },
    { "slim-wave", "inside the pill", 0, 0, 30, true },
    { "slim-wave", "corner cut-out", -1, 2, 13, false },
    { "slim-wave", "beside the pill", 1, 4, 30, false },
    { "slim-wave", "under the pill", 0, 0, 52, false },
    { "slim-wave", "above the pill", 0, 0, 6, false },
    { "large-wave", "inside the card", 0, 0, 100, true },
    { "large-wave", "in the shadow, beside", -1, -10, 120, false },
    { "large-wave", "in the shadow, under", 0, 0, 220, false },
    { "large-wave", "top left cut-out", -1, 3, 14, false },
    { "large-wave", "bottom right cut-out", 1, -3, 208, false },
    { "circle", "inside the pill", 0, 0, 30, true },
    { "circle", "between pill and circle", 1, 3.75f, 29.65f, false },
    { "circle", "inside the circle", 1, 25.85f, 29.65f, true },
    { "circle", "corner of the circle's box", 1, 42, 13, false },
    { "slim-lyrics", "inside the pill", 0, 0, 30, true },
    { "large-lyrics", "where the slim pill was", -1, -4, 29.65f, true },   // the pill (420) was wider than the card (408)
    { "large-lyrics", "beside the card", -1, -4, 100, false },
};

static int hits() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    watchFocus();
    const RECT area = Stage::top(680, 360);
    const HWND backdrop = backdropWindow(area);
    paintBackdrop(backdrop, RGB(255, 255, 255));
    std::string heard;
    float mx = 0, my = 0;
    POINT menu{};
    Events events;
    events.move = [&](float x, float y) { heard += "move "; mx = x; my = y; };
    events.press = [&](float, float) { heard += "press "; };
    events.release = [&](float, float) { heard += "release "; };
    events.leave = [&] { heard += "leave "; };
    events.menu = [&](int x, int y) { heard += "menu "; menu = { x, y }; };
    std::string behind;
    events.darkBehind = [&](bool dark) { behind += dark ? "dark " : "light "; };
    Stage stage(backdrop, area, events);
    const float s = stage.window.pxPerDip();
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;

    int good = 0;
    std::string shown;
    Frame f;
    for (const Probe& p : kProbes) {
        if (shown != p.shot) {
            shown = p.shot;
            Scene sc = scene(shotNamed(p.shot));
            f = sc.f;
            stage.show(sc);
            pump(450);
            if (!onlyOurs(backdrop, area)) return 1;
        }
        const float x = (p.edge < 0 ? f.left : p.edge > 0 ? f.left + f.w : f.left + f.w / 2) + p.dx;
        const POINT at{ middle + std::lround(x * s), std::lround(p.y * s) };
        const HWND found = WindowFromPoint(at);
        const bool ours = found == stage.window.input(), ok = ours ? p.ours : !p.ours && found == backdrop;
        good += ok;
        printf("%-4s %-13s %-28s (%4ld,%3ld) -> %s\n", ok ? "ok" : "FAIL", p.shot, p.what, at.x, at.y,
            ours ? "island" : found == backdrop ? "window below" : "something else");
    }
    printf("hit test: %d of %zu points right\n", good, std::size(kProbes));

    // two shapes faster than the region follows them: once still, it must be the second one exactly
    Scene first = scene(shotNamed("slim-wave")), second = scene(shotNamed("large-wave"));
    stage.show(first);
    stage.show(second);
    pump(450);
    const bool settled = WindowFromPoint({ middle, std::lround(150 * s) }) == stage.window.input();
    printf("region after a quick change: %s\n", settled ? "ok" : "FAIL, still the old shape");

    // the callbacks, with messages posted to our own window: the real mouse is not touched
    Scene sc = scene(shotNamed("slim-wave"));
    stage.show(sc);
    pump(450);
    RECT r;
    GetWindowRect(stage.window.input(), &r);
    heard.clear();
    for (UINT m : { WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONUP }) PostMessageW(stage.window.input(), m, 0, MAKELPARAM(40, 12));
    pump(200);
    const bool wired = heard.find("move ") != std::string::npos && heard.find("press release menu ") != std::string::npos &&
        heard.find("leave ") != std::string::npos && std::fabs(mx - (r.left + 40 - middle) / s) < .01f && std::fabs(my - (r.top + 12) / s) < .01f &&
        menu.x == r.left + 40 && menu.y == r.top + 12;
    printf("callbacks: %s| move at (%.2f, %.2f) DIP, menu at (%ld, %ld) px: %s\n", heard.c_str(), mx, my, menu.x, menu.y, wired ? "ok" : "FAIL");
    // the window behind (our backdrop) turns dark and light again: noticed within the once-a-second look
    for (COLORREF c : { RGB(30, 30, 32), RGB(255, 255, 255) }) {
        paintBackdrop(backdrop, c);
        stage.show(first);
        pump(1600);
    }
    const bool noticed = behind == "light dark light ";
    printf("behind the pill: %s: %s\n", behind.c_str(), noticed ? "ok" : "FAIL");
    // A pill that shrinks from under a resting pointer keeps that one spot as part of the input window. Once the
    // pointer has left, the spot must go too, or a click there never reaches the window below.
    Scene wide = scene(shotNamed("slim-lyrics"));
    stage.show(wide);
    pump(450);
    const POINT spot{ middle - std::lround(150 * s), std::lround(30 * s) };   // inside the 420 DIP pill, outside the 193 one
    cursorAt = spot;
    void* const real = redirect("GetCursorPos", (void*)cursorStub);
    GetWindowRect(stage.window.input(), &r);
    SendMessageW(stage.window.input(), WM_MOUSEMOVE, 0, MAKELPARAM(spot.x - r.left, spot.y - r.top));
    stage.window.update(first.f);   // the pointer rests, the pill shrinks to the wave
    pump(450, WM_MOUSELEAVE);       // the real pointer is elsewhere, so Windows says "left" at once: not yet
    const bool keptUnder = WindowFromPoint(spot) == stage.window.input();
    cursorAt.y += 300;              // now it jumps away, and the shape does not change again
    SendMessageW(stage.window.input(), WM_MOUSELEAVE, 0, 0);
    pump(450);
    const bool givenBack = WindowFromPoint(spot) == backdrop;
    redirect("GetCursorPos", real);
    printf("resting pointer, pill shrunk: the spot is %s; after the pointer left it belongs to %s: %s\n", keptUnder ? "kept" : "NOT kept",
        givenBack ? "the window below" : "the island", keptUnder && givenBack ? "ok" : "FAIL");
    return focusKept() && wired && settled && noticed && keptUnder && givenBack && good == (int)std::size(kProbes) ? 0 : 1;
}

// ---------- moving frames ----------
static Frame between(const Frame& a, const Frame& b, float t) {
    Frame f = b;
    for (float Frame::* m : { &Frame::left, &Frame::top, &Frame::w, &Frame::h, &Frame::rTop, &Frame::rBottom, &Frame::p, &Frame::lm, &Frame::ly, &Frame::split })
        f.*m = a.*m + (b.*m - a.*m) * t;
    for (Layer Frame::* m : { &Frame::largeMusic, &Frame::largeClaude, &Frame::slimMusic, &Frame::slimClaude, &Frame::slimNone, &Frame::shared }) {
        (f.*m).opacity = (a.*m).opacity + ((b.*m).opacity - (a.*m).opacity) * t;
        (f.*m).blur = (a.*m).opacity > 0 || (b.*m).opacity > 0 ? (1 - (f.*m).opacity) * 6 : 0;
    }
    return f;
}
static void animate(Frame& f, double seconds) {   // a playing song: the wave, the position, a long title
    for (int i = 0; i < 6; i++) f.bars[i] = .15f + .8f * (float)std::fabs(std::sin(seconds * (5 + i * 1.3) + i));
    f.pos = 40 + seconds;
    f.now = 1000 + seconds;
    f.marquee = (float)seconds;
}
static double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return (double)t.QuadPart / per.QuadPart;
}
// Sleeps for that long, waking only for messages.
static void idle(HANDLE timer, double ms) {
    const LARGE_INTEGER due{ .QuadPart = -(LONGLONG)(std::max(ms, 0.) * 10000) };
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (MsgWaitForMultipleObjects(1, &timer, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0) return;
    }
}
static double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[(size_t)((v.size() - 1) * p)];
}

// ---------- when the island goes back on top ----------
// What lies over it is a window of a real second process: this program again, started with --other. Several islands
// stand side by side, each on an axis of its own, so that the ten-second cases run at the same time.

// render_demo --other <kind> <left> <top> <right> <bottom>
//   bar       a topmost window that never takes activation, as a screen-sharing toolbar
//   stubborn  the same, putting itself back on top five times a second
//   cloaked   the same, but cloaked (visible to Windows, not to anyone), and a second one that is never shown
//   owned     a popup owned, through a window in between, by a hidden window that stands for the window in front
//   menu      a native menu, held open
//   menumode  a bar, while the same thread holds a menu open 300 px further down
static int other(const std::wstring& kind, const RECT& r) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetTimer(nullptr, 0, 40000, [](HWND, UINT, UINT_PTR, DWORD) { ExitProcess(0); });   // never outlive a test that died
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = CreateSolidBrush(RGB(90, 140, 200));
    wc.lpszClassName = L"IslandOther";
    RegisterClassW(&wc);
    wc.lpszClassName = L"IslandOtherFront";
    RegisterClassW(&wc);
    auto make = [&](const wchar_t* cls, HWND owner) {
        return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls, L"other", WS_POPUP,
            r.left, r.top, r.right - r.left, r.bottom - r.top, owner, nullptr, wc.hInstance, nullptr);
    };
    if (kind != L"menu") {
        const HWND h = make(L"IslandOther", kind == L"owned" ? make(L"STATIC", make(L"IslandOtherFront", nullptr)) : nullptr);
        const BOOL cloak = kind == L"cloaked";
        DwmSetWindowAttribute(h, DWMWA_CLOAK, &cloak, sizeof cloak);
        if (cloak) make(L"IslandOtherFront", nullptr);
        SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (kind == L"stubborn") SetTimer(h, 1, 200, [](HWND w, UINT, UINT_PTR, DWORD) {
            SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        });
    }
    if (kind == L"menu" || kind == L"menumode") {
        const HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, L"a menu of another program");
        AppendMenuW(menu, MF_STRING, 2, L"with a second line");
        TrackPopupMenu(menu, TPM_CENTERALIGN | TPM_NOANIMATION | TPM_RETURNCMD | TPM_NONOTIFY, (r.left + r.right) / 2,
            r.top + (kind == L"menumode" ? 300 : 0), 0, make(L"IslandOtherFront", nullptr), nullptr);
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    return 0;
}

// The second process and its window. It is ended, and so its windows are closed, when this goes.
struct Other {
    PROCESS_INFORMATION process{};
    bool menu = false;
    void start(const std::wstring& kind, const RECT& r) {
        menu = kind == L"menu";
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring line = L"render_demo --other " + kind;
        for (LONG v : { r.left, r.top, r.right, r.bottom }) line += L" " + std::to_wstring(v);
        STARTUPINFOW how{ sizeof how };
        how.dwFlags = STARTF_FORCEOFFFEEDBACK;
        if (!CreateProcessW(self, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &process)) abort();
        children.push_back(process.dwProcessId);
    }
    void end() {
        if (!process.hProcess) return;
        TerminateProcess(process.hProcess, 0);
        WaitForSingleObject(process.hProcess, 5000);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        process = {};
    }
    ~Other() { end(); }
    HWND find(const wchar_t* cls, bool shown) const {
        for (HWND h = nullptr; process.hProcess && (h = FindWindowExW(nullptr, h, cls, nullptr)) != nullptr;) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == process.dwProcessId && (!shown || IsWindowVisible(h))) return h;
        }
        return nullptr;
    }
    HWND window() const { return find(menu ? L"#32768" : L"IslandOther", true); }   // the one over the island
};

// The island is tested through what it calls, answered from here: where its axis is, which window is in front, its
// hook for a change of that window, and every SetWindowPos that touches the window order.
static int shift;   // px from the screen's middle to the axis of the island being made or refreshed
static int (WINAPI* realMetrics)(int);
static int WINAPI metricsStub(int index) { return realMetrics(index) + (index == SM_CXSCREEN ? 2 * shift : 0); }
static HWND inFront;
static HWND WINAPI frontStub() { return inFront; }
static WINEVENTPROC frontChanged;
static HWINEVENTHOOK (WINAPI* realHook)(DWORD, DWORD, HMODULE, WINEVENTPROC, DWORD, DWORD, DWORD);
static HWINEVENTHOOK WINAPI hookStub(DWORD a, DWORD b, HMODULE m, WINEVENTPROC f, DWORD pid, DWORD thread, DWORD flags) {
    frontChanged = f;
    return realHook(a, b, m, f, pid, thread, flags);
}
static std::vector<HWND> reordered;
static BOOL (WINAPI* realSetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL WINAPI setWindowPosStub(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (!(flags & SWP_NOZORDER)) reordered.push_back(h);
    return realSetWindowPos(h, after, x, y, cx, cy, flags);
}

// One island on an axis of its own, x DIP from the screen's middle. Nothing is drawn: shape and order are tested.
// ponytail: the axes below need a screen 1536 DIP wide, this PC's; on a narrower one the islands cover each other
struct Isle {
    int dx, middle;
    std::unique_ptr<Window> window;
    float s;
    Frame f;
    Isle(int x, const char* shot) : dx(std::lround(x * (GetDpiForSystem() / 96.f))) {   // not x * the unsigned DPI
        shift = dx;
        window = std::make_unique<Window>(Events{});
        middle = GetSystemMetrics(SM_CXSCREEN) / 2;
        shift = 0;
        s = window->pxPerDip();
        show(shot);
    }
    void show(const char* shot) {
        f = scene(shotNamed(shot)).f;
        window->update(f);
    }
    POINT point(float x, float y) const { return { middle + std::lround(x * s), std::lround(y * s) }; }
    RECT across(int left, int top, int right, int bottom) const { return { middle + left, top, middle + right, bottom }; }
    bool under(HWND h, POINT p) const { return WindowFromPoint(p) == h && isAbove(h, window->input()) && isAbove(h, window->picture()); }
    bool over(HWND h, POINT p) const { return WindowFromPoint(p) == window->input() && !isAbove(h, window->input()) && !isAbove(h, window->picture()); }
    int reorders() const {
        return (int)std::count_if(reordered.begin(), reordered.end(), [&](HWND h) { return h == window->input() || h == window->picture(); });
    }
};

// When something came to lie over an island, and when the island was back on top of it. Seconds.
struct Cover {
    double shown = -1, back = -1;
    void look(double t, const Isle& i, HWND h, POINT p) {
        if (!h) return;
        if (shown < 0) shown = t;
        if (back < 0 && i.over(h, p)) back = t;
    }
};
static bool report(const char* what, bool ok, const std::string& detail = {}) {
    printf("%-4s %s%s%s\n", ok ? "ok" : "FAIL", what, detail.empty() ? "" : ": ", detail.c_str());
    return ok;
}
static std::string took(const Cover& c) {
    char text[64];
    if (c.back < 0) return "never back on top";
    snprintf(text, sizeof text, "back on top after %.2f s", c.back - c.shown);
    return text;
}
// 9.95: the window is seen up to one sample after it has shown
static bool inTime(const char* what, const Cover& c) {
    return report(what, c.shown >= 0 && c.back >= 0 && c.back - c.shown >= 9.95 && c.back - c.shown <= 11.5, took(c));
}

// Calls step(seconds from now) every few ms for that long, also from inside a menu's own message loop.
static std::function<void()> ticking;
static void during(double length, const std::function<void(double)>& step) {
    const double start = seconds();
    ticking = [&] { step(seconds() - start); };
    const UINT_PTR id = SetTimer(nullptr, 0, 20, [](HWND, UINT, UINT_PTR, DWORD) { ticking(); });
    while (seconds() - start < length) pump(50);
    KillTimer(nullptr, id);
}

static HWND menuOwner;
static POINT menuAt;
static void CALLBACK openOwnMenu(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    const HMENU popup = CreatePopupMenu();
    AppendMenuW(popup, MF_STRING, 1, L"a menu of the island's own");
    TrackPopupMenu(popup, TPM_CENTERALIGN | TPM_RETURNCMD | TPM_NONOTIFY | TPM_NOANIMATION, menuAt.x, menuAt.y, 0, menuOwner, nullptr);
    DestroyMenu(popup);
}

// A toolbar over every look: the island is back after ten seconds, whatever else happens in between.
static bool toolbars() {
    Isle strip(-688, "strip"), large(-194, "large-wave"), circle(117, "circle"), modal(362, "slim-wave"), pushed(548, "strip"),
        slim(-503, "slim-wave");   // made last: the island that a change of the front window reaches
    pump(300);

    // the look itself, at the strip with nothing over it
    reordered.clear();
    const double began = seconds();
    for (int i = 0; i < 1000; i++) SendMessageW(strip.window->input(), WM_TIMER, 1, 0);
    const double micros = (seconds() - began) * 1000;
    int above = 0;
    for (HWND h = strip.window->input(); (h = GetWindow(h, GW_HWNDPREV)) != nullptr;) above++;
    printf("the look at the strip, past %d windows: %.1f us each\n", above, micros);
    bool ok = report("nothing over the strip, 1000 looks", strip.reorders() == 0, std::to_string(strip.reorders()) + " SetWindowPos on the window order");

    Other overStrip, overSlim, overLarge, overCircle, overModal, overPushed;
    overStrip.start(L"bar", strip.across(-50, 0, 50, 40));
    overSlim.start(L"bar", slim.across(-50, 0, 50, 60));
    overLarge.start(L"bar", large.across(-60, 50, 60, 150));
    const POINT onCircle = circle.point(circle.f.left + circle.f.w + 25.85f, 29.65f);   // only the circle, not the pill
    overCircle.start(L"bar", { onCircle.x - 20, onCircle.y - 20, onCircle.x + 20, onCircle.y + 20 });
    overModal.start(L"menumode", modal.across(-50, 0, 50, 60));
    overPushed.start(L"stubborn", pushed.across(-50, 0, 50, 40));
    reordered.clear();

    Cover onStrip, onSlim, onLarge, onRound, onModal;
    bool modalUnder = true, played = false, stays[3] = {};
    during(13, [&](double t) {
        onStrip.look(t, strip, overStrip.window(), strip.point(0, 2));
        onSlim.look(t, slim, overSlim.window(), slim.point(0, 30));
        onLarge.look(t, large, overLarge.window(), large.point(0, 90));
        onRound.look(t, circle, overCircle.window(), onCircle);
        if (const HWND h = overModal.window()) {
            onModal.look(t, modal, h, modal.point(0, 30));
            modalUnder = modalUnder && modal.under(h, modal.point(0, 30));
        }
        if (!played && onSlim.shown >= 0 && t - onSlim.shown > .1) {
            played = true;
            const HWND h = overSlim.window(), input = slim.window->input();
            const POINT p = slim.point(0, 30);
            frontChanged(nullptr, EVENT_SYSTEM_FOREGROUND, h, OBJID_WINDOW, CHILDID_SELF, 0, 0);
            stays[0] = slim.under(h, p);
            shift = slim.dx;
            SendMessageW(input, WM_DISPLAYCHANGE, 32, 0);
            shift = 0;
            stays[1] = slim.under(h, p);
            SendMessageW(input, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
            stays[2] = slim.under(h, p);
        }
    });
    ok = inTime("a toolbar over the strip", onStrip) && ok;
    ok = inTime("a toolbar over the slim pill", onSlim) && ok;
    ok = inTime("a toolbar over the large look", onLarge) && ok;
    ok = inTime("a toolbar over the circle", onRound) && ok;
    ok = report("a change of the front window does not put the island on top", stays[0]) && ok;
    ok = report("neither does a display change", stays[1]) && ok;
    ok = report("nor a restarted Explorer", stays[2]) && ok;
    ok = report("a window of a thread in menu mode stays on top", onModal.shown >= 0 && 13 - onModal.shown >= 11.5 && modalUnder && onModal.back < 0,
        took(onModal)) && ok;
    ok = report("a toolbar that comes straight back: the island goes up once, then counts again", overPushed.window() && pushed.reorders() == 2,
        std::to_string(pushed.reorders()) + " SetWindowPos on the window order in 13 s") && ok;
    return ok;
}

// Menus and popups stay on top however long they are open, and nothing that does not count moves the island.
static bool menus() {
    Isle native(-552, "slim-wave"), owned(-136, "slim-wave"), again(176, "slim-wave"), mine(392, "slim-wave"), beside(600, "slim-wave");
    pump(300);
    Other nativeMenu, popup, first, underMine, aside, unseen;
    nativeMenu.start(L"menu", native.across(-50, 20, 50, 70));
    popup.start(L"owned", owned.across(-60, 20, 60, 70));
    first.start(L"bar", again.across(-50, 0, 50, 60));
    underMine.start(L"bar", mine.across(-50, 0, 50, 60));
    aside.start(L"bar", beside.across(125, 14, 185, 60));   // beside the pill, which ends 121 px from the axis
    unseen.start(L"cloaked", beside.across(-50, 0, 50, 60));
    reordered.clear();

    // open for 15 s, and meanwhile the island goes large, slim again and through a display change
    struct Held { double shown = -1; int step = 0, reorders = -1; bool under = true, large = false; };
    Held held[2];
    auto hold = [&](Held& k, Isle& i, Other& o, double t) {
        const HWND h = o.window();
        if (!h) return;
        if (k.shown < 0) k.shown = t;
        const double age = t - k.shown;
        if (k.step == 0 && age > 3) { i.show("large-wave"); k.step = 1; }
        else if (k.step == 1 && age > 5) { k.large = WindowFromPoint(i.point(0, 150)) == i.window->input(); i.show("slim-wave"); k.step = 2; }
        else if (k.step == 2 && age > 7) {
            shift = i.dx;
            SendMessageW(i.window->input(), WM_DISPLAYCHANGE, 32, 0);
            shift = 0;
            k.step = 3;
        }
        k.under = k.under && i.under(h, i.point(0, 30));
        if (age > 15) {
            k.reorders = i.reorders();
            o.end();
        }
    };

    Cover one, two, bar;
    double gone = -1, closed = -1;
    bool second = false, opened = false, ownOnTop = true;
    int ownSamples = 0;
    during(23, [&](double t) {
        if (const HWND h = popup.find(L"IslandOtherFront", false)) inFront = h;
        hold(held[0], native, nativeMenu, t);
        hold(held[1], owned, popup, t);

        // gone after 9 s, and a new one 1.5 s later: more than one look apart, so the count starts again
        if (gone < 0) {
            one.look(t, again, first.window(), again.point(0, 30));
            if (one.shown >= 0 && t - one.shown >= 9) {
                first.end();
                gone = t;
            }
        } else if (!second && t - gone >= 1.5) {
            second = true;
            first.start(L"bar", again.across(-50, 0, 50, 60));
        } else if (second) two.look(t, again, first.window(), again.point(0, 30));

        // a toolbar, and from its 8th second to its 15th our own menu over the pill
        bar.look(t, mine, underMine.window(), mine.point(0, 30));
        if (!opened && bar.shown >= 0 && t - bar.shown >= 8) {
            opened = true;
            menuOwner = mine.window->input();
            menuAt = mine.point(0, 16);
            SetTimer(nullptr, 0, 10, openOwnMenu);
        } else if (opened && closed < 0) {
            wchar_t cls[16] = L"";
            GetClassNameW(WindowFromPoint({ menuAt.x, menuAt.y + 12 }), cls, 16);
            if (!wcscmp(cls, L"#32768")) ownSamples++;
            else if (ownSamples) ownOnTop = false;
            if (t - bar.shown >= 15) {
                closed = t;
                EndMenu();
            }
        }
    });

    bool ok = true;
    const char* const names[2] = { "a native menu of another program, open 15 s", "a popup owned by the window in front, open 15 s" };
    for (int i = 0; i < 2; i++) {
        const Held& k = held[i];
        ok = report(names[i], k.shown >= 0 && k.reorders >= 0 && k.under, k.under ? "stayed on top and clickable" : "the island got over it") && ok;
        ok = report("  meanwhile the island went slim, large, slim and changed display, still under it", k.large && k.under && k.reorders == 0,
            std::to_string(k.reorders) + " SetWindowPos on the window order") && ok;
    }
    ok = report("a toolbar gone after 9 s: the island did not come up for it", one.shown >= 0 && gone >= 0 && one.back < 0, took(one)) && ok;
    ok = inTime("a new one: counted from the start", two) && ok;
    char detail[96];
    snprintf(detail, sizeof detail, "open %d samples, island back %.2f s after it closed", ownSamples, bar.back - closed);
    ok = report("our own menu over a toolbar stays on top, the island comes back only once it is closed",
        ownSamples > 100 && ownOnTop && closed >= 0 && bar.back >= closed && bar.back - closed <= 1.5, detail) && ok;
    DWORD cloaked = 0;
    const HWND hidden = unseen.window();
    DwmGetWindowAttribute(hidden, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    ok = report("a window beside the pill, a cloaked and a hidden one over it, 23 s", hidden && cloaked && aside.window() && beside.reorders() == 0,
        std::to_string(beside.reorders()) + " SetWindowPos on the window order") && ok;
    return ok;
}

static bool onTop() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // the axes are scaled before an island is made
    realMetrics = (decltype(realMetrics))redirect("GetSystemMetrics", (void*)metricsStub);
    realHook = (decltype(realHook))redirect("SetWinEventHook", (void*)hookStub);
    realSetWindowPos = (decltype(realSetWindowPos))redirect("SetWindowPos", (void*)setWindowPosStub);
    bool ok = toolbars();
    void* const realFront = redirect("GetForegroundWindow", (void*)frontStub);
    ok = menus() && ok;
    redirect("GetForegroundWindow", realFront);
    redirect("GetSystemMetrics", (void*)realMetrics);
    redirect("SetWinEventHook", (void*)realHook);
    redirect("SetWindowPos", (void*)realSetWindowPos);
    return focusKept() && ok;
}

// Which graphics adapters this program has memory on, and whether any NVIDIA code is loaded in it.
static bool nvidiaUntouched() {
    HMODULE modules[1024];
    DWORD bytes = 0;
    std::string nv;
    EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes);
    const DWORD count = std::min<DWORD>(bytes / sizeof(HMODULE), 1024);
    for (DWORD i = 0; i < count; i++) {
        char name[MAX_PATH] = "";
        GetModuleBaseNameA(GetCurrentProcess(), modules[i], name, MAX_PATH);
        if (!_strnicmp(name, "nv", 2)) nv += std::string(name) + " ";
    }
    printf("modules loaded: %lu, of them NVIDIA's: %s\n", count, nv.empty() ? "none" : nv.c_str());

    PDH_HQUERY query;
    PDH_HCOUNTER counter;
    PdhOpenQueryW(nullptr, 0, &query);
    const std::wstring path = L"\\GPU Process Memory(pid_" + std::to_wstring(GetCurrentProcessId()) + L"_*)\\Total Committed";
    DWORD size = 0, items = 0;
    std::vector<BYTE> buffer;
    if (PdhAddEnglishCounterW(query, path.c_str(), 0, &counter) == ERROR_SUCCESS && PdhCollectQueryData(query) == ERROR_SUCCESS &&
        PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &size, &items, nullptr) == PDH_MORE_DATA) {
        buffer.resize(size);
        PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &size, &items, (PDH_FMT_COUNTERVALUE_ITEM_W*)buffer.data());
    } else items = 0;

    // only now: listing the adapters is not part of what is being measured
    com_ptr<IDXGIFactory1> factory;
    winrt::check_hresult(CreateDXGIFactory1(__uuidof(IDXGIFactory1), factory.put_void()));
    bool onNvidia = false;
    com_ptr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, adapter.put()) != DXGI_ERROR_NOT_FOUND; i++, adapter = nullptr) {
        DXGI_ADAPTER_DESC1 d{};
        adapter->GetDesc1(&d);
        wchar_t luid[40];
        swprintf_s(luid, L"luid_0x%08lX_0x%08lX", (unsigned long)d.AdapterLuid.HighPart, d.AdapterLuid.LowPart);
        long long used = -1;
        for (DWORD k = 0; k < items; k++) {
            const auto& item = ((PDH_FMT_COUNTERVALUE_ITEM_W*)buffer.data())[k];
            if (StrStrIW(item.szName, luid)) used = std::max(used, 0ll) + item.FmtValue.largeValue;
        }
        printf("adapter %-40ls vendor %04X: %s", d.Description, d.VendorId, used < 0 ? "not opened by this program\n" : "");
        if (used >= 0) printf("%lld KB committed by this program\n", used / 1024);
        if (d.VendorId == 0x10DE && used >= 0) onNvidia = true;
    }
    PdhCloseQuery(query);
    return nv.empty() && !onNvidia;
}

// Every look in turn with the song playing, changes at the screen's own rate.
static int demo(double length) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    watchFocus();
    Stage stage(nullptr, Stage::top(680, 360));
    const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    const char* const order[] = { "strip", "slim-wave", "large-wave", "large-lyrics", "slim-lyrics", "circle", "claude-needs", "claude-large-needs" };
    Scene sc = scene(shotNamed("strip"));
    stage.show(sc);
    Content content = sc.c;
    Frame from = sc.f;
    std::vector<double> work, gap;
    const double start = seconds();
    int opened = 0;
    for (size_t step = 1; seconds() - start < length; step++) {
        const Scene next = scene(shotNamed(order[step % std::size(order)]));
        if (next.f.look == Look::Large) opened++;
        const double began = seconds();
        double last = 0;
        for (float t = 0; t < 1;) {   // 400 ms from the last look to the next, one frame per composition
            DwmFlush();
            const double now = seconds();
            t = std::min(1.f, (float)((now - began) / .4));
            Frame f = between(from, next.f, t);
            animate(f, now - start);
            stage.window.update(f);
            stage.renderer.draw(f, content);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            work.push_back((seconds() - now) * 1000);
            if (last > 0) gap.push_back((now - last) * 1000);
            last = now;
        }
        from = next.f;
        for (const double until = seconds() + 2; seconds() < until && seconds() - start < length;) {   // held, 30 times a second
            Frame f = from;
            animate(f, seconds() - start);
            stage.window.update(f);
            stage.renderer.draw(f, content);
            idle(timer, 1000. / 30);
        }
    }
    PROCESS_MEMORY_COUNTERS_EX2 memory{};
    memory.cb = sizeof memory;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory, sizeof memory);
    printf("after %.0f s (%d openings): private working set %.1f MB, private bytes %.1f MB\n", seconds() - start, opened,
        memory.PrivateWorkingSetSize / 1048576., memory.PrivateUsage / 1048576.);
    int late = 0;
    for (double g : gap) late += g > 12.5;
    printf("changing frames: %zu, our work per frame median %.2f ms, 95%% %.2f ms, worst %.2f ms\n", work.size(), percentile(work, .5), percentile(work, .95), percentile(work, 1));
    printf("time between them: median %.2f ms, 95%% %.2f ms, worst %.2f ms, %d of %zu a composition late (over 12.5 ms)\n",
        percentile(gap, .5), percentile(gap, .95), percentile(gap, 1), late, gap.size());
    const bool kept = focusKept(), clean = nvidiaUntouched();
    return kept && clean ? 0 : 1;
}

// Resting against the wave moving at 30 Hz, turn about, for this program and for Windows' compositor (dwm).
static int cpu() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Stage stage(nullptr, Stage::top(680, 360));
    const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    Scene sc = scene(shotNamed("slim-wave"));
    stage.show(sc);
    idle(timer, 2000);
    PDH_HQUERY query;
    PDH_HCOUNTER dwm;
    PdhOpenQueryW(nullptr, 0, &query);
    if (PdhAddEnglishCounterW(query, L"\\Process(dwm)\\% Processor Time", 0, &dwm) != ERROR_SUCCESS) return 1;
    auto own = [] {   // seconds of processor time of this program
        FILETIME made, ended, kernel, user;
        GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
        return ((double)kernel.dwLowDateTime + user.dwLowDateTime + 4294967296. * (kernel.dwHighDateTime + user.dwHighDateTime)) * 1e-7;
    };
    double sum[2][2] = {};
    const double phase = 8;
    for (int i = 0; i < 6; i++) {
        const bool moving = i & 1;
        PdhCollectQueryData(query);
        const double before = own(), start = seconds();
        ULONG64 cycles0 = 0, cycles1 = 0;
        QueryProcessCycleTime(GetCurrentProcess(), &cycles0);
        int drawn = 0;
        while (seconds() - start < phase) {
            if (!moving) { idle(timer, (phase - (seconds() - start)) * 1000); continue; }
            Frame f = sc.f;
            animate(f, seconds() - start);
            stage.window.update(f);
            stage.renderer.draw(f, sc.c);
            drawn++;
            idle(timer, (drawn / 30. - (seconds() - start)) * 1000);
        }
        const double mine = (own() - before) / (seconds() - start) * 100;
        QueryProcessCycleTime(GetCurrentProcess(), &cycles1);
        PDH_FMT_COUNTERVALUE v{};
        PdhCollectQueryData(query);
        PdhGetFormattedCounterValue(dwm, PDH_FMT_DOUBLE, nullptr, &v);
        sum[moving][0] += mine / 3;
        sum[moving][1] += v.doubleValue / 3;
        printf("%-4s %.0f s, %3d frames: this program %5.2f %% of one core (%.1f M cycles), dwm %5.2f %%\n",
            moving ? "wave" : "rest", phase, drawn, mine, (cycles1 - cycles0) / 1e6, v.doubleValue);
    }
    PdhCloseQuery(query);
    printf("at rest: this program %.2f %% of one core, dwm %.2f %%\n", sum[0][0], sum[0][1]);
    printf("wave at 30 Hz: this program %.2f %%, dwm %.2f %%, of it extra %.2f %%: together %.2f %% of one core\n",
        sum[1][0], sum[1][1], sum[1][1] - sum[0][1], sum[1][0] + sum[1][1] - sum[0][1]);
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    if (argc > 6 && !wcscmp(argv[1], L"--other")) return other(argv[2], { _wtoi(argv[3]), _wtoi(argv[4]), _wtoi(argv[5]), _wtoi(argv[6]) });
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (argc > 1 && !wcscmp(argv[1], L"--check")) {
        const int shapes = check();
        return sparkCheck() && !shapes ? 0 : 1;
    }
    if (argc > 1 && !wcscmp(argv[1], L"--signs")) return signs();
    if (argc > 2 && !wcscmp(argv[1], L"--shots")) return shots(argv[2]);
    if (argc > 2 && !wcscmp(argv[1], L"--spark")) return spark(argv[2]);
    if (argc > 2 && !wcscmp(argv[1], L"--centre")) return centre(argv[2]);
    if (argc > 2 && !wcscmp(argv[1], L"--split")) return split(argv[2]);
    if (argc > 1 && !wcscmp(argv[1], L"--hit")) {
        const int probes = hits();
        return onTop() && !probes ? 0 : 1;
    }
    if (argc > 2 && !wcscmp(argv[1], L"--demo")) return demo(_wtof(argv[2]));
    if (argc > 1 && !wcscmp(argv[1], L"--cpu")) return cpu();
    printf("usage: render_demo --check | --signs | --shots <folder> | --spark <png> | --centre <png> | --split <png> | --hit | --demo <seconds> | --cpu\n");
    return 2;
}
