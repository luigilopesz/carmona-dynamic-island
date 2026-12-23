// A port of targets(), springs(), ramps(), hover() and the clocks of prototype/island-mockup.html.
#include "logic.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double Gap = 44.2;        // pill end to circle centre at rest
constexpr double PillH = 36.7, R = 18.35, Top = 11.3, LargeW = 408;
constexpr double Tremble = 4;       // a pointer that moved less than this has not moved
constexpr double Step = .004;       // the longest integration step, so motion does not depend on the frame rate
constexpr float Seen = .01f;        // the opacity from which a layer's controls can be clicked
constexpr double Closed = kClosed;  // see frame.h
constexpr double Again = 5;         // while a session waits for an answer: from the start of one spark to the next
constexpr double Late = .1;         // a spark more overdue than this starts now instead (the fade in is this long)

// response and damping of the four size changes (the mockup's numbers)
struct Feel { double response, damping; };
constexpr Feel Grow = {.52, .73}, GrowLarge = {.53, .76}, Shrink = {.52, .94}, ShrinkLarge = {.38, .98};
constexpr Feel Tuck = {.26, 1}, Back = {.4, Grow.damping};  // the wheel's own: into the line at once, and out of it again

// a length is at rest closer to its target than a hundredth of a DIP, a 0..1 value than a thousandth
constexpr double Rest[] = {.01, .01, .01, .01, .01, .001, .001, .001, .001, .01};

// content arrives blurred and unblurs; ms to full, speed going back
struct RampRate { double full, back; };
constexpr RampRate Rates[] = {{430, 2.5}, {430, 2.5}, {230, 1.25}, {230, 1.25}, {230, 1.25}, {150, 1.5}, {150, 1}, {430, 2.5}};
constexpr RampRate Reduced = {120, 1};
// the second circle's neck and stretch
constexpr double NeckHeld = PillH + 5.6;  // from the pill end's middle to the circle's: farther than this the neck breaks
// to break: the middle goes first (up to half of torn_, 20 ms), then the two tips draw back (35 ms)
constexpr double NeckPart = .04, NeckDraw = .07;
// coming back it mends by the distance: the most it may still be torn, the tips meeting before the middle fills
constexpr double NeckMet = PillH + 2.8, NeckWhole = PillH - 9;
constexpr double Stretched = .12;         // of the circle's width, for each whole way out
constexpr double StretchRate = 1.2;       // and it never changes faster than this a second

struct Point { double x, y; };
template <size_t N> double curve(double x, const Point (&p)[N]) {
    if (x <= p[0].x) return p[0].y;
    for (size_t i = 1; i < N; ++i)
        if (x <= p[i].x) return std::lerp(p[i - 1].y, p[i].y, (x - p[i - 1].x) / (p[i].x - p[i - 1].x));
    return p[N - 1].y;
}
// the iPhone's outline (median of each bar as a share of the tallest), breathing at six unrelated periods
constexpr double Outline[6] = {.63, .38, .81, .58, .47, .16};
constexpr double Period[6] = {1.7, 1.1, 2.1, 1.3, 1.9, 1.5};

constexpr double TitleRoom = LargeW - 106 - 105.3, TitleWait = 2.8, TitleSpeed = 31, TitleGap = 28;

// inside a box whose corners are circles of radius r (the capsule when r is half the height)
bool inBox(double x, double y, double left, double top, double w, double h, double r) {
    if (x < left || x > left + w || y < top || y > top + h) return false;
    double dx = std::max({left + r - x, x - (left + w - r), 0.0}), dy = std::max({top + r - y, y - (top + h - r), 0.0});
    return dx * dx + dy * dy <= r * r;
}

int rank(ClaudeState s) { return s == ClaudeState::Needs ? 0 : s == ClaudeState::Done ? 1 : 2; }

}  // namespace

Logic::Logic() {
    std::copy_n(Outline, 6, bars_);
    aim();
    for (auto& s : s_) s.x = s.to;
}

// ---------------------------------------------------------------- what comes in

void Logic::music(Music m, bool hasLyrics, double now) {
    advance(now);
    if (m != music_) {
        pos_ = posAt(now), posTime_ = now;
        const bool resumed = m == Music::Playing && music_ == Music::Paused;
        wake_ = resumed ? .25 : 0;  // the wave starts 250 ms after the release
        if (resumed || (m == Music::Paused && music_ == Music::Playing)) glyphAt_ = now;
        linger_ = m == Music::Paused && music_ == Music::Playing ? now + 30 : 0;
        music_ = m;
        if (m == Music::None && forced_ == Front::Music) forced_ = Front::None;  // no song any more: nothing is chosen
        if (m == Music::Playing)  // the song is on again: no question holds the pill against it
            for (auto& e : sessions_)
                if (e.takeUntil == Never) e.takeUntil = 0;
    }
    hasLyrics_ = hasLyrics;
    hover(now);
    aim();
}

void Logic::track(double pos, double dur, double now) {
    advance(now);
    dur_ = dur;
    // after a jump, what the player said before it took it does not move the dot back
    // ponytail: such a report is dropped, not kept. If Spotify refuses a jump and then says nothing, the dot stays where
    // it was put until its next report; keep the last one and take it at the deadline should that ever be seen.
    if (now < soughtUntil_ && std::abs(pos - posAt(now)) > 2) return;
    soughtUntil_ = 0;
    pos_ = pos, posTime_ = now;
}

void Logic::player(const Extras& e, double now) {
    advance(now);
    // "+" and check change places for a song just saved or removed; one that arrives saved simply has its check
    if ((extras_.saved == Saved::No && e.saved == Saved::Yes) || (extras_.saved == Saved::Yes && e.saved == Saved::No)) savedAt_ = now;
    // reported is a change to what was asked for: a report that still says the old state is none
    if (e.shuffle != extras_.shuffle && e.shuffle == shuffleAsked_) shuffleUntil_ = 0;
    if (e.loop != extras_.loop && e.loop == loopAsked_) loopUntil_ = 0;
    extras_ = e;
    dirty_ = true;
}

void Logic::newSong(double now) {
    advance(now);
    marqueeFrom_ = now;
    soughtUntil_ = 0;  // and so was a jump still waiting for its answer
    if (pressed_ == Control::Seek) pressed_ = Control::None;  // the hold was on the other song
}

