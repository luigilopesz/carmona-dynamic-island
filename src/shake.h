// When the pointer is being shaken, and how large it is then: the Mac's "shake to locate", with its measured numbers
// (docs/research/mac-pointer.md), but for staying large 2 s. Time comes in as `now`, in seconds; nothing here knows Windows.
#pragma once
#include <deque>

class Shake {
public:
    // Times the normal pointer: the first size, what each further change of direction adds, and the largest.
    static constexpr float kFirst = 3, kMore = .5f, kLargest = 5;

    // The pointer is at x, y (screen pixels) and `scale` is its monitor's pixels per DIP. busy: a button is down, or a
    // program hides the pointer.
    void pointer(double x, double y, double scale, bool busy, double now);
    void reset();             // normal at once, everything forgotten
    float size(double now);   // 1 at rest; never above kLargest

private:
    struct Point { double x, y, t; };
    std::deque<Point> path_;    // the last second of it
    Point mark_{};              // where the last step ended
    double dx_ = 0, dy_ = 0;    // that step
    float from_ = 1, to_ = 1;   // the size is on its way from the one to the other since since_
    double since_ = 0, turned_ = 0;   // turned_: the last turn that counted
    double back_ = 0;                 // the last change of direction, counted or not
    bool shaking(double scale) const;
    float shown(double now) const;
    void aim(float size, double now);
};
