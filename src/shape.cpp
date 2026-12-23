#include "shape.h"
#include <algorithm>
#include <array>
#include <cmath>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "windowsapp.lib")

namespace shape {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kReach = 43.7 / 36.7;   // a neck reaches this far, from round end's middle to middle, in pill heights

struct P { double x, y; };
double lerp(double a, double b, double t) { return a + (b - a) * t; }
double unit(double v) { return std::clamp(v, 0.0, 1.0); }
// beside a card that has closed, pill and circle are of one piece: one middle line, and the circle comes out in full size
bool closed(const Frame& f) { return f.look == Look::Slim && f.h <= kClosed; }

void move(Path& path, P p) { path.push_back({ 'M', { (float)p.x, (float)p.y } }); }
void line(Path& path, P p) { path.push_back({ 'L', { (float)p.x, (float)p.y } }); }
void cubic(Path& path, P a, P b, P c) { path.push_back({ 'C', { (float)a.x, (float)a.y, (float)b.x, (float)b.y, (float)c.x, (float)c.y } }); }
void arc(Path& path, double rx, double ry, bool large, P to) { path.push_back({ 'A', { (float)rx, (float)ry, large ? 1.f : 0.f, 1, (float)to.x, (float)to.y } }); }
void close(Path& path) { path.push_back({ 'Z', {} }); }

// Apple's continuous corner, in units of R: [from the side edge, from the top edge]
constexpr P kCont[12] = { { 1.52866483, 0 }, { 1.08849323, 0 }, { .86840689, 0 }, { .66993427, .065496 }, { .63149399, .074911 }, { .37282392, .16905899 },
    { .16906013, .37282401 }, { .07491176, .63149399 }, { .065496, .66993427 }, { 0, .86840701 }, { 0, 1.08849299 }, { 0, 1.52866483 } };

using Corner = std::array<P, 12>;

// A side too short for the continuous corner blends into a plain quarter circle cut into the same segments.
Corner corner(double R, double availX, double availY, double X, double Y, double sx, double sy) {
    const double h30 = 4.0 / 3 * std::tan(kPi / 24), c30 = std::cos(kPi / 6);
    const P circ[12] = { { 1, 0 }, { 1 - h30, 0 }, { .5 + h30 * c30, 1 - c30 - h30 / 2 }, { .5, 1 - c30 }, { .5, 1 - c30 }, { .5 - h30 * c30, 1 - c30 + h30 / 2 },
        { 1 - c30 + h30 / 2, .5 - h30 * c30 }, { 1 - c30, .5 }, { 1 - c30, .5 }, { 1 - c30 - h30 / 2, .5 + h30 * c30 }, { 0, 1 - h30 }, { 0, 1 } };
    R = std::max(0.0, std::min({ R, availX, availY }));
    const double k = R ? unit((std::min(availX, availY) / R - 1) / .52866483) : 0;
    Corner out;
    for (int i = 0; i < 12; i++) out[i] = { X + sx * R * lerp(circ[i].x, kCont[i].x, k), Y + sy * R * lerp(circ[i].y, kCont[i].y, k) };
    return out;
}

// sparkHalf's path ('M', 'L' and 'C') as the ends of short straight pieces, in device pixels
std::vector<P> pieces(const Path& path, double s) {
    std::vector<P> out;
    for (const Seg& g : path) {
        const float* v = g.v;
        if (g.op != 'C') { out.push_back({ v[0] * s, v[1] * s }); continue; }
        const P a = out.back();
        for (int i = 1; i <= 12; i++) {
            const double t = i / 12.0, u = 1 - t, b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
            out.push_back({ b0 * a.x + (b1 * v[0] + b2 * v[2] + b3 * v[4]) * s, b0 * a.y + (b1 * v[1] + b2 * v[3] + b3 * v[5]) * s });
        }
    }
    return out;
}

// The part of a pixel that lies under `x`, counted from its centre along a line's normal, whose components are
// a >= b >= 0: the area of a unit square on one side of a straight cut.
double under(double x, double a, double b) {
    const double outer = (a + b) / 2, inner = (a - b) / 2;
    if (x <= -outer) return 0;
    if (x >= outer) return 1;
    if (x < -inner) return (x + outer) * (x + outer) / (2 * a * b);
    if (x > inner) return 1 - (outer - x) * (outer - x) / (2 * a * b);
    return .5 + x / a;
}

Corner reversed(Corner c) { std::reverse(c.begin(), c.end()); return c; }

void seg(Path& path, const Corner& p) {
    line(path, p[0]); cubic(path, p[1], p[2], p[3]);
    line(path, p[4]); cubic(path, p[5], p[6], p[7]);
    line(path, p[8]); cubic(path, p[9], p[10], p[11]);
}

// capsule + circle joined by a liquid neck (metaball), as ONE outline; c2: the circle's middle. The circle may be
// stretched sideways about it: that keeps every tangent, so the neck still joins without a corner. In the middle the neck
// is as thick as Apple's at that distance; torn (frame.h) takes that away and then draws the two tips back.
Path neck(const Frame& f, double r2, double c2) {
    const double x = f.left, y = f.top, h = f.h, sx = f.stretch;
    const double r1 = h / 2, c1 = x + f.w - r1, d = c2 - c1, m = y + r1, v = .5;
    auto A = [](double n) { return std::acos(std::clamp(n, -1.0, 1.0)); };
    const double u1 = d < r1 + r2 ? A((r1 * r1 + d * d - r2 * r2) / (2 * r1 * d)) : 0;
    const double u2 = d < r1 + r2 ? A((r2 * r2 + d * d - r1 * r1) / (2 * r2 * d)) : 0;
    const double s = A((r1 - r2) / d), a1 = u1 + (s - u1) * v, a2 = kPi - u2 - (kPi - u2 - s) * v;
    const P p1{ c1 + r1 * std::cos(a1), r1 * std::sin(a1) }, p2{ c2 + r2 * std::cos(a2), r2 * std::sin(a2) };
    // the handles are short while the middles are close, but not beside an end larger than the circle: the drop would start
    // out of it with a corner
    const double k = std::min(v * 2.4, std::hypot(p1.x - p2.x, p1.y - p2.y) / (r1 + r2)) * std::min(1.0, 2 * d / (r1 + r2) + unit(r1 - r2));
    const P h1{ p1.x + k * r1 * std::sin(a1), p1.y - k * r1 * std::cos(a1) }, h2{ p2.x - k * r2 * std::sin(a2), p2.y + k * r2 * std::cos(a2) };
    const auto wide = [c2, sx](P a) { return P{ c2 + (a.x - c2) * sx, a.y }; };   // the circle's side of it
    const P q2 = wide(p2), g2 = wide(h2);
    // That one curve, cut at its middle; only the three middle points are squeezed to the axis to thin the waist.
    // The handles next to the pill and the circle never leave their tangents, so there is no corner however thin it gets.
    auto mid = [](P a, P b) { return P{ (a.x + b.x) / 2, (a.y + b.y) / 2 }; };
    const P in1 = mid(p1, h1), in2 = mid(g2, q2), e1 = mid(in1, mid(h1, g2)), e2 = mid(mid(h1, g2), in2), e = mid(e1, e2);
    const double u = d / (h * kReach), waist = h * std::pow(std::max(0.0, 1 - u * u), .6) * std::max(0.0, 1 - 2.0 * f.torn);
    const double thin = std::min(1.0, waist / std::max(2 * e.y, 1e-9));
    auto squeeze = [thin](P a) { return P{ a.x, a.y * thin }; };
    const P curve[7] = { p1, in1, squeeze(e1), squeeze(e), squeeze(e2), in2, q2 };
    // Torn: one tip on each side, from the round end to a point on the axis. Drawn back, it is the round end again.
    const bool torn = f.torn >= .5f;
    const double q = std::min(1.0, 2.0 * (1 - f.torn));
    const double arm1 = 4.0 / 3 * std::tan(a1 / 4) * r1, arm2 = 4.0 / 3 * std::tan((kPi - a2) / 4) * r2;
    auto from = [q](P round, P tip) { return P{ lerp(round.x, tip.x, q), lerp(round.y, tip.y, q) }; };
    const P t1 = from({ p1.x + arm1 * std::sin(a1), p1.y - arm1 * std::cos(a1) }, in1), t2 = from({ c1 + r1, arm1 }, { e1.x, 0 });
    const P end1 = from({ c1 + r1, 0 }, { e.x, 0 });
    const P s1 = from(wide({ p2.x - arm2 * std::sin(a2), p2.y + arm2 * std::cos(a2) }), in2), s2 = from(wide({ c2 - r2, arm2 }), { e2.x, 0 });
    const P end2 = from(wide({ c2 - r2, 0 }), { e.x, 0 });
    auto top = [m](P a) { return P{ a.x, m - a.y }; };
    auto foot = [m](P a) { return P{ a.x, m + a.y }; };

    // out of the line or into it the pill's far end keeps its own corners, which are not yet round
    const Path own = h < kPill ? squircle(f.left, f.top, f.w, f.h, std::max(0.f, f.rTop), std::max(0.f, f.rBottom)) : Path{};
    Path path;
    move(path, own.empty() ? P{ x + r1, y } : P{ own[24].v[4], own[24].v[5] });
    line(path, { c1, y });
    arc(path, r1, r1, false, top(p1));
    if (torn) {
        cubic(path, top(t1), top(t2), top(end1));
        cubic(path, foot(t2), foot(t1), foot(p1));
    } else {
        cubic(path, top(curve[1]), top(curve[2]), top(curve[3]));
        cubic(path, top(curve[4]), top(curve[5]), top(curve[6]));
        arc(path, r2 * sx, r2, a2 > kPi / 2, foot(q2));
        cubic(path, foot(curve[5]), foot(curve[4]), foot(curve[3]));
        cubic(path, foot(curve[2]), foot(curve[1]), foot(curve[0]));
    }
    arc(path, r1, r1, false, { c1, y + h });
    if (own.empty()) {
        line(path, { x + r1, y + h });
        arc(path, r1, r1, false, { x + r1, y });
    } else path.insert(path.end(), own.begin() + 13, own.end() - 1);   // bottom left and top left
    close(path);
    if (torn) {
        move(path, top(end2));
        cubic(path, top(s2), top(s1), top(q2));
        arc(path, r2 * sx, r2, a2 > kPi / 2, foot(q2));
        cubic(path, foot(s1), foot(s2), foot(end2));
        close(path);
    }
    return path;
}

}