void Logic::line(double now) {
    advance(now);
    lineAt_ = now;
}

double Logic::posAt(double now) const {
    const double p = std::max(0.0, pos_ + (music_ == Music::Playing ? now - posTime_ : 0));
    return dur_ > 0 ? std::min(p, dur_) : p;
}

double Logic::timeAt(double x) const {
    return std::clamp((x - target_.left - kBarLeft) / (kBarRight - kBarLeft), 0.0, 1.0) * dur_;
}

void Logic::sessions(const std::vector<Session>& list, bool claudeInFront, double now) {
    advance(now);
    std::vector<Tracked> next;
    bool changed = false;
    for (const Session& session : list) {
        const auto old = std::find_if(sessions_.begin(), sessions_.end(), [&](const Tracked& e) { return e.latest.id == session.id; });
        const bool known = old != sessions_.end();
        Tracked e = known ? *old : Tracked{};
        const bool moved = !known || e.latest.state != session.state;
        const bool entered = moved || e.latest.since != session.since;
        const Session* seen = known ? onScreen(*old) : nullptr;  // not an opened Done: that one has gone
        e.latest = session;
        changed |= moved;
        if (entered) {
            if (moved) e.takeUntil = e.owed = 0;  // leaving a state ends its alert at once
            e.revealAt = Never;
            e.dismissed = false;
            e.missed = session.state == ClaudeState::Needs && (off_ || onlyTheLine());
            const bool alert = !off_ && (session.state == ClaudeState::Needs || (session.state == ClaudeState::Done && !claudeInFront));
            if (alert) {
                sparkAt_ = now;
                repeatAt_ = now + Again;  // the rhythm runs from the newest alert; off again below if nobody waits
                if (!onlyTheLine()) {
                    if (seen) e.before = *seen;
                    e.hadBefore = seen != nullptr;
                    e.revealAt = now + .9;
                }
            }
        }
        next.push_back(std::move(e));
    }
    changed |= next.size() != sessions_.size();
    sessions_ = std::move(next);
    // Claude's circle holds until the sessions change, the song's whatever they do, also with none left
    if (changed && forced_ == Front::Claude) forced_ = Front::None;
    if (!anyNeeds()) repeatAt_ = Never;
    hover(now);
    aim();
}

// The spark has run: show what it announced and, unless the island is in use, give Claude the pill.
void Logic::reveal(Tracked& e, double now) {
    e.revealAt = Never;
    e.missed = onlyTheLine() && e.latest.state == ClaudeState::Needs;
    if (onlyTheLine()) return;
    const double seconds = e.latest.state == ClaudeState::Needs ? 8 : 5;
    if (menu_ || (open_ && target_.look == Look::Large && target_.front == Front::Music)) e.owed = seconds;  // the menu or the player stays
    else e.takeUntil = now + seconds;
}

// Full screen, the wheel's tuck or the island's pause may be over: a question that came meanwhile has the pill now, over
// a paused song. While it is still only the line, reveal() leaves it for later.
void Logic::comeBack(double now) {
    if (off_ || music_ != Music::Paused) return;
    for (auto& e : sessions_)
        if (e.missed) reveal(e, now);
}

void Logic::metrics(const Metrics& m) { metrics_ = m; dirty_ = true; }

void Logic::fullScreen(bool on, double now) {
    advance(now);
    if (on && !full_ && pressed_ == Control::Seek) pressed_ = Control::None;  // only as it begins: the app says it again
    const bool over = full_ && !on;
    full_ = on;  // the sparks are the same in full screen: their rhythm runs on
    if (over) comeBack(now);
    hover(now);
    aim();
}

Logic::Box Logic::place() const { return {target_.pillL, Top, target_.pillR + target_.gap, Top + PillH}; }

void Logic::keys(bool ctrl, bool alt, double now) {
    advance(now);
    if (!ctrl || alt || through_ || pressed_ == Control::Seek || !onShape()) return;  // with Alt it is AltGr
    from_ = place();
    if (target_.look == Look::Large)
        from_ = {std::min(from_.l, target_.left), Top, std::max(from_.r, target_.left + target_.w), Top + target_.h};
    through_ = true;
    pressed_ = Control::None;  // a press that got here before the keys were looked at does nothing
    leave(now);                // not in use: the card closes, nothing opens or lights up
    aim();
}

bool Logic::onShape() const {
    const Target& t = target_;
    if (!present_ || t.look == Look::Strip) return false;
    if (inBox(px_, py_, t.left, t.y, t.w, t.h, t.rTop)) return true;
    return t.split > 0 && std::hypot(px_ - (t.left + t.w - R + Gap), py_ - (t.y + R)) <= R;
}

void Logic::wheel(int delta, double now) {
    advance(now);
    // Touchpads and free wheels send many small steps and go on for a while: until the wheel has been still for .3 s,
    // what goes the way of the turn that made its change is still that turn. The other way is a new one, without a pause.
    if (now - wheelAt_ >= .3) steps_ = way_ = 0;
    wheelAt_ = now;
    // in real full screen the wheel is the game's; the menu has no use for it, nor has a held time bar
    if (full_ || menu_ || pressed_ == Control::Seek || !inside()) return;
    if (delta * way_ > 0) {
        steps_ = 0;  // a few steps back inside a turn are forgotten as it runs on
        return;
    }
    // A positive delta is a turn up, as a page goes: up hides the island, down brings it back from the line. Down on the
    // island itself only presses the picture, which springs back.
    if (delta < 0 && !tucked_) {
        // the speed that takes it from rest one notch deep, and never one that would take it deeper than the most
        const double z = kSquishDamping, one = 2 * Pi / kSquishResponse * std::exp(z * std::acos(z) / std::sqrt(1 - z * z));
        squish_.v = std::max(squish_.v, std::min(squish_.v - delta / 120.0 * one, one * (kSquishMost - std::max(0.0, squish_.x))));
        return;
    }
    if (delta > 0 && tucked_) return;  // up on the line it was hidden into
    steps_ += delta;
    if (std::abs(steps_) < 15) return;  // one notch, or a touchpad's first step or two
    way_ = steps_ > 0 ? 1 : -1;
    steps_ = 0;
    tucked_ = gone_ = !tucked_;
    if (tucked_) leave(now);  // the pointer is still there: not in use until it gets to the line
    else comeBack(now);
    aim();
    const Feel f = tucked_ ? Tuck : Back;  // not as an island that closes or one that a mouse brings out
    response_ = f.response, damping_ = f.damping, quick_ = tucked_;
}

