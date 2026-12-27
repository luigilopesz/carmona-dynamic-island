#include "shake.h"
#include <algorithm>
#include <cmath>

namespace {
// Lengths are DIP, times seconds. Turn these if the owner's hand finds it too eager or too deaf.
constexpr double kWindow = 1;      // how far back a shake is looked for
constexpr double kRatio = 4;       // the way gone against the diagonal of the box it stays in (KDE and PowerToys: 4)
constexpr double kBox = 60;        // a smaller box is a tremble
constexpr double kSpeed = 450;     // DIP a second along that way: slower is a wiggle while reading
constexpr double kStep = 10;       // a change of direction is seen from steps this long
constexpr double kTurn = .22;      // a change of direction this soon after the one before is shaking (Mac: 0.10 to 0.25)
constexpr double kHold = 2;        // large for this long after the last of those: the owner's wish, the Mac shrinks at once
constexpr double kGrow = .08;      // each step smoothly, as agreed, where the Mac jumps
constexpr double kShrink = .12;    // Mac: 0.07 to 0.17, fastest first
}

void Shake::pointer(double x, double y, double scale, bool busy, double now) {
    if (busy) return reset();
    size(now);   // a shake that has run out is over before anything new is read
    // no oftener than a screen shows: a mouse of any rate reads the same
    if (!path_.empty() && now - path_.back().t < 1.0 / 70) return;
    if (path_.empty()) mark_ = { x, y, now }, dx_ = dy_ = 0;
    path_.push_back({ x, y, now });
    while (now - path_.front().t > kWindow) path_.pop_front();

    bool turn = false;
    const double sx = x - mark_.x, sy = y - mark_.y;
    if (std::hypot(sx, sy) >= kStep * scale) {
        if (sx * dx_ + sy * dy_ < 0) {   // back against the step before; round a circle it never is
            turn = now - back_ <= kTurn;
            back_ = now;
        }
        dx_ = sx, dy_ = sy, mark_ = { x, y, now };
    }
    if (to_ == 1) {
        if (!shaking(scale)) return;
        turned_ = now;
        aim(kFirst, now);
    } else if (turn) {
        turned_ = now;
        aim(std::min(to_ + kMore, kLargest), now);
    }
}

// Any stretch of the last second that goes far and stays in one place: what came before it does not count.
bool Shake::shaking(double scale) const {
    const Point& end = path_.back();
    double way = 0, left = end.x, right = end.x, top = end.y, bottom = end.y;
    for (size_t i = path_.size() - 1; i-- > 0;) {
        const Point& p = path_[i];
        way += std::hypot(path_[i + 1].x - p.x, path_[i + 1].y - p.y);
        left = std::min(left, p.x), right = std::max(right, p.x), top = std::min(top, p.y), bottom = std::max(bottom, p.y);
        const double box = std::hypot(right - left, bottom - top);
        if (box >= kBox * scale && way > kRatio * box && way >= kSpeed * scale * (end.t - p.t)) return true;
    }
    return false;
}

void Shake::reset() {
    path_.clear();
    from_ = to_ = 1;
}

void Shake::aim(float size, double now) {
    from_ = shown(now);
    to_ = size;
    since_ = now;
}

float Shake::shown(double now) const {
    const double u = std::clamp((now - since_) / (to_ > from_ ? kGrow : kShrink), 0.0, 1.0);
    return (float)(from_ + (to_ - from_) * u * (2 - u));
}

float Shake::size(double now) {
    if (to_ > 1 && now - turned_ > kHold) {
        aim(1, turned_ + kHold);
        path_.clear();
    }
    return shown(now);
}