// On a low pill as high as the pill. It shrinks away as the pill grows to the large one, though hardly for the little
// the pill bounces past its own height.
float circleRadius(const Frame& f) {
    if (f.h < kPill) return f.h / 2;
    if (closed(f)) return 18.35f;
    const double over = f.h - 36.7;
    return (float)(18.35 * unit(1 - over * unit(over / 4) / 30));
}

// On the pill's own middle line; beside a card that opens, on the line it had beside the pill.
float circleMiddle(const Frame& f) { return (closed(f) ? f.h : std::min(f.h, kPill)) / 2; }

Path squircle(float x, float y, float w, float h, float rTop, float rBottom) {
    const double at = (double)h * rTop / (rTop + rBottom ? rTop + rBottom : 1), ab = h - at, half = w / 2.0;
    const Corner tr = corner(rTop, half, at, (double)x + w, y, -1, 1), br = reversed(corner(rBottom, half, ab, (double)x + w, (double)y + h, -1, -1));
    const Corner bl = corner(rBottom, half, ab, x, (double)y + h, 1, -1), tl = reversed(corner(rTop, half, at, x, y, 1, 1));
    Path path;
    move(path, tr[0]);
    seg(path, tr); seg(path, br); seg(path, bl); seg(path, tl);
    close(path);
    return path;
}