void Logic::pauseIsland(bool on, double now) {
    advance(now);
    off_ = on;
    if (on) {
        leave(now);  // no hover is left, and then no alert either
        sparkAt_ = -Never, repeatAt_ = Never;
        for (auto& e : sessions_) {
            e.missed |= e.revealAt != Never && e.latest.state == ClaudeState::Needs;  // it had only begun to ask
            e.revealAt = Never, e.takeUntil = e.owed = 0;
        }
    } else if (anyNeeds()) sparkAt_ = now, repeatAt_ = now + Again;  // one at once for whoever still waits
    comeBack(now);
    hover(now);
    aim();
}

void Logic::reducedMotion(bool on) {
    if (on == reduced_) return;
    reduced_ = on;
    // the same share of the fade, so what is visible does not blink
    for (int i = 0; i < Ramps; ++i) ramp_[i] *= on ? Reduced.full / Rates[i].full : Rates[i].full / Reduced.full;
    dirty_ = true;
}
void Logic::mode(bool lyrics) { lyrics_ = lyrics; dirty_ = true; }
void Logic::levels(const float (&v)[6]) {
    // one NaN from a silent buffer would stick in the bars for ever
    for (int i = 0; i < 6; ++i) level_[i] = std::isfinite(v[i]) ? std::clamp(v[i], 0.f, 1.f) : 0;
    levelsNew_ = true;
}

void Logic::pointer(float x, float y, double now) {
    advance(now);
    // a window that changes under a still pointer reports it again: that is not a move
    const bool moved = !havePos_ || x != px_ || y != py_;
    // a closing island is also where it still shows, not only where its pill will be: moving onto that reopens it
    const auto shows = [this](double ax, double ay) {
        const double w = s_[W].x, h = s_[H].x, top = s_[Y].x, r = s_[ay < top + h / 2 ? RT : RB].x;
        return inBox(ax, ay, s_[Dx].x - (w + Gap * share()) / 2, top, w, h, std::min(r, h / 2));
    };
    // (with nothing left to show there is nothing to reopen, but the menu always has its choices)
    const bool back = moved && !through_ && !gone_ && s_[H].x > Closed && (menuLeft_ || music_ != Music::None || anyShown()) &&
                      shows(x, y) && !shows(px_, py_);
    px_ = x, py_ = y;
    havePos_ = present_ = true;
    // see-through lasts until the pointer is 8 clear of where the island is, and of where it was when that began
    const auto clear = [&](const Box& b) { return std::hypot(std::max({b.l - px_, px_ - b.r, 0.0}), std::max({b.t - py_, py_ - b.b, 0.0})) > 8; };
    if (through_ && clear(place()) && clear(from_)) through_ = false;
    if (moved) {
        if (held_ && std::hypot(px_ - heldX_, py_ - heldY_) > Tremble) held_ = false;
        if (stay_ && !inside() && std::hypot(px_ - heldX_, py_ - heldY_) > Tremble) stay_ = false;
        if ((back || inside()) && !hovering_) {
            hovering_ = true;
            gone_ = false;
            fromStrip_ = target_.look == Look::Strip;
            aim();  // hovering can bring the paused song back, which moves the pill
        }
    }
    if (back && (menuLeft_ || canOpen())) menu_ = menuLeft_, openUp(), aim();  // at once, and before hover() takes the pointer for gone
    hover(now);
    if (moved && hovering_ && inside() && canOpen()) {
        if (s_[H].x > Closed) openUp();  // back while it is still closing: reverse at once
        else if (restDue_ == Never) restDue_ = now + .25;
    }
    aim();
}

void Logic::pointerSeen(float x, float y) {
    if (hovering_) return;  // in use: the pointer is being read, and a change of place is a move
    px_ = x, py_ = y;
    havePos_ = true;
}

void Logic::pointerGone(double now) {
    advance(now);
    present_ = stay_ = through_ = false;
    pressed_ = Control::None;  // the release of a press dragged off the window never arrives
    hover(now);
    aim();
}

void Logic::press(float x, float y, double now) {
    if (through_) return;
    // A press on the island is use of it. A pointer that only lay there as the shape came up under it counts from here as
    // one that has this instant moved onto it. Beside the island, this does nothing.
    if (!hovering_) havePos_ = false, pointer(x, y, now);
    advance(now);
    px_ = x, py_ = y;
    havePos_ = present_ = true;
    pressed_ = controlAt(x, y);
    hover(now);
    aim();
}

void Logic::release(float x, float y, double now) {
    advance(now);
    px_ = x, py_ = y;
    const Control c = controlAt(x, y);
    const Look look = target_.look;
    if (pressed_ == Control::Seek) {  // wherever the mouse is by now
        const double to = std::min(timeAt(x), std::max(0.0, dur_ - 1));
        actions_.push_back({Action::Seek, {}, Control::None, to});
        pos_ = to, posTime_ = now, soughtUntil_ = now + 1.5;  // the dot stays where it was put
    } else if (c != Control::None && c == pressed_) {
        heldX_ = x, heldY_ = y;
        // a slim click can move the buttons away from under the pointer: that must not count as resting
        if (look == Look::Slim) held_ = true, restDue_ = Never;
        if (look == Look::Large && c != Control::Body) stay_ = true;
        act(c);
    }
    pressed_ = Control::None;
    hover(now);
    aim();
}

void Logic::cancel(double now) {
    advance(now);
    pressed_ = Control::None;
    hover(now);
    aim();
}

void Logic::rightClick(float x, float y, bool demo, double now) {
    if (through_ || pressed_ == Control::Seek) return;
    advance(now);
    px_ = x, py_ = y;
    havePos_ = present_ = hovering_ = true;  // a click is use of the island, as a press is
    gone_ = false;
    if (menu_) closeMenu();
    else {
        // The pill it was opened on counts as the island, as for the player. Where the menu is not under the pointer
        // (the player is wider), it stays until the pointer moves away.
        openUp();
        menu_ = stay_ = true;
        demo_ = demo;
        heldX_ = x, heldY_ = y;
        suppress_ = false;
        pressed_ = Control::None;
    }
    hover(now);
    aim();
}

// Nothing opens again until the pointer has left, and what waited for the menu is shown.
void Logic::closeMenu() {
    menu_ = open_ = stay_ = false;
    suppress_ = hovering_;
    restDue_ = Never;
    for (auto& e : sessions_)
        if (e.owed != 0) e.takeUntil = t_ + e.owed, e.owed = 0;
}

void Logic::size(double k, double now) {
    advance(now);
    const double by = size_ / k;  // the same spot of the screen, in the new size's coordinates
    px_ *= by, py_ *= by, heldX_ = px_, heldY_ = py_;
    size_ = k;
    aim();
}

// Where the controls are once the motion ends; a control counts only while its layer can be seen.
Control Logic::controlAt(double x, double y) const {
    const Target& t = target_;
    const auto near = [&](double cx, double cy, double w, double h) { return std::abs(x - cx) <= w / 2 && std::abs(y - cy) <= h / 2; };
    if (t.look == Look::Slim) {
        if (t.split > 0 && s_[Split].x > .16 && std::hypot(x - (t.left + t.w - R + Gap), y - (t.y + R)) <= R) return Control::Circle;
        if (!inBox(x, y, t.left, t.y, t.w, t.h, R)) return Control::None;
        if (t.front == Front::Music && layer(Sm).opacity > Seen) {
            const double first = t.left + (t.lyr ? t.w - 104 : t.w / 2 - 40);
            const Control small[] = {Control::Mode, Control::Toggle, Control::Next};
            for (int i = 0; i < 3; ++i)
                if (near(first + 40 * i, t.y + R, 36, 36)) return small[i];
        }
        if (t.front == Front::None && layer(Sn).opacity > Seen) return Control::Spotify;
        return Control::Body;
    }
    if (t.look != Look::Large || !inBox(x, y, t.left, t.y, t.w, t.h, t.rTop)) return Control::None;
    const double cx = x - t.left, cy = y - t.y;
    const auto at = [&](double bx, double by) { return std::abs(cx - bx) <= 26 && std::abs(cy - by) <= 23; };
    if (t.front == Front::Menu && layer(Mn).opacity > Seen) {
        const Control end = demo_ ? Control::DemoEnd : Control::Quit;
        for (int i = static_cast<int>(Control::Size80); i <= static_cast<int>(end); ++i) {
            const MenuBox b = menuBox(static_cast<Control>(i));
            if (cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h) return static_cast<Control>(i);
        }
    }
    if (t.front == Front::Music && layer(Lg).opacity > Seen) {
        const double down = t.lyr ? 50 : 0;
        // the time bar, 24 high and as far as its dot reaches past its ends
        if (seekable(extras_, dur_) && cx >= 54 && cx <= 349 && std::abs(cy - kBarY - down) <= 12) return Control::Seek;
        if (at(LargeW / 2 - 80, 157.4 + down)) return Control::Prev;
        if (at(LargeW / 2, 157.4 + down)) return Control::Toggle;
        if (at(LargeW / 2 + 80, 157.4 + down)) return Control::Next;
        // 40 wide and high; the microphone and the "+" do not move down for the lyrics
        const auto little = [&](double bx, double by) { return near(t.left + bx, t.y + by, 40, 40); };
        if (little(43.2, 157.4 + down)) return Control::Shuffle;
        if (little(LargeW - 43.2, 157.4 + down)) return Control::Loop;
        if (little(LargeW - 40.6, 80)) return Control::Mode;
        if (extras_.saved != Saved::Off && little(LargeW - 82, 55.4)) return Control::Save;
    }
    if (t.front == Front::Claude && layer(Cg).opacity > Seen) {
        if (cx >= LargeW - 68.5 && cx <= LargeW - 23.5 && cy >= 19 && cy <= 64) return Control::Open;
        // the other sessions, 30 high each, stacked on the card's 14 of bottom padding
        const int rows = static_cast<int>(shown().size()) - 1;
        for (int i = 0; i < rows; ++i) {
            const double top = t.h - 14 - 30 * (rows - i);
            if (cx >= 23.5 && cx <= LargeW - 23.5 && cy >= top && cy < top + 30) return static_cast<Control>(static_cast<int>(Control::Row0) + i);
        }
    }
    return Control::Body;
}

void Logic::act(Control c) {
    if (dead(c, hasLyrics_, extras_)) return;
    const auto ask = [this](Action::Kind kind, std::string id = {}) { actions_.push_back({kind, std::move(id)}); };
    const auto sessions = shown();
    // the user is on the way to that session: no alert has to hold the pill any more, but for an unanswered question over
    // a paused song
    const auto openSession = [&](size_t i) {
        if (i >= sessions.size()) return;
        ask(Action::OpenSession, sessions[i].id);
        for (auto& e : sessions_) {
            if (e.latest.id == sessions[i].id && sessions[i].state == ClaudeState::Done) e.dismissed = true;
            if (!holds(e)) e.takeUntil = e.owed = 0;
        }
        if (forced_ == Front::Claude) forced_ = Front::None;
    };
    const auto getOutOfTheWay = [this] {
        open_ = false;
        stay_ = false;
        suppress_ = hovering_;
        restDue_ = Never;
    };
    switch (c) {
        case Control::Toggle: ask(Action::Toggle); break;
        case Control::Next: ask(Action::Next); break;
        case Control::Prev: ask(Action::Prev); break;
        case Control::Shuffle:
            shuffleAsked_ = !(t_ < shuffleUntil_ ? shuffleAsked_ : extras_.shuffle), shuffleUntil_ = t_ + 2;
            ask(Action::Shuffle), actions_.back().shuffle = shuffleAsked_;
            break;
        case Control::Loop:
            loopAsked_ = after(t_ < loopUntil_ ? loopAsked_ : extras_.loop), loopUntil_ = t_ + 2;
            ask(Action::Loop), actions_.back().loop = loopAsked_;
            break;
        case Control::Save: ask(Action::Save); break;
        case Control::Spotify: ask(Action::OpenSpotify); break;
        case Control::Mode:
            lyrics_ = !lyrics_, ask(Action::ModeChanged);
            break;
        case Control::Circle:
            forced_ = target_.front == Front::Claude ? Front::Music : Front::Claude;
            for (auto& e : sessions_) e.takeUntil = e.owed = 0, e.missed = false;  // a question put aside stays aside
            // the circle stays where it is until the pointer leaves, so a second click swaps back
            if (hovering_ && !anchored_) anchored_ = true, anchorX_ = s_[Dx].x + (s_[W].x + Gap * share()) / 2 - R;
            break;
        case Control::Body:
            if (target_.look == Look::Slim && target_.front == Front::Claude) openUp();  // the card; its arrow goes to the session
            break;
        case Control::Open: openSession(0), getOutOfTheWay(); break;
        case Control::Row0: case Control::Row1: case Control::Row2: case Control::Row3:
            openSession(static_cast<size_t>(c) - static_cast<size_t>(Control::Row0) + 1);
            break;
        case Control::None: break;
        default:  // the menu's: a size and the switch leave it open, the rest closes it
            actions_.push_back({Action::Menu, {}, c});
            if (c == Control::Pause)  // closing the menu would give a question its turn, which the pause takes away unseen
                for (auto& e : sessions_) e.missed |= e.owed != 0 && e.latest.state == ClaudeState::Needs;
            if (c > Control::Size110 && c != Control::Startup) closeMenu();
            break;
    }
}