Path outline(const Frame& f) {
    // on a pill lower than the full one the way to the circle is in proportion too, and it lies on the pill's middle line
    const float r2 = circleRadius(f), high = std::min(f.h, kPill), d = kFar * f.split * (high / kPill);
    const bool circle = d > 1 && r2 > 1;
    const double cx = (double)f.left + f.w - high / 2 + d, cy = (double)f.top + circleMiddle(f);
    // a neck while the two are near enough for one, and then while it tears; none reaches up a card that opens
    const float reaches = f.look == Look::Large ? 40.5f : kClosed;
    if (circle && f.h <= reaches && f.torn < 1 && (f.torn > 0 || cx - r2 - (f.left + f.w) < 7 * high / kPill)) return neck(f, r2, cx);
    Path path = squircle(f.left, f.top, f.w, f.h, std::max(0.f, f.rTop), std::max(0.f, f.rBottom));
    if (circle) {
        const double rx = r2 * f.stretch;   // wider than high on the way
        move(path, { cx - rx, cy });
        arc(path, rx, r2, true, { cx + rx, cy });
        arc(path, rx, r2, true, { cx - rx, cy });
        close(path);
    }
    return path;
}

Path sparkHalf(const Frame& f, int side) {
    const double i = .9, rt = std::max(0.f, f.rTop), rb = std::max(0.f, f.rBottom);
    const double at = f.h * rt / (rt + rb ? rt + rb : 1) - i, y = f.top + i;
    const double X = side < 0 ? f.left + i : (double)f.left + f.w - i;
    Path path;
    move(path, { 0, y });
    seg(path, corner(rt - i, f.w / 2 - i, std::max(0.0, at), X, y, side < 0 ? 1 : -1, 1));
    return path;
}