// ---------------------------------------------------------------- the pointer

bool Logic::inside() const {
    if (!present_ || (off_ && !menu_) || through_) return false;
    const Target& t = target_;
    double x = px_, y = py_, ax = std::abs(x);
    if (t.look == Look::Strip && ax <= 80 && y >= 0 && y <= 10) return true;
    // opened from the strip: the way from the screen edge down to the pill still counts
    if (fromStrip_ && ax <= std::max(80.0, t.w / 2) && y >= 0 && y <= std::max(10.0, t.y + 1)) return true;
    // a lyric pill reaches past the card it opens into: a pointer still on the pill's place has not left
    if (open_ && x >= openedL_ && x <= openedR_ && y >= Top && y <= Top + PillH) return true;
    return onShape();
}

bool Logic::canOpen() const {
    if (open_ || suppress_ || held_ || pressed_ != Control::None || target_.front == Front::None) return false;
    const Control c = controlAt(px_, py_);
    // Claude's pill opens from anywhere on it, not from the song's circle beside it or the gap before that
    if (target_.front == Front::Claude && s_[H].x <= Closed) return c == Control::Body;
    return c == Control::None || c == Control::Body;  // resting on a button never opens
}

void Logic::hover(double now) {
    if (inside()) {
        leaveDue_ = Never;
        if (!canOpen()) restDue_ = Never;
    } else {
        restDue_ = Never;
        // a held time bar keeps the card open wherever the mouse is
        if (hovering_ && !stay_ && pressed_ != Control::Seek && leaveDue_ == Never) leaveDue_ = now + .3;
    }
}

void Logic::openUp() {
    open_ = true;
    restDue_ = Never;
    menuLeft_ = false;
    openedL_ = target_.pillL;
    openedR_ = target_.pillR;
}

void Logic::leave(double now) {
    menuLeft_ = menu_;
    menu_ = hovering_ = open_ = suppress_ = fromStrip_ = held_ = stay_ = anchored_ = false;
    leaveDue_ = restDue_ = Never;
    if (linger_ != 0) linger_ = std::max(linger_, now + 1);
    for (auto& e : sessions_) {
        if (e.takeUntil != 0) e.takeUntil = std::max(e.takeUntil, now + .3);
        if (e.owed != 0) {
            e.missed |= (off_ || onlyTheLine()) && e.latest.state == ClaudeState::Needs;  // its turn comes unseen
            e.takeUntil = now + e.owed, e.owed = 0;
        }
    }
}

// The button under the mouse: what a click there would press. Only while the island is in use, and while one is held
// down no other. Between two buttons the last one stays for .15 s, so that nothing flashes on the way; off the island it
// goes at once.
void Logic::light(double now) {
    const bool held = pressed_ != Control::None, on = hovering_ && inside();
    const Control c = held ? pressed_ : on ? controlAt(px_, py_) : Control::None;
    // the bare island is no button, and nor is one while a click on it does nothing
    if (c != Control::None && c != Control::Body && !dead(c, hasLyrics_, extras_)) lit_ = c, unlitAt_ = Never;
    else if (lit_ != Control::None) {
        unlitAt_ = std::min(unlitAt_, now + .15);  // counted from where it left the button
        if (held || !on || now >= unlitAt_) lit_ = Control::None, unlitAt_ = Never;
    }
}

// ---------------------------------------------------------------- what should be on screen

// a new session stays hidden while its spark runs, an opened Done until it works again
const Session* Logic::onScreen(const Tracked& e) const {
    const bool pending = e.revealAt != Never;
    if (pending && !e.hadBefore) return nullptr;
    const Session& s = pending ? e.before : e.latest;
    return e.dismissed && s.state == ClaudeState::Done ? nullptr : &s;
}

bool Logic::anyShown() const {
    return std::any_of(sessions_.begin(), sessions_.end(), [this](const Tracked& e) { return onScreen(e) != nullptr; });
}

bool Logic::anyNeeds() const {
    return std::any_of(sessions_.begin(), sessions_.end(), [](const Tracked& e) { return e.latest.state == ClaudeState::Needs; });
}

std::vector<Session> Logic::shown() const {
    std::vector<Session> out;
    for (const auto& e : sessions_)
        if (const Session* s = onScreen(e)) out.push_back(*s);
    std::stable_sort(out.begin(), out.end(), [](const Session& a, const Session& b) {
        if (rank(a.state) != rank(b.state)) return rank(a.state) < rank(b.state);
        return a.state == ClaudeState::Needs ? a.since < b.since : a.since > b.since;
    });
    // the open Claude card keeps the order it has, newcomers go to the end
    const auto place = [this](const Session& s) { return std::find(kept_.begin(), kept_.end(), s.id) - kept_.begin(); };
    std::stable_sort(out.begin(), out.end(), [&](const Session& a, const Session& b) { return place(a) < place(b); });
    if (out.size() > 5) out.resize(5);
    return out;
}

void Logic::aim() {
    Target t;
    const bool claudeOn = anyShown();
    const bool expired = music_ == Music::Paused && linger_ == 0;
    // a paused song stays beside Claude for as long as there is one; alone it leaves when the 30 s are over
    const bool musicOn = music_ == Music::Playing || (music_ == Music::Paused && (linger_ != 0 || hovering_ || claudeOn));
    const bool take = std::any_of(sessions_.begin(), sessions_.end(), [](const Tracked& e) { return e.takeUntil != 0; });
    t.front = claudeOn && (take || !musicOn || expired) ? Front::Claude : musicOn ? Front::Music : Front::None;
    if (forced_ == Front::Claude && claudeOn) t.front = Front::Claude;
    if (forced_ == Front::Music && musicOn && !take) t.front = Front::Music;  // a new alert still has its turn
    // the open Claude card stays: a player in its place would take a click meant for a session
    if (open_ && claudeOn && !kept_.empty()) t.front = Front::Claude;
    if (pressed_ == Control::Seek && musicOn) t.front = Front::Music;  // nor is the held time bar taken away
    if (menu_) t.front = Front::Menu;  // over all of that: while it is open nothing else takes the island
    if (t.front == Front::Claude && target_.front != Front::Claude) restDue_ = Never;  // taking the pill under a mouse is no move onto it
    if (t.front == Front::None) open_ = false;  // nothing left to show: what comes later does not open by itself
    const bool resting = onlyTheLine() || (!musicOn && !claudeOn);
    t.look = menu_ ? Look::Large : off_ ? Look::Strip : open_ && t.front != Front::None ? Look::Large : hovering_ || !resting ? Look::Slim : Look::Strip;
    t.lyr = t.front == Front::Music && lyrics_ && hasLyrics_;
    // a hold on the time bar ends, without a jump, where the card loses the bar
    if (pressed_ == Control::Seek && !(t.look == Look::Large && t.front == Front::Music && seekable(extras_, dur_))) pressed_ = Control::None;

    const double slim = t.front == Front::Claude ? metrics_.claudeSlim
                        : t.front == Front::None ? 125
                        : t.lyr ? std::clamp(std::ceil(metrics_.widestLine) + 42.8 + 8 + 122, 193.0, 420.0)
                                : 193;
    t.gap = musicOn && claudeOn ? Gap : 0;
    t.pillL = -(slim + t.gap) / 2;
    t.pillR = t.pillL + slim;
    if (t.look == Look::Slim) t.w = slim, t.h = PillH, t.rTop = t.rBottom = R, t.y = Top;
    if (t.look == Look::Strip) t.h = t.rBottom = 4 / size_;  // the line is 4 px high at every size
    if (t.look == Look::Large) {
        t.w = menu_ ? kMenuWidth : LargeW;
        t.h = menu_ ? menuHeight(demo_) : t.front == Front::Claude ? metrics_.claudeLarge : 200.5 + (t.lyr ? 50 : 0);
        t.rTop = t.rBottom = std::min(44.0, t.h / 2);  // the Claude card alone is that low
        t.y = Top;
    }
    t.split = t.look == Look::Slim && musicOn && claudeOn ? 1 : 0;
    t.p = t.look == Look::Large && t.front == Front::Music ? 1 : 0;
    if (t.split == 0) anchored_ = false;  // no circle, nothing to hold in place
    const double offset = anchored_ ? anchorX_ + R - t.w / 2 - Gap * t.split / 2 : 0;  // keeps the circle at anchorX_
    t.left = -(t.w + Gap * t.split) / 2 + offset;
    t.pillL += offset, t.pillR += offset;

    // the feel is chosen when the size of the target changes
    const double area = t.w * t.h;
    if (area != area_) {
        const Feel f = area > area_ ? (t.look == Look::Large ? GrowLarge : Grow)
                                    : (target_.look == Look::Large ? ShrinkLarge : Shrink);
        response_ = f.response, damping_ = f.damping;
        area_ = area;
        quick_ = false;
    }
    const bool showing = t.look == Look::Large && t.front == Front::Music;
    if (showing && !showing_) marqueeFrom_ = t_;
    showing_ = showing;
    // The Claude card lasts until it has closed: for as long as moving back can reopen it, it keeps its rows.
    std::vector<std::string> kept;
    if ((t.look == Look::Large && t.front == Front::Claude) || (!kept_.empty() && s_[H].x > Closed))
        for (const Session& s : shown()) kept.push_back(s.id);
    kept_ = std::move(kept);
    target_ = t;
    const double to[] = {t.w, t.h, t.rTop, t.rBottom, t.y, t.p, t.lyr ? 1.0 : 0, t.lyr ? 1.0 : 0, t.split, offset};
    for (int i = 0; i < Springs; ++i)
        if (i != Split) s_[i].to = to[i];
}

// ---------------------------------------------------------------- time and motion

double Logic::due() const {
    double d = std::min({restDue_, leaveDue_, repeatAt_});
    if (!hovering_ && linger_ != 0) d = std::min(d, linger_);
    for (const auto& e : sessions_) {
        d = std::min(d, e.revealAt);
        if (!hovering_ && e.takeUntil != 0) d = std::min(d, e.takeUntil);  // nothing expires under the pointer
    }
    return d;
}

void Logic::fire(double now) {
    if (now >= restDue_) { restDue_ = Never; openUp(); }
    if (now >= leaveDue_) leave(now);
    if (!hovering_ && linger_ != 0 && now >= linger_) linger_ = 0;
    if (now >= repeatAt_) sparkAt_ = repeatAt_, repeatAt_ += Again;  // only light: nothing else moves or restarts
    for (auto& e : sessions_) {
        if (now >= e.revealAt) reveal(e, now);
        if (!hovering_ && e.takeUntil != 0 && now >= e.takeUntil) e.takeUntil = holds(e) ? Never : 0;
    }
}

// Timers split the way, so a late caller sees the same motion as one that woke exactly on time.
void Logic::advance(double now) {
    // the PC slept or the loop was held up: one spark now and the rhythm from here, the missed ones stay missed
    if (now - repeatAt_ > Late) repeatAt_ = now;
    for (double d = due(); d <= now; d = due()) {
        integrate(d);
        fire(std::max(d, t_));
        aim();
    }
    integrate(now);
}