Light sparkLight(const Frame& f, float pxPerDip, const Spark& spark) {
    const double s = pxPerDip, thick = spark.line * s / 2, halo = spark.reach * s;
    const double reach = std::max(thick + 1, halo);   // no pixel farther from the line is touched
    const std::vector<P> line[2] = { pieces(sparkHalf(f, -1), s), pieces(sparkHalf(f, 1), s) };
    double x0 = 0, x1 = 0, y0 = line[0][0].y, y1 = y0, length[2] = {};
    for (int side = 0; side < 2; side++)
        for (size_t i = 0; i < line[side].size(); i++) {
            const P p = line[side][i];
            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
            if (i) length[side] += std::hypot(p.x - line[side][i - 1].x, p.y - line[side][i - 1].y);
        }
    Light out;
    out.left = (int)std::floor(x0 - reach);
    out.top = (int)std::floor(y0 - reach);
    out.width = (int)std::ceil(x1 + reach) - out.left;
    out.height = (int)std::ceil(y1 + reach) - out.top;
    out.way = (float)((length[0] + length[1]) / 2 / s);
    // each pixel once, by the piece nearest to it: no seam in the middle and nothing lit twice
    std::vector<int> slot((size_t)out.width * out.height, -1);
    std::vector<double> nearest;
    for (int side = 0; side < 2; side++) {
        double from = 0;
        for (size_t i = 1; i < line[side].size(); i++) {
            const P a = line[side][i - 1], b = line[side][i];
            const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
            if (len == 0) continue;
            const double major = std::max(std::fabs(dx), std::fabs(dy)) / len, minor = std::min(std::fabs(dx), std::fabs(dy)) / len;
            for (int y = (int)std::floor(std::min(a.y, b.y) - reach); y < std::max(a.y, b.y) + reach; y++)
                for (int x = (int)std::floor(std::min(a.x, b.x) - reach); x < std::max(a.x, b.x) + reach; x++) {
                    const double px = x + .5 - a.x, py = y + .5 - a.y, t = unit((px * dx + py * dy) / (len * len));
                    const double qx = px - t * dx, qy = py - t * dy, d = std::sqrt(qx * qx + qy * qy);   // hypot is slow
                    if (d >= reach) continue;
                    const int at = (y - out.top) * out.width + x - out.left;
                    if (slot[at] < 0) slot[at] = (int)out.pixels.size(), out.pixels.push_back({ at }), nearest.push_back(reach);
                    const int k = slot[at];
                    if (d >= nearest[k]) continue;
                    nearest[k] = d;
                    out.pixels[k].cover = (float)(under(thick - d, major, minor) - under(-thick - d, major, minor));
                    const double in = unit((halo - d) / std::max(halo - thick, 1.0));   // level under the line
                    out.pixels[k].glow = (float)(spark.glow * in * in);
                    out.pixels[k].along = (float)((from + t * len) / length[side]) * out.way;
                }
            from += len;
        }
    }
    return out;
}