// which layers the target shows
bool Logic::wanted(int ramp) const {
    const Look look = target_.look;
    const Front front = target_.front;
    switch (ramp) {
        case Lg: return look == Look::Large && front == Front::Music;
        case Cg: return look == Look::Large && front == Front::Claude;
        case Mn: return look == Look::Large && front == Front::Menu;
        case Sm: return look == Look::Slim && front == Front::Music;
        case Cl: return look == Look::Slim && front == Front::Claude;
        case Sn: return look == Look::Slim && front == Front::None;
        case Mu: return look != Look::Strip && front == Front::Music;
        default: return front == Front::Claude;
    }
}

bool Logic::waveVisible() const {
    return music_ == Music::Playing && target_.look != Look::Strip && target_.front == Front::Music &&
           !(target_.look == Look::Slim && target_.lyr);
}

bool Logic::moving() const {
    if (squish_.x != 0 || squish_.v != 0) return true;
    for (int i = 0; i < Springs; ++i) {
        if (i == Dx && anchored_) continue;  // it follows W and Split
        const double to = i == Split ? target_.split : s_[i].to;
        if (std::abs(s_[i].x - to) > Rest[i] || std::abs(s_[i].v) > Rest[i] * 10) return true;
    }
    if ((torn_ > 0 && torn_ < 1) || (stretch_ != 0 && s_[Split].x == s_[Split].to)) return true;
    const bool playing = music_ == Music::Playing;
    if (paused_ != (playing ? 0 : 1) || amp_ != (playing ? 1 : 0)) return true;
    for (int i = 0; i < Ramps; ++i)
        if (ramp_[i] != (wanted(i) ? (reduced_ ? Reduced : Rates[i]).full : 0)) return true;
    return false;
}

void Logic::integrate(double to) {
    if (to <= t_) return;
    // whatever moves has settled after 5 s; a long sleep must not cost a million steps
    double t = std::max(t_, to - 5);
    if (moving() || waveVisible()) {
        const int n = static_cast<int>(std::ceil((to - t) / Step - 1e-9));
        const double dt = (to - t) / n;
        for (int i = 0; i < n; ++i) substep(dt, t += dt);
    }
    t_ = to;
}

void Logic::substep(double dt, double t) {
    // The squish goes past normal once: back from there it stops, unless a turn has just pushed it (2 notches a second is
    // more than its own swing has left there).
    const double pull = 2 * Pi / kSquishResponse, was = squish_.x;
    squish_.v += (-pull * pull * squish_.x - 2 * kSquishDamping * pull * squish_.v) * dt;
    squish_.x += squish_.v * dt;
    if (reduced_ || (was < 0 && squish_.x >= 0 && squish_.v < 2)) squish_ = {};

    for (int i = 0; i < Springs; ++i) {
        Spring& s = s_[i];
        double response = response_, damping = damping_;
        if (i == Split) {
            // the circle is only born once the card has closed
            s.to = s_[H].x > Closed ? 0 : target_.split;
            if (!quick_) {  // tucked by the wheel, the circle goes along with the rest
                response = s.to > 0 ? .65 : target_.look == Look::Large ? .35 : .5;
                // swung out and back in its place, it lands as firmly as before and is soon at rest
                damping = s.to > 0 ? (farthest_ > 0 && s.x <= 1 ? .7 : .54) : 1;
            }
        }
        if (i == Dx && anchored_) {
            s.x = anchorX_ + R - s_[W].x / 2 - Gap * share() / 2, s.v = 0;
            continue;
        }
        const double w = 2 * Pi / response;
        s.v += (-w * w * (s.x - s.to) - 2 * damping * w * s.v) * dt;
        s.x += s.v * dt;
        const double aimed = i == Split ? target_.split : s.to;
        // the wheel's collapse ends where the rest cannot be seen: critically damped, it does not get away again
        const bool close = quick_ && std::abs(s.x - aimed) <= (Rest[i] < .01 ? .01 : 1.0);
        if (reduced_ || close || (std::abs(s.x - aimed) <= Rest[i] && std::abs(s.v) <= Rest[i] * 10)) s.x = s.to, s.v = 0;
    }

    // The neck breaks when the circle is too far for it, at its own pace from there. It joins again only when the circle
    // comes back nearer, and by the distance: the faster it goes back, the faster it mends.
    const Spring& c = s_[Split];
    const double far = Gap * c.x, tear = torn_ + (far >= NeckHeld ? dt : -dt) / (torn_ < .5 ? NeckPart : NeckDraw);
    const double most = curve(far, {{NeckWhole, 0}, {NeckMet, .5}, {NeckHeld, 1}});
    // (not while the island opens: no neck reaches up a pill that is growing into the large one)
    if (reduced_) torn_ = far >= NeckHeld ? 1 : 0;
    else if (target_.look != Look::Large || far >= NeckHeld) torn_ = std::clamp(tear, 0.0, most);
    // The circle is stretched with its place on the way out, and on the way back from the farthest point it gives that
    // up until it rests round.
    if (c.to == 0 || c.x == c.to) farthest_ = 0;
    else if (farthest_ == 0 && c.v < 0 && c.x > 1) farthest_ = c.x;
    const double way = farthest_ > 0 ? farthest_ * std::clamp((c.x - 1) / (farthest_ - 1), 0.0, 1.0) : std::max(c.x, 0.0);
    stretch_ += std::clamp((c.x == c.to ? 0 : Stretched * way) - stretch_, -StretchRate * dt, StretchRate * dt);

    // tucked by the wheel, the light goes out before the island is lower than what it lit
    const double out = quick_ && !reduced_ ? 2.5 : 1;
    for (int i = 0; i < Ramps; ++i) {
        const RampRate r = reduced_ ? Reduced : Rates[i];
        const double ms = dt * 1000;
        ramp_[i] = wanted(i) ? std::min(r.full, ramp_[i] + ms) : std::max(0.0, ramp_[i] - ms * r.back * out);
    }

    const bool playing = music_ == Music::Playing;  // no music draws like paused music
    paused_ = std::clamp(paused_ + (playing ? -dt : dt) / .2, 0.0, 1.0);
    if (playing && wake_ > 0) wake_ -= dt;
    else amp_ = std::clamp(amp_ + (playing ? dt / .22 : -dt / .35), 0.0, 1.0);
    if (!waveVisible()) return;
    const double tall = std::lerp(18.0, 33.0, std::clamp(s_[P].x, 0.0, 1.0));  // never faster than 108 DIP/s up, 54 down
    const bool heard = t - levelsAt_ < .5;
    for (int i = 0; i < 6; ++i) {
        const double to = heard ? level_[i] : Outline[i] * (.75 + .25 * std::sin(2 * Pi * t / Period[i] + i));
        const double want = (to - bars_[i]) * (1 - std::exp(-dt / (to > bars_[i] ? .04 : .08)));
        bars_[i] += std::clamp(want, -54 * dt / tall, 108 * dt / tall);
    }
}