// By how far `behind` the head: the line's head is soft over 6 DIP and full white behind it; the glow's is soft over 18,
// from 6 ahead, as light spills past what makes it. Both then fall in one curve, level at both ends, to nothing at .65 of
// the way further back. And by the place alone: all there up to .55 of the way, then one such fall to nothing at its end,
// the middle of the side. So the light melts away round the corner and is never seen to stop.
std::vector<uint32_t> sparkPicture(const Light& light, float t) {
    const float way = light.way, head = (1 - std::pow(std::max(0.f, 1 - t / .9f), 1.6f)) * 1.18f * way;
    const float opacity = (float)(unit(t / .1f) * unit((.9f - t) / .3f));
    std::vector<uint32_t> picture((size_t)light.width * light.height);
    auto soft = [](float x) { x = std::clamp(x, 0.f, 1.f); return x * x * (3 - 2 * x); };
    for (const auto& p : light.pixels) {   // white, premultiplied: all four channels alike
        const float behind = head - p.along, fall = 1 - soft((behind - 6) / (.65f * way));
        const float line = p.cover * soft(behind / 6) * fall, glow = p.glow * soft((behind + 6) / 18) * fall;
        const float side = std::clamp((p.along / way - .55f) / .45f, 0.f, 1.f);
        picture[p.at] = 0x01010101u * (uint32_t)std::lround(255 * opacity * (line + glow * (1 - line))
            * (1 - side) * (1 - side) * (1 - side) * (1 + 3 * side));
    }
    return picture;
}

winrt::com_ptr<ID2D1PathGeometry> geometry(ID2D1Factory* factory, const Path& path) {
    winrt::com_ptr<ID2D1PathGeometry> g;
    winrt::com_ptr<ID2D1GeometrySink> sink;
    winrt::check_hresult(factory->CreatePathGeometry(g.put()));
    winrt::check_hresult(g->Open(sink.put()));
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);   // the pill and a circle that still overlaps it make one shape
    bool open = false;
    for (const Seg& s : path) {
        const float* v = s.v;
        switch (s.op) {
        case 'M':
            if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->BeginFigure({ v[0], v[1] }, D2D1_FIGURE_BEGIN_FILLED);
            open = true;
            break;
        case 'L': sink->AddLine({ v[0], v[1] }); break;
        case 'C': sink->AddBezier({ { v[0], v[1] }, { v[2], v[3] }, { v[4], v[5] } }); break;
        case 'A':
            sink->AddArc({ { v[4], v[5] }, { v[0], v[1] }, 0, v[3] ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                v[2] ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL });
            break;
        case 'Z': sink->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; break;
        }
    }
    if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
    winrt::check_hresult(sink->Close());
    return g;
}

}