// The pill's share of the room the circle takes: it gives way with the circle and comes to rest without passing, while
// the circle swings out past its place.
double Logic::share() const {
    const double c = std::clamp(s_[Split].x, 0.0, 1.0);
    return c * (1 + c - c * c);
}

// opacity and blur of a layer as its ramp says
Layer Logic::layer(int ramp) const {
    const double r = ramp_[ramp];
    if (reduced_) return {static_cast<float>(std::min(1.0, r / Reduced.full)), 0};
    if (ramp == Lg || ramp == Cg || ramp == Mn)
        return {static_cast<float>(curve(r, {{200, 0}, {270, .8}, {370, .9}, {430, 1}})),
                static_cast<float>(curve(r, {{200, 10}, {270, 3}, {330, 1.2}, {430, 0}}))};
    const double o = ramp == Mu ? std::min(1.0, r / Rates[Mu].full) : std::clamp((r - 130) / 100, 0.0, 1.0);
    return {static_cast<float>(o), static_cast<float>((1 - o) * 6)};
}

const Frame& Logic::step(double now) {
    if (levelsNew_) levelsAt_ = now, levelsNew_ = false;
    advance(now);
    hover(now);
    aim();
    light(now);
    dirty_ = false;

    Frame& f = frame_;
    f.look = target_.look;
    f.front = target_.front;
    f.music = music_;
    f.lyrics = target_.lyr;
    f.hasLyrics = hasLyrics_;
    const double w = s_[W].x;
    f.w = static_cast<float>(std::max(0.0, w));
    f.h = static_cast<float>(std::max(0.0, s_[H].x));
    f.left = static_cast<float>(-(w + Gap * share()) / 2 + s_[Dx].x);
    f.top = static_cast<float>(s_[Y].x);
    f.rTop = static_cast<float>(std::max(0.0, s_[RT].x));
    f.rBottom = static_cast<float>(std::max(0.0, s_[RB].x));
    // The second circle's neck starts from a round end: from where a card has closed its corners are round, rounding up to
    // that over the 5 DIP before. Only corners that are nearly there: on the wheel's way into the line they are not. By
    // nothing but the island's own size, so that no event moves a corner.
    if (s_[H].x >= PillH) {
        const float low = static_cast<float>(std::clamp((Closed + 5 - s_[H].x) / 5, 0.0, 1.0));
        for (float* r : {&f.rTop, &f.rBottom}) *r = std::lerp(*r, f.h / 2, low * std::clamp((*r - 14) / 4, 0.f, 1.f));
    }
    f.split = static_cast<float>(s_[Split].x);
    f.stretch = static_cast<float>(reduced_ ? 1 : 1 + stretch_);
    f.torn = static_cast<float>(torn_);
    f.p = static_cast<float>(s_[P].x);
    // as deep as the island is high: the slim pill's on it, a card's from the lowest card on, nothing on the line
    f.squish = static_cast<float>(squish_.x * curve(s_[H].x, {{0, 0}, {PillH, kSquishPill}, {claudeRows(0), kSquishCard}}));
    f.lm = static_cast<float>(std::clamp(s_[LM].x, 0.0, 1.05));
    f.ly = static_cast<float>(s_[LY].x);

    f.largeMusic = layer(Lg);
    f.largeClaude = layer(Cg);
    f.largeMenu = layer(Mn);
    f.slimMusic = layer(Sm);
    f.slimClaude = layer(Cl);
    f.slimNone = layer(Sn);
    f.shared = layer(Mu);
    f.circleCover = static_cast<float>(std::min(1.0, ramp_[Ci] / (reduced_ ? Reduced : Rates[Ci]).full));
    const double spark = now - sparkAt_;
    f.spark = static_cast<float>(spark < .9 ? spark : 9);
    f.paused = static_cast<float>(paused_);
    f.amp = static_cast<float>(amp_);
    for (int i = 0; i < 6; ++i) f.bars[i] = static_cast<float>(bars_[i]);
    if (showing_) marquee_ = now - marqueeFrom_;
    f.marquee = static_cast<float>(marquee_);
    const auto age = [&](double at) { return static_cast<float>(reduced_ ? 9 : std::min(now - at, 9.0)); };
    f.glyph = age(glyphAt_);
    f.lineAge = age(lineAt_);
    f.pressed = pressed_;
    f.lit = lit_;
    f.idle = !hovering_;
    f.extras = extras_;
    f.saveAge = age(savedAt_);
    f.pos = pressed_ == Control::Seek ? timeAt(px_) : posAt(now);
    f.hover = lit_ == Control::Seek && seekable(extras_, dur_) ? timeAt(px_) : -1;
    f.dur = dur_;
    f.now = now;
    return f;
}

double Logic::nextWake(double now) const {
    const bool animating = now - sparkAt_ < .9 || (!reduced_ && (now - glyphAt_ < .5 || now - savedAt_ < .5 || now - lineAt_ < .32));
    if (dirty_ || animating || moving()) return 0;
    double d = std::min(due(), unlitAt_);  // not a timer of advance(): step() alone looks at it
    if (waveVisible()) d = std::min(d, now + 1.0 / 30);
    if (showing_ && metrics_.title > TitleRoom) {
        const double phase = std::fmod(now - marqueeFrom_, TitleWait + (metrics_.title + TitleGap) / TitleSpeed);
        if (phase >= TitleWait) return 0;
        d = std::min(d, now + TitleWait - phase);
    }
    // the large Claude look counts each session's seconds
    if (target_.look == Look::Large && target_.front == Front::Claude)
        for (const Session& s : shown()) d = std::min(d, s.since + std::floor(now - s.since) + 1);
    return d;
}

std::vector<Action> Logic::actions() { return std::exchange(actions_, {}); }
