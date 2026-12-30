// A port of targets(), springs(), ramps(), hover() and the clocks of prototype/island-mockup.html.
#include "logic.h"
#include "order.h"
#undef near   // assistant.h brings windows.h, which still defines these two
#undef far
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double Gap = 44.2;        // pill end to circle centre at rest
constexpr double PillH = 36.7, R = 18.35, Top = 11.3, LargeW = 408;
constexpr double Tremble = 4;       // a pointer that moved less than this has not moved
// Near the island, for the wheel alone: beside the slim pill and its circle, and below them, up to the screen's edge.
constexpr double NearSide = 80, NearBelow = 50;
constexpr double Step = .004;       // the longest integration step, so motion does not depend on the frame rate
constexpr float Seen = .01f;        // the opacity from which a layer's controls can be clicked
constexpr double Closed = kClosed;  // see frame.h
constexpr double Takeover = 8;      // how long a question or a finish has the pill over a playing song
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
// A note's card is small and its words begin sooner than the large looks': the same fade, 100 ms earlier (see layer()).
constexpr double Sooner = 100;
constexpr RampRate Rates[] = {{430, 2.5}, {430, 2.5}, {230, 1.25}, {230, 1.25}, {230, 1.25}, {150, 1.5}, {150, 1}, {430, 2.5},
                              {230, 1.25}, {150, 1}, {230, 1.25}, {430 - Sooner, 2.5}, {150, 1}, {230, 1.25}, {230, 1.25}, {430, 2.5},
                              {430, 2.5}, {430, 2.5}};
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

int rank(ClaudeState s) { return s == ClaudeState::Needs ? 0 : 1; }   // finished and at work: the newest first
// the buttons that answer somebody: armed, they take the hand alone
bool answers(Control c) {
    return c == Control::Allow || c == Control::Deny || c == Control::Decline || c == Control::Accept || c == Control::CallMute || c == Control::HangUp ||
           c == Control::HelpStop || c == Control::HelpOk;
}

// Which of shown() a button of Claude's is for: the top one's arrow, Open, OK and pin 0, a row's from 1; -1: no such one
int whose(Control c) {
    if (c == Control::Open || c == Control::Ok || c == Control::Pin) return 0;
    for (const Control first : {Control::Row0, Control::Ok0, Control::Pin0})
        if (const int n = static_cast<int>(c) - static_cast<int>(first); n >= 0 && n < 4) return n + 1;
    return -1;
}

// borrows the pill, never a circle or card
bool isShort(NoteKind k) { return k == NoteKind::Power || k == NoteKind::Headphones || k == NoteKind::Trouble || k == NoteKind::Updated || k == NoteKind::Connected; }
// looking for a newer island has ended, and the menu's row says how
bool ended(Updating u) { return u >= Updating::UpToDate && u <= Updating::NotAllowed; }
bool hasCard(NoteKind k) { return k == NoteKind::Timer || k == NoteKind::Meeting; }
Sign signOf(NoteKind k) {
    return k == NoteKind::Timer ? Sign::Timer : k == NoteKind::Meeting ? Sign::Meeting : k == NoteKind::Call ? Sign::Call : Sign::Shot;
}

// A bar of a wave follows softly: quicker up than down, and never faster than 108 DIP/s up, 54 down, where a full bar is
// `tall` DIP high.
double follow(double bar, double to, double dt, double tall) {
    const double want = (to - bar) * (1 - std::exp(-dt / (to > bar ? .04 : .08)));
    return bar + std::clamp(want, -54 * dt / tall, 108 * dt / tall);
}

// What is blue pulsates as Claude Code's does: 1, .72 and 1 again every 2.8 s, CSS's "ease-in-out" for each half by itself
float pulseAt(double now) {
    const double x = std::abs(std::remainder(now, 2.8)) / 1.4;   // 0..1: how far into the way down, or back up
    // cubic-bezier(.42, 0, .58, 1): its t for this x, found by halving; its y there is t * t * (3 - 2t)
    double lo = 0, hi = 1;
    for (int i = 0; i < 24; ++i) {
        const double t = (lo + hi) / 2, u = 1 - t;
        (3 * u * u * t * .42 + 3 * u * t * t * .58 + t * t * t < x ? lo : hi) = t;
    }
    return static_cast<float>(1 - .28 * lo * lo * (3 - 2 * lo));
}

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
        if (m == Music::Playing)  // the song is on again: nothing holds the pill against it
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

void Logic::sessions(const std::vector<Session>& list, double now) {
    advance(now);
    const bool blocked = asked();  // a question on screen holds every finish back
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
            // over before the island started: as if cleared with OK
            e.dismissed = session.state == ClaudeState::Done && session.since < born_;
            e.missed = calls(e) && (off_ || onlyTheLine());
            if (!off_ && calls(e)) {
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
    // that question has gone, answered or its session with it: a finish it held back waits for the mouse as any other does
    if (blocked && !asked())
        for (auto& e : sessions_)
            if (e.takeUntil != 0 && waits(e)) e.takeUntil = 0, e.owed = Takeover;
    // Claude's circle holds until the sessions change, the song's whatever they do, also with none left
    if (changed && forced_ == Front::Claude) forced_ = Front::None;
    if (!repeats()) repeatAt_ = Never;
    hover(now);
    aim();
}

// The spark has run: show what it announced and, unless the island is in use, give Claude the pill.
void Logic::reveal(Tracked& e, double now) {
    e.revealAt = Never;
    e.missed = onlyTheLine() && calls(e);
    if (onlyTheLine() || !calls(e)) return;  // or it was opened while its spark ran
    if (reading_ && e.latest.state == ClaudeState::Needs) open_ = false;   // a question goes before the message's card
    if (phoneRings() || menu_ || waveMain_ || helping() || (open_ && target_.look == Look::Large && (target_.front == Front::Music || target_.front == Front::Note || target_.front == Front::None)) || waits(e))
        e.owed = Takeover;  // later
    else e.takeUntil = now + Takeover;
}

// The menu or the player has closed, the mouse has left or the button is let go: what waited for that has the pill now.
void Logic::turn(double now) {
    if (phoneRings() || waveMain_ || helping()) return;   // nothing of Claude's runs out unseen under a call, the wave or the assistant
    for (auto& e : sessions_) {
        if (e.owed == 0 || waits(e)) continue;
        e.missed |= (off_ || onlyTheLine()) && calls(e);  // its turn comes unseen
        e.takeUntil = now + e.owed, e.owed = 0;
    }
}

// Full screen, the wheel's tuck or the island's pause may be over: a question or a finish that came meanwhile has the
// pill now, over a paused song. While it is still only the line, reveal() leaves it for later.
void Logic::comeBack(double now) {
    if (off_ || music_ != Music::Paused) return;
    for (auto& e : sessions_)
        if (e.missed) reveal(e, now);
}

// how long a message's card is out: the time to read it
static double readTime(const std::wstring& words) { return std::clamp(4 + .05 * words.size(), 5.0, 12.0); }

void Logic::chat(unsigned arrived, bool unread, double now, const std::wstring& who, const std::wstring& words) {
    advance(now);
    const bool news = arrived != arrived_;
    const bool out = target_.front == Front::Chat;   // its pill or card has the island
    arrived_ = arrived;
    if (news) came_ = now;
    waiting_ = unread && (waiting_ || news);  // opened here: nothing waits until the next one arrives
    // out, and somebody else writes: the name changes in place and has 5 s of its own. The same one gets no more time.
    // With words every message changes the card in place and has their time, to 15 s from when it came out at most, and
    // never less than 5 s: one that comes late can be read too.
    if (news && unread && out) {
        if (words.empty()) {
            if (who != who_) chatUntil_ = now + 5;
        } else if (chatUntil_ != 0) chatUntil_ = std::max(std::min(now + readTime(words), chatSince_ + 15), now + 5);
    }
    who_ = who, words_ = words;
    // a spark for a message, but none within 5 s of WhatsApp's last and none while one runs
    if (news && unread && !off_ && now - chatSpark_ >= Again && now - sparkAt_ >= .9) {
        sparkAt_ = chatSpark_ = now;
        if (!out) chatAt_ = now + .9;   // its own pill, when the spark has run
    }
    hover(now);
    aim();
}

void Logic::call(const Call& c, double now) {
    advance(now);
    const bool other = c.id != call_.id;   // another call, or none
    // "Call ended" stands from when it is told of: WhatsApp says so 2 s late where it shows a rating, and `until` has that
    if (c.stage == CallStage::Ended && (other || call_.stage != CallStage::Ended)) overAt_ = now;
    call_ = c;
    if (other) {   // one that takes another's place rings as the first did
        away_ = aside_ = overCall_ = false;
        if (phoneRings()) sparkAt_ = now, repeatAt_ = now + Again;
    }
    if (!repeats()) repeatAt_ = Never;
    hover(now);
    aim();
}

void Logic::dictation(const Dictation::News& n, double now) {
    advance(now);
    if (n.state != dictating_) {
        if (n.state == Dictating::Listening) std::fill_n(heard_, kVoice, 0.f), heardAt_ = now;
        // as it begins an open card or the menu closes to the pill; a ringing call's card is neither. Let go before the app
        // had looked, the first news of one is that it is written.
        if ((n.state == Dictating::Listening || dictating_ == Dictating::No) && !off_) {
            if (open_ || menu_) leave(now);
            menuLeft_ = false;
        }
        writingAt_ = now;   // since when the ripple runs
        dictating_ = n.state;
    }
    if (n.troubles != troubles_) {
        troubles_ = n.troubles, trouble_ = n.trouble, helpTrouble_ = HelpTrouble::None;
        short_ = NoteKind::Trouble, shortUntil_ = now + 5;
    }
    choosing_ = n.choosing, choosingAsk_ = n.choosingAsk, forHelp_ = n.forAssistant;
    hover(now);
    aim();
}

void Logic::voice(float level) { voiceLevel_ = std::isfinite(level) ? std::clamp(level, 0.f, 1.f) : 0; }

void Logic::assistant(const Assistant::News& n, const Box& at, double now) {
    advance(now);
    if (n.troubles != helpTroubles_) helpTroubles_ = n.troubles, helpTrouble_ = n.trouble, short_ = NoteKind::Trouble, shortUntil_ = now + 5;
    if (n.state != help_.state || n.say != help_.say || n.ask != help_.ask || n.theirs != help_.theirs ||
        at.l != helpAt_.l || at.t != helpAt_.t || at.r != helpAt_.r || at.b != helpAt_.b) {
        help_ = n, helpAt_ = at;
        ++helpAsks_, readUntil_ = 0;   // its buttons are armed anew and its reading time starts anew
        pressed_ = Control::None;      // and what is held down was for what it said before
        // Where there is room beside what is ringed, 8 DIP larger all round: the card, else the pill, else the pill all the
        // same, see-through. Decided here alone, for where it will be at rest, so that nothing flickers.
        const auto covers = [&](double w, double h) {
            return at.r > at.l && at.l - 8 < w / 2 && at.r + 8 > -w / 2 && at.t - 8 < Top + h && at.b + 8 > Top;
        };
        const bool asks = n.state == Helping::Asking;
        room_ = (asks || n.state == Helping::Showing) && !covers(LargeW, helpHeight(helpLines(), true, asks)) ? Room::Card
                : !covers(metrics_.helpSlim, PillH) ? Room::Pill : Room::None;
    }
    hover(now);
    aim();
}

void Logic::stopChoosing(Control but) {
    if (choosing_ && but != Control::Key) actions_.push_back({Action::StopChoosing}), choosing_ = false;
    if (choosingAsk_ && but != Control::AskKey) actions_.push_back({Action::StopChoosingAsk}), choosingAsk_ = false;
}

void Logic::notice(NoteKind kind, double seconds, double now) {
    advance(now);
    short_ = kind, shortUntil_ = now + seconds;
    hover(now);
    aim();
}

bool Logic::shortOut() const { return target_.front == Front::Note && isShort(target_.note); }

bool Logic::has(NoteKind kind) const {
    return kind == NoteKind::Timer ? timerTotal_ != 0 : kind == NoteKind::Meeting ? meetingUntil_ != 0 : kind == NoteKind::Shot && shotUntil_ != 0;
}

void Logic::timer(double seconds, double now) {
    advance(now);
    startTimer(seconds);
    hover(now);
    aim();
}

void Logic::startTimer(double seconds) {
    timerTotal_ = seconds, timerEnd_ = seconds > 0 ? t_ + seconds : Never, timerRest_ = 0;
    round_ = NoteKind::None;   // a new one has the circle as any does
    if (!repeats()) repeatAt_ = Never;   // one that had ended has stopped ringing
}

void Logic::shot(unsigned arrived, bool waiting, double now) {
    advance(now);
    if (!waiting) dropShot();
    else if (arrived != shots_) shotUntil_ = now + 60, shotPill_ = now + 8;   // a newer one takes the place of the last
    shots_ = arrived;
    hover(now);
    aim();
}

// It is there from 10 minutes before its start until 5 after it. The same one told again changes nothing, also once it
// has been sent away; with another start (the id has the start of the calendar in it: this is a corrected clock) what is
// still to come of it moves along.
void Logic::meeting(const std::string& id, double start, double, double now, double midnight) {
    advance(now);
    midnight_ = midnight;
    if (id != meetingId_) {
        meetingId_ = id;
        dropMeeting();
        if (chosen_ == NoteKind::Meeting) chosen_ = NoteKind::None;   // the click was for the one that has gone
        if (!id.empty()) meetingAt_ = start - 600;
    } else {
        if (meetingAt_ != Never) meetingAt_ += start - meetingStart_;
        if (meetingUntil_ != 0) meetingUntil_ = start + 300;
    }
    meetingStart_ = start;
    advance(now);   // one that is due shows at once
    hover(now);
    aim();
}

void Logic::device(bool mic, bool camera, double now) {
    advance(now);
    mic_ = mic, camera_ = camera;
    hover(now);
    aim();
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
    // with Alt it is AltGr, and so it is while the town's page takes letters, whichever is seen first
    if (!ctrl || alt || through_ || typing_ || pressed_ == Control::Seek || !onShape()) return;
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

Logic::Box Logic::around() const {
    const Box pill = place();
    return {pill.l - NearSide, 0, pill.r + NearSide, pill.b + NearBelow};
}

// with where it was last hidden, hidden still or not: what comes from there too is wheel()'s to refuse
Logic::Box Logic::reach() const {
    const Box a = around();
    const Target& t = target_;
    return {std::min({a.l, hid_.l, t.left}), a.t, std::max({a.r, hid_.r, t.left + t.w + Gap * t.split}), std::max(a.b, t.y + t.h)};
}

void Logic::wheel(int delta, double now, bool touchpad, bool held) {
    advance(now);
    // Touchpads and free wheels send many small steps and go on for a while: until the wheel has been still for .3 s,
    // what goes the way of the turn that made its change is still that turn. The other way is a new one, without a pause.
    if (now - wheelAt_ >= .3) steps_ = way_ = run_ = 0;
    wheelAt_ = now;
    // A touchpad throws a lone step the other way into a swipe: there a turn goes round from the second step in a row.
    const int way = delta > 0 ? 1 : -1;
    if (touchpad && way == -run_ && !against_) {
        against_ = true;
        return;
    }
    run_ = way, against_ = false;
    bool& away = rang_ ? away_ : tucked_;   // a call is put into the line for as long as it rings, and no longer
    const auto in = [this](const Box& b) { return px_ >= b.l && px_ <= b.r && py_ >= b.t && py_ <= b.b; };
    // while it is hidden, also where the pointer hid it: the pill may be a narrower one by now
    const bool near = !held && present_ && !off_ && !seeThrough() && !going_ && (in(around()) || (away && in(hid_)));
    // in real full screen the wheel is the game's, a call that rings and came out over it aside; the menu has no use for
    // it, nor has a held time bar; under the assistant nothing is tucked away
    if ((full_ && !rang_) || menu_ || (helped_ && !rang_) || pressed_ == Control::Seek || !(inside() || near)) return;
    if (delta * way_ > 0) {
        steps_ = 0;  // a few steps back inside a turn are forgotten as it runs on
        return;
    }
    // A positive delta is a turn up, as a page goes: up hides the island, down brings it back from the line. Down on the
    // island itself only presses the picture, which springs back.
    if (delta < 0 && !away) {
        // the speed that takes it from rest one notch deep, and never one that would take it deeper than the most
        const double z = kSquishDamping, one = 2 * Pi / kSquishResponse * std::exp(z * std::acos(z) / std::sqrt(1 - z * z));
        squish_.v = std::max(squish_.v, std::min(squish_.v - delta / 120.0 * one, one * (kSquishMost - std::max(0.0, squish_.x))));
        return;
    }
    if (delta > 0 && away) return;  // up on the line it was hidden into
    steps_ += delta;
    if (std::abs(steps_) < 15) return;  // one notch, or a touchpad's first step or two
    way_ = steps_ > 0 ? 1 : -1;
    steps_ = 0;
    away = gone_ = !away;
    if (away) hid_ = around(), leave(now);  // the pointer is still there: not in use until it gets to the line
    else comeBack(now);
    aim();
    const Feel f = away ? Tuck : Back;  // not as an island that closes or one that a mouse brings out
    response_ = f.response, damping_ = f.damping, quick_ = away;
}

void Logic::apiKey(int i, KeyLine l, double now) {
    advance(now);
    if (l >= KeyLine::Copy) said_[i] = l, saidUntil_[i] = l == KeyLine::Copy ? now + 4 : Never;
    else keys_.line[i] = l;
    if (l == KeyLine::Checking) said_[i] = KeyLine::None, saidUntil_[i] = Never;   // of the try before this one
    dirty_ = true;
}

void Logic::shutMenu(double now) {
    advance(now);
    if (menu_) closeMenu();
    hover(now);
    aim();
}

void Logic::update(Updating u, double now) {
    advance(now);
    if (u == engine_) return;   // no news: what has been put away stays away
    engine_ = u;
    row_ = !menu_ && ended(u) ? Updating::Idle : u;
    dirty_ = true;
}

KeysPage Logic::page() const {
    KeysPage p = keys_;
    p.id = p.line[kSpotifyKey] != KeyLine::None;   // before what a Paste said is laid over it
    for (int i = 0; i < kKeys; ++i)
        if (said_[i] != KeyLine::None) p.line[i] = said_[i];
    return p;
}

void Logic::forgetSaid() {
    std::fill_n(said_, kKeys, KeyLine::None);
    std::fill_n(saidUntil_, kKeys, Never);
    keys_.sure = -1, sureUntil_ = Never;
    if (ended(row_)) row_ = Updating::Idle;
}

void Logic::screens(int count, int at, double now) {
    advance(now);
    screens_ = count, screen_ = at;
    hover(now);
    aim();
}

// Out of the line, as by a turn of the wheel down on it.
void Logic::moved(double now) {
    if (!going_) return;
    advance(now);
    going_ = asked_ = gone_ = false;
    present_ = false;  // where the pointer was told to be, it was as seen from the old monitor
    comeBack(now);
    hover(now);
    aim();
    response_ = Back.response, damping_ = Back.damping, quick_ = false;
}

void Logic::takeTown(int row) {
    actions_.push_back({ .kind = Action::TakeTown, .request = static_cast<unsigned>(row) });
    closeTown();
}

void Logic::closeTown() {
    if (!typing_) return;
    typing_ = coming_ = enter_ = false;
    actions_.push_back({Action::CloseTown});
}

void Logic::towns(int rows, bool coming, double now) {
    advance(now);
    if (!typing_) return;
    rows_ = std::clamp(rows, 0, 3), coming_ = coming;
    if (coming) enter_ = false;   // typed on since: that Enter was for other letters
    else {
        marked_ = 0;
        if (std::exchange(enter_, false) && rows_) takeTown(0);
    }
    hover(now);
    aim();
    dirty_ = true;
}

void Logic::townKey(TownKey key, double now) {
    advance(now);
    if (!typing_) return;
    if (key == TownKey::Esc) closeTown();
    else if (key == TownKey::Enter) {
        if (coming_) enter_ = true;   // the first one is taken as it comes
        else if (marked_ < rows_) takeTown(marked_);
    } else marked_ = std::clamp(marked_ + (key == TownKey::Down ? 1 : -1), 0, std::max(rows_ - 1, 0));
    hover(now);
    aim();
    dirty_ = true;
}

void Logic::pauseIsland(bool on, double now) {
    advance(now);
    off_ = on;
    if (on) {
        leave(now);  // no hover is left, and then no alert either
        sparkAt_ = -Never, repeatAt_ = Never;
        for (auto& e : sessions_) {
            e.missed |= e.revealAt != Never && calls(e);  // it had only begun to spark
            e.revealAt = Never, e.takeUntil = e.owed = 0;
        }
    } else if (repeats()) sparkAt_ = now, repeatAt_ = now + Again;  // one at once for whoever still waits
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

void Logic::pointer(float x, float y, double now, bool real) {
    advance(now);
    // a window that changes under a still pointer reports it again: that is not a move
    const bool moved = !havePos_ || x != px_ || y != py_;
    // a closing island is also where it still shows, not only where its pill will be: moving onto that reopens it
    const auto shows = [this](double ax, double ay) {
        const double w = s_[W].x, h = s_[H].x, top = s_[Y].x, r = s_[ay < top + h / 2 ? RT : RB].x;
        return inBox(ax, ay, s_[Dx].x - (w + Gap * share()) / 2, top, w, h, std::min(r, h / 2));
    };
    // (with nothing left to show there is nothing to reopen, but the menu always has its choices, and "Today" its own)
    const bool back = moved && !seeThrough() && !gone_ && s_[H].x > Closed &&
                      (menuLeft_ || today_ || (reading_ && waiting_) || music_ != Music::None || anyShown()) && shows(x, y) && !shows(px_, py_);
    px_ = x, py_ = y;
    havePos_ = present_ = true;
    // a press on the screenshot that moves is a drag: the app takes it from here, and the press gets no release
    const bool onShot = target_.look == Look::Slim && ((pressed_ == Control::Circle && target_.sign == Sign::Shot) ||
                                                       (pressed_ == Control::Body && target_.front == Front::Note && target_.note == NoteKind::Shot));
    if (onShot && std::hypot(px_ - downX_, py_ - downY_) > Tremble) actions_.push_back({Action::DragShot}), pressed_ = Control::None;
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
    if (back && (menuLeft_ || canOpen())) {   // at once, and before hover() takes the pointer for gone
        const bool reading = reading_;        // the card that is closing is the one that comes back
        menu_ = menuLeft_, openUp(), reading_ = reading, aim();
    }
    hover(now);
    if (moved && hovering_ && inside() && canOpen()) {
        if (s_[H].x > Closed) openUp();  // back while it is still closing: reverse at once
        else if (restDue_ == Never) restDue_ = now + .25;
    }
    aim();
    // Allow and Deny: a click needs a hardware move onto the button, half a second or more after it came to rest. A report
    // from elsewhere (a program's) of the pointer on something else takes that away.
    const Control on = controlAt(x, y);
    // a move onto a row of the town's page marks it
    if (moved && on >= Control::Town0 && on <= Control::Town2) marked_ = static_cast<int>(on) - static_cast<int>(Control::Town0);
    if (real && (x != realX_ || y != realY_) && t_ >= restedAt_ + .5) over_ = on;
    else if (on != over_) over_ = Control::None;
    if (real) realX_ = x, realY_ = y;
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
    over_ = Control::None;     // Allow and Deny need a new move
    hover(now);
    aim();
}

void Logic::press(float x, float y, double now, bool real) {
    if (seeThrough()) return;
    // A press on the island is use of it. A pointer that only lay there as the shape came up under it counts from here as
    // one that has this instant moved onto it. Beside the island, this does nothing.
    if (!hovering_) havePos_ = false, pointer(x, y, now, false);   // false: a press is no move over Allow or Deny
    advance(now);
    px_ = x, py_ = y;
    havePos_ = present_ = true;
    pressed_ = controlAt(x, y);
    // The pill's Stop while the assistant looks or works is not armed: any press of the hardware on it is a stop.
    const bool stop = pressed_ == Control::HelpStop && helpWorks();
    // Allow and Deny, and the assistant's Stop and OK, take only a press of the hardware, once armed. Any other press on
    // one is as one on the card; on a call's two it is nothing at all, as is any press just after a call's card has gone.
    if (answers(pressed_) && !(real && (pressed_ == over_ || stop)))
        pressed_ = pressed_ == Control::Allow || pressed_ == Control::Deny || pressed_ == Control::HelpStop || pressed_ == Control::HelpOk
                       ? Control::Body : Control::None;
    // A running call's name lies where the lower half of its pill was: until the card has been seen for half a second, a
    // click there was meant for the pill
    if (pressed_ == Control::CallShow && !(t_ >= restedAt_ + .5)) pressed_ = Control::Body;
    if (t_ < deafUntil_) pressed_ = Control::None;
    // And it stops on the press: with every step the pill changes its width, and the release may find Stop moved on. Not in
    // the half second after an OK by mouse: Stop stands where the small OK was, and the second half of a double click on
    // that is nothing at all.
    if (stop && pressed_ == Control::HelpStop) {
        if (t_ >= okAt_ + .5) act(pressed_);
        pressed_ = Control::None;
    }
    pressedOn_ = sessionAt(pressed_);
    downX_ = x, downY_ = y;
    hover(now);
    aim();
}

void Logic::release(float x, float y, double now, bool real) {
    advance(now);
    px_ = x, py_ = y;
    const Control c = controlAt(x, y);
    const Look look = target_.look;
    if (pressed_ == Control::Seek) {  // wherever the mouse is by now
        const double to = std::min(timeAt(x), std::max(0.0, dur_ - 1));
        actions_.push_back({Action::Seek, {}, Control::None, to});
        pos_ = to, posTime_ = now, soughtUntil_ = now + 1.5;  // the dot stays where it was put
    } else if (c != Control::None && c == pressed_ && (!answers(c) || (real && c == over_))) {
        heldX_ = x, heldY_ = y;
        // a slim click can move the buttons away from under the pointer: that must not count as resting
        if (look == Look::Slim) held_ = true, restDue_ = Never;
        if (look == Look::Large && c != Control::Body) stay_ = true;
        stopChoosing(c);   // another click
        const bool paged = keys_.open;
        act(c);
        // a click anywhere on an entry of the API keys page puts away what it said
        if (const double i = (y - target_.y - 56) / 54; paged && target_.front == Front::Menu && i >= 0 && i < kKeys)
            said_[static_cast<int>(i)] = KeyLine::None, saidUntil_[static_cast<int>(i)] = Never;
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
    // Nothing over a call's card: it is scrolled away first. From the line the menu opens, also while it rings, though the
    // pointer there has already called the card out.
    if (seeThrough() || going_ || pressed_ == Control::Seek || target_.front == Front::Voice || target_.front == Front::Help ||
        (target_.note == NoteKind::Call && target_.look == Look::Large && !(fromStrip_ && y <= 10))) return;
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
        keys_.open = false;   // each time on its rows
        if (phoneRings()) overCall_ = true, rang_ = false;   // the card steps aside until the menu has closed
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
    stopChoosing();
    forgetSaid();
    menu_ = open_ = stay_ = false;
    suppress_ = hovering_;
    restDue_ = Never;
    turn(t_);
}

void Logic::size(double k, double now) {
    advance(now);
    const double by = size_ / k;  // the same spot of the screen, in the new size's coordinates
    px_ *= by, py_ *= by, heldX_ = px_, heldY_ = py_;
    size_ = k;
    aim();
}

// Where the controls are once the motion ends; a control counts only while its layer can be seen. The assistant's Stop on
// its pill is where it is drawn now: every step's sentence sets that pill moving, and a stop does not wait for it.
Control Logic::controlAt(double x, double y) const {
    const Target& t = target_;
    const auto near = [&](double cx, double cy, double w, double h) { return std::abs(x - cx) <= w / 2 && std::abs(y - cy) <= h / 2; };
    if (t.look == Look::Slim) {
        if (t.split > 0 && s_[Split].x > .16 && std::hypot(x - (t.left + t.w - R + Gap), y - (t.y + R)) <= R) return Control::Circle;
        if (helpWorks() && layer(Hp).opacity > Seen) {
            const MenuBox b = stopBox(static_cast<float>(s_[W].x), static_cast<float>(t.extra / 12));
            if (near(s_[Dx].x - (s_[W].x + Gap * share()) / 2 + b.x + b.w / 2, s_[Y].x + b.y + b.h / 2, b.w, b.h))
                return Control::HelpStop;
        }
        if (!inBox(x, y, t.left, t.y, t.w, t.h, R)) return Control::None;
        if (t.front == Front::Help && help_.state == Helping::Asking && !hearsForHelp() && layer(Hp).opacity > Seen) {
            const MenuBox b = okBox(static_cast<float>(t.w), static_cast<float>(t.extra / 12));
            if (near(t.left + b.x + b.w / 2, t.y + b.y + b.h / 2, b.w, b.h)) return Control::HelpOk;
        }
        if (t.front == Front::Music && layer(Sm).opacity > Seen) {
            const double first = t.left + (t.lyr ? t.w - t.extra - 104 : (t.w - t.extra) / 2 - 40);
            const Control small[] = {Control::Mode, Control::Toggle, Control::Next};
            for (int i = 0; i < 3; ++i)
                if (near(first + 40 * i, t.y + R, 36, 36)) return small[i];
        }
        // a finished one's OK; beside it the pill is as any other of Claude's
        if (t.front == Front::Claude && layer(Cl).opacity > Seen && finished()) {
            const MenuBox b = okBox(static_cast<float>(t.w), static_cast<float>(t.extra / 12));
            if (near(t.left + b.x + b.w / 2, t.y + b.y + b.h / 2, b.w, b.h)) return Control::Ok;
        }
        return Control::Body;
    }
    // where the circle was that opened the message's card, also beside the card: a click there opens WhatsApp as it did
    if (t.look == Look::Large && t.front == Front::Chat && std::hypot(x - circleAt_, y - (Top + R)) <= R) return Control::Body;
    if (t.look != Look::Large || !inBox(x, y, t.left, t.y, t.w, t.h, t.rTop)) return Control::None;
    const double cx = x - t.left, cy = y - t.y;
    const auto at = [&](double bx, double by) { return std::abs(cx - bx) <= 26 && std::abs(cy - by) <= 23; };
    if (t.front == Front::Help && help_.state == Helping::Asking && layer(Hc).opacity > Seen) {
        for (const Control c : {Control::HelpStop, Control::HelpOk}) {
            const MenuBox b = helpBox(c, helpLines());
            if (cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h) return c;
        }
    }
    if (t.front == Front::None && layer(Td).opacity > Seen) {
        const auto on = [&](const MenuBox& b) { return cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h; };
        if (typing_) {   // the town's page: its rows, and its field, which is Town as the name that opened it
            for (int i = 0; i < rows_; ++i)
                if (on(townRow(i))) return static_cast<Control>(static_cast<int>(Control::Town0) + i);
            if (on(kTownField)) return Control::Town;
        } else {
            for (int i = 0; i < 4; ++i)
                if (std::hypot(cx - todayX(i), cy - todayY(later())) <= 24) return todayButton(i, picking_);
            // the town's name, from where it begins, on the date's line
            if (metrics_.townX > 0 && cx >= metrics_.townX && cx < 388 && cy >= 62 && cy < 88) return Control::Town;
        }
    }
    if (t.front == Front::Note && layer(Nl).opacity > Seen) {
        const bool call = t.note == NoteKind::Call;
        if (std::hypot(cx - kNoteMain, cy - kNoteCard / 2) <= 24) return !call ? Control::NoteMain : rang_ ? Control::Decline : Control::CallMute;
        if (std::hypot(cx - kNoteStop, cy - kNoteCard / 2) <= 24) return !call ? Control::NoteStop : rang_ ? Control::Accept : Control::HangUp;
        // a running call's logo and name, from the disc's left edge to where the name fades out
        if (call && !rang_ && cx >= 20 && cx <= 270 && std::abs(cy - kNoteCard / 2) <= 24) return Control::CallShow;
    }
    if (t.front == Front::Menu && layer(Mn).opacity > Seen && keys_.open) {
        const KeysPage p = page();
        for (int i = static_cast<int>(Control::Back); i <= static_cast<int>(Control::Do3); ++i) {
            const MenuBox b = keysBox(static_cast<Control>(i), p);
            if (cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h) return static_cast<Control>(i);
        }
    } else if (t.front == Front::Menu && layer(Mn).opacity > Seen) {
        const Control end = demo_ ? Control::DemoEnd : Control::Quit;
        for (int i = static_cast<int>(Control::Size80); i <= static_cast<int>(end); ++i) {
            const auto c = static_cast<Control>(i);
            // a monitor's number is there only if there are so many, and more than one
            if (c >= Control::Screen1 && c <= Control::Screen4 && (screens_ < 2 || i - static_cast<int>(Control::Screen1) >= screens_)) continue;
            const MenuBox b = menuBox(c, screens_ > 1);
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
        const auto list = shown();
        const CardTop card = list.empty() ? CardTop{} : cardTop(list[0], metrics_.claudeLines);
        const auto on = [&](const MenuBox& b) { return cx >= b.x && cx < b.x + b.w && cy >= b.y && cy < b.y + b.h; };
        if (!list.empty() && on(topPin(!card.done))) return Control::Pin;
        // the arrow; a finished one has none, but OK and Open under its answer
        if (card.done) {
            for (const Control c : {Control::Ok, Control::Open})
                if (on(answerBox(c, card))) return c;
        } else if (cx >= LargeW - 68.5 && cx <= LargeW - 23.5 && cy >= 19 && cy <= 64)
            return Control::Open;
        for (const Control c : {Control::Deny, Control::Allow})
            if ((c == Control::Allow ? card.allow : card.deny) && on(answerBox(c, card))) return c;
        // the other sessions, 30 high each, stacked on the card's 14 of bottom padding and above the limits' 30
        const int rows = static_cast<int>(list.size()) - 1;
        for (int i = 0; i < rows; ++i) {
            const double top = t.h - 14 - 30 * (rows - i) - (metrics_.claudeLimit ? 30 : 0);
            const auto nth = [i](Control first) { return static_cast<Control>(static_cast<int>(first) + i); };
            if (on(rowPin(static_cast<float>(top)))) return nth(Control::Pin0);
            if (list[i + 1].state == ClaudeState::Done && on(rowOk(static_cast<float>(top)))) return nth(Control::Ok0);
            if (cx >= 23.5 && cx <= LargeW - 23.5 && cy >= top && cy < top + 30) return nth(Control::Row0);
        }
    }
    return Control::Body;
}

std::string Logic::sessionAt(Control c) const {
    const int i = whose(c);
    if (i < 0) return {};
    const auto list = shown();
    return i < static_cast<int>(list.size()) ? list[i].id : std::string();
}

void Logic::act(Control c) {
    if (dead(c, hasLyrics_, extras_)) return;
    // A cleared or opened one's green goes and the next finished one is under the same mouse: the second half of a double
    // click asks for nothing and clears nothing, on the pill as on the card's top part and its rows.
    if (((c >= Control::Open && c <= Control::Row3) || (c >= Control::Ok && c <= Control::Ok3)) && t_ < askedUntil_) return;
    const auto ask = [this](Action::Kind kind, std::string id = {}) { actions_.push_back({kind, std::move(id)}); };
    const auto sessions = shown();
    // the user is on the way to that session: no alert has to hold the pill any more, but for what else still asks or waits
    // to be opened over a paused song
    // as opening it does, but nothing is asked for: that is all of OK
    const auto putAway = [&](size_t i) {
        askedUntil_ = t_ + .5;
        for (auto& e : sessions_) {
            if (e.latest.id == sessions[i].id && sessions[i].state == ClaudeState::Done) e.dismissed = true;
            if (!holds(e)) e.takeUntil = e.owed = 0;
        }
        if (forced_ == Front::Claude) forced_ = Front::None;
    };
    const auto openSession = [&](size_t i) {
        if (i >= sessions.size()) return;
        ask(Action::OpenSession, sessions[i].id);
        putAway(i);
    };
    const auto getOutOfTheWay = [this] {
        open_ = false;
        stay_ = false;
        suppress_ = hovering_;
        restDue_ = Never;
    };
    const auto closeCard = [&] { getOutOfTheWay(), turn(t_); };   // and what waited for the card has its turn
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
        case Control::Spotify: ask(Action::OpenSpotify), closeCard(); break;
        case Control::ClaudeApp: ask(Action::OpenClaude), closeCard(); break;
        case Control::ChatApp: ask(Action::OpenWhatsApp), waiting_ = false, closeCard(); break;   // as its circle
        case Control::TimerPick: picking_ = true, askedUntil_ = t_ + .5; break;   // a double click's second half starts none
        case Control::Town:   // the name opens the page; on it, the field does nothing
            if (typing_) break;
            typing_ = true, coming_ = enter_ = false, marked_ = rows_ = 0, leaveDue_ = Never;
            askedUntil_ = t_ + .5;   // a double click's second half takes no row and does not close it
            ask(Action::TypeTown);
            break;
        case Control::Town0: case Control::Town1: case Control::Town2:
            if (t_ >= askedUntil_) takeTown(static_cast<int>(c) - static_cast<int>(Control::Town0));
            break;
        case Control::Mode:
            lyrics_ = !lyrics_, ask(Action::ModeChanged);
            break;
        case Control::Circle:
            if (target_.sign == Sign::Voice) { ask(Action::Finish); break; }   // the wave: as if the key were let go
            if (target_.sign == Sign::Chat) {  // WhatsApp's: it is opened and nothing waits; song and Claude stay where they are
                ask(Action::OpenWhatsApp);
                waiting_ = false, target_.sign = Sign::None;
                break;
            }
            if (target_.sign == Sign::Shot) {   // as WhatsApp's: the picture is opened and waits no longer
                ask(Action::OpenShot);
                dropShot(), target_.sign = Sign::None;
                break;
            }
            if (target_.sign == Sign::Call) {   // the call is back in the pill
                aside_ = false, chosen_ = NoteKind::None;
                target_.sign = target_.front == Front::Note ? signOf(target_.note) : Sign::None;   // what the pill had
            } else if (target_.sign != Sign::None) {   // its note comes into the pill, and what was there is the circle
                chosen_ = target_.sign == Sign::Timer ? NoteKind::Timer : NoteKind::Meeting;
                round_ = NoteKind::None;   // another note is chosen: a round begun beside the last one is over
                if (target_.front != Front::Note) target_.sign = Sign::None;   // the song or Claude
                else {   // timer, meeting and call change places
                    if (target_.note == NoteKind::Meeting) meetingPill_ = 0;
                    aside_ |= target_.note == NoteKind::Call;
                    target_.sign = signOf(target_.note);
                }
            } else if (target_.front == Front::Note) {   // and back
                target_.sign = signOf(target_.note);
                aside_ |= target_.note == NoteKind::Call;
                // Claude's mark is Claude's circle, where a song has a claim to the pill, by playing, by a pause just made or by an
                // earlier choice. The cover chooses nothing: the song is back by itself, and whatever was chosen before a note came
                // still is.
                if (!target_.cover && (music_ == Music::Playing || linger_ != 0 || forced_ == Front::Music)) forced_ = Front::Claude;
                // and a paused song has the pill as one just paused, however long ago that was
                else if (target_.cover && music_ == Music::Paused) {
                    linger_ = t_ + 30;
                    if (forced_ == Front::Claude) forced_ = Front::None;   // an earlier choice of Claude's would keep it out
                    if (anyShown()) round_ = target_.note, target_.sign = Sign::None;   // Claude is next, then the note again
                }
                // with a pin on screen the song is not back by itself
                if (target_.cover && std::any_of(sessions.begin(), sessions.end(), [](const Session& s) { return s.pinned; }))
                    forced_ = Front::Music;
                if (target_.note == NoteKind::Meeting) meetingPill_ = 0;
                chosen_ = NoteKind::None;
                target_.front = target_.cover ? Front::Music : Front::Claude;   // the note's pill does not hold against it
            } else if (target_.front == Front::None) {   // the paused song beside the time: its pill, for as long as one just paused
                linger_ = t_ + 30;
                target_.front = Front::Music;
            } else {
                forced_ = target_.front == Front::Claude ? Front::Music : Front::Claude;
                chosen_ = NoteKind::None;
                if (round_ != NoteKind::None) target_.sign = signOf(round_);   // Claude has the note's, under the mouse too
            }
            for (auto& e : sessions_) e.takeUntil = e.owed = 0, e.missed = false;  // a question put aside stays aside
            // the circle stays where it is until the pointer leaves, so a second click swaps back
            if (hovering_ && !anchored_) anchored_ = true, anchorX_ = s_[Dx].x + (s_[W].x + Gap * share()) / 2 - R;
            break;
        case Control::HelpStop: case Control::HelpOk:
            ask(c == Control::HelpOk ? Action::HelpOk : Action::HelpStop);
            if (c == Control::HelpOk) okAt_ = t_;
            over_ = Control::None;   // the next click needs its own move
            break;
        case Control::Body:
            if (target_.front == Front::Voice) { ask(Action::Finish); break; }
            if (target_.front == Front::Help) {
                // hands-free, a click ends the listening as on a dictation's wave; an answer or a step is put away by one
                if (hearsForHelp()) ask(Action::Finish);
                else if (help_.state == Helping::Showing) ask(Action::HelpStop);
                break;
            }
            // the empty island's pill opens "Today", and on that card only its buttons do anything; a click beside what the
            // town's page has closes that
            if (target_.front == Front::None) {
                if (target_.look == Look::Slim) openUp();
                else if (t_ >= askedUntil_) closeTown();
                break;
            }
            // a running call's pill opens its card; the card, a connecting pill and an ended one do nothing
            if (target_.note == NoteKind::Call) {
                if (target_.look == Look::Slim && opens(target_.note)) openUp();
                break;
            }
            // the card; a Claude card's arrow goes to the session
            if (target_.look == Look::Slim && (target_.front == Front::Claude ||
                                               (target_.front == Front::Note && hasCard(target_.note) && !(target_.note == NoteKind::Timer && rings()))))
                openUp();
            if (target_.front == Front::Chat) {
                ask(Action::OpenWhatsApp);
                waiting_ = false;
                if (target_.look == Look::Large) { closeCard(); break; }
                target_.front = Front::None;
                // the time comes in its place, and is not in use
                if (music_ != Music::Playing && !anyShown()) leave(t_);
            }
            // nothing but send it away: a short note, a timer that has ended, and the screenshot, which that also opens
            if (target_.look == Look::Slim && target_.front == Front::Note && !(hasCard(target_.note) && !(target_.note == NoteKind::Timer && rings()))) {
                if (shortOut()) short_ = NoteKind::None;
                else if (target_.note == NoteKind::Shot) ask(Action::OpenShot), dropShot();
                else startTimer(0);
                target_.front = Front::None;
                if (music_ != Music::Playing && !anyShown()) leave(t_);
            }
            break;
        case Control::Open: openSession(0), getOutOfTheWay(); break;
        case Control::Ok: case Control::Ok0: case Control::Ok1: case Control::Ok2: case Control::Ok3: {
            const auto i = static_cast<size_t>(whose(c));
            if (i >= sessions.size()) break;
            putAway(i);
            over_ = Control::None;   // the next click needs its own move
            if (anyShown()) break;
            // none left: the card closes, and with no song the time's pill is not in use
            if (music_ == Music::None) leave(t_);
            else if (target_.look == Look::Large) getOutOfTheWay();
            break;
        }
        case Control::Pin: case Control::Pin0: case Control::Pin1: case Control::Pin2: case Control::Pin3: {
            const auto i = static_cast<size_t>(whose(c));
            if (i >= sessions.size()) break;
            pinned_ = sessions[i].pinned ? std::string() : sessions[i].id;
            over_ = Control::None;
            if (!pinned_.empty() && forced_ == Front::Music) forced_ = Front::None;   // chosen before the pin: it gives way
            break;
        }
        case Control::Row0: case Control::Row1: case Control::Row2: case Control::Row3:
            openSession(static_cast<size_t>(c) - static_cast<size_t>(Control::Row0) + 1);
            break;
        // for the request whose button it was. The next click needs its own move, and as the card shrinks the second half
        // of a double click opens no row.
        case Control::Allow: case Control::Deny:
            ask(c == Control::Allow ? Action::Allow : Action::Deny, sessions[0].id);
            actions_.back().request = sessions[0].request;
            over_ = Control::None, askedUntil_ = t_ + .5;
            break;
        case Control::Decline: case Control::Accept:   // its card goes at once, whatever the other side still says
            actions_.push_back({c == Control::Accept ? Action::Accept : Action::Decline});
            actions_.back().request = answered_ = call_.id;
            over_ = Control::None;
            if (!repeats()) repeatAt_ = Never;
            break;
        case Control::CallMute: case Control::HangUp: case Control::CallShow:
            actions_.push_back({c == Control::CallMute ? Action::Mute : c == Control::HangUp ? Action::HangUp : Action::ShowCall});
            actions_.back().request = call_.id;
            over_ = Control::None;   // the next click needs its own move
            if (c != Control::CallMute) getOutOfTheWay();   // the card goes: it has hung up, or WhatsApp's window comes
            break;
        case Control::NoteMain:
            if (target_.note == NoteKind::Meeting) {   // open
                ask(Action::OpenMeeting, meetingId_);
                dropMeeting(), getOutOfTheWay();
            } else if (rings()) startTimer(timerTotal_);   // again
            else if (timerRest_ != 0) timerEnd_ = t_ + timerRest_, timerRest_ = 0;
            else timerRest_ = timerEnd_ - t_, timerEnd_ = Never;
            break;
        case Control::NoteStop:   // the X
            if (target_.note == NoteKind::Meeting) dropMeeting();
            else startTimer(0);
            getOutOfTheWay();
            break;
        case Control::Timer5: case Control::Timer10: case Control::Timer25: case Control::Timer60: {
            const double minutes[] = {5, 10, 25, 60};
            if (!menu_ && t_ < askedUntil_) break;
            startTimer(60 * minutes[static_cast<int>(c) - static_cast<int>(Control::Timer5)]);
            if (menu_) closeMenu();
            else closeCard();   // the same four on the empty island's card
            break;
        }
        case Control::Screen1: case Control::Screen2: case Control::Screen3: case Control::Screen4:
            if (static_cast<int>(c) - static_cast<int>(Control::Screen1) == screen_) break;  // where it is: as with a size
            actions_.push_back({Action::Menu, {}, c});
            closeMenu();
            going_ = gone_ = true;
            leave(t_);  // as when the wheel tucks it away, and with that motion
            aim();
            response_ = Tuck.response, damping_ = Tuck.damping, quick_ = true;
            break;
        case Control::Key: case Control::AskKey: {   // the menu stays: it says "Press a key"
            const bool talk = c == Control::Key;
            bool& on = talk ? choosing_ : choosingAsk_;
            if (on) stopChoosing();
            else on = true, ask(talk ? Action::ChooseKey : Action::ChooseAskKey);
            break;
        }
        case Control::ApiKeys: keys_.open = true, ask(Action::TryKeys); break;   // the card stays, with its other page
        case Control::CheckUpdates:   // the card stays, and the row says what becomes of it
            if (row_ == Updating::Checking || row_ == Updating::Getting || row_ == Updating::Ready) break;   // under way
            engine_ = row_ = Updating::Checking;
            if (demo_) demoDone_ = t_ + 1;
            else ask(Action::CheckUpdate);
            break;
        case Control::Back: keys_.open = false; break;
        case Control::Get0: case Control::Get1: case Control::Get2: case Control::Get3: {
            const int i = static_cast<int>(c) - static_cast<int>(Control::Get0);
            const bool paste = i == kSpotifyKey && page().id;   // Spotify's Paste, beside Connect
            ask(paste ? Action::PasteKey : Action::GetKey);
            actions_.back().request = static_cast<unsigned>(i);
            if (!paste) closeMenu();   // the browser comes
            break;
        }
        case Control::Do0: case Control::Do1: case Control::Do2: case Control::Do3: {
            const int i = static_cast<int>(c) - static_cast<int>(Control::Do0);
            const KeysPage p = page();
            const bool connect = !hasRemove(i, p.line[i]) && connects(i, p);
            if (!hasRemove(i, p.line[i])) ask(connect ? Action::Connect : Action::PasteKey);
            else if (keys_.sure != i) {   // the first click only asks "Sure?", for 3 s
                keys_.sure = i, sureUntil_ = t_ + 3;
                break;
            } else if (t_ < sureUntil_ - 2.5) break;   // a double click's second half: it counts from .5 s on
            else ask(Action::RemoveKey), keys_.sure = -1, sureUntil_ = Never;
            actions_.back().request = static_cast<unsigned>(i);
            if (connect) closeMenu();   // the browser comes
            break;
        }
        case Control::None: break;
        default:  // the menu's: a size and the switch leave it open, the rest closes it
            actions_.push_back({Action::Menu, {}, c});
            if (c == Control::Pause)  // closing the menu would give what waits its turn, which the pause takes away unseen
                for (auto& e : sessions_) e.missed |= e.owed != 0 && calls(e);
            if (c > Control::Size110 && c != Control::Startup && c != Control::Weather) closeMenu();
            break;
    }
}

// ---------------------------------------------------------------- the pointer

bool Logic::inside() const {
    if (!present_ || (off_ && !menu_) || seeThrough() || going_) return false;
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
    if (open_ || suppress_ || held_ || pressed_ != Control::None || t_ < deafUntil_) return false;
    const Control c = controlAt(px_, py_);
    // WhatsApp's circle opens the message's card, whatever has the pill
    if (c == Control::Circle && target_.sign == Sign::Chat) return waiting_ && !words_.empty();
    // the wave's pill and the assistant's never grow under the mouse, nor WhatsApp's with no words; nor is its card opened
    // that came by itself
    if (target_.front == Front::Voice || target_.front == Front::Help) return false;
    if (target_.front == Front::Chat && (words_.empty() || target_.look == Look::Large)) return false;
    if (target_.front == Front::Note && !opens(target_.note)) return false;
    // Claude's pill opens from anywhere on it, not from the song's circle beside it or the gap before that; so do a note's,
    // the time's and WhatsApp's
    if (target_.front != Front::Music && s_[H].x <= Closed) return c == Control::Body;
    return c == Control::None || c == Control::Body;  // resting on a button never opens
}

void Logic::hover(double now) {
    if (inside()) {
        leaveDue_ = Never;
        if (!canOpen()) restDue_ = Never;
    } else {
        restDue_ = Never;
        // a held time bar keeps the card open wherever the mouse is
        // nor does the town's page close as the mouse goes: it is typed on
        if (hovering_ && !stay_ && !typing_ && pressed_ != Control::Seek && leaveDue_ == Never) leaveDue_ = now + .3;
    }
    if (!hovering_) turn(now);  // for a button held on after the mouse had left
}

void Logic::openUp() {
    open_ = true;
    today_ = target_.front == Front::None;
    picking_ = false;
    // from its pill, or from WhatsApp's circle, which then counts as the island for as long as the card is open
    const bool circle = target_.sign == Sign::Chat && controlAt(px_, py_) == Control::Circle;
    reading_ = circle || target_.front == Front::Chat;
    restDue_ = Never;
    menuLeft_ = false;
    openedL_ = target_.pillL;
    openedR_ = target_.pillR + (circle ? target_.gap : 0);
}

void Logic::leave(double now) {
    stopChoosing();
    if (menu_) forgetSaid();
    menuLeft_ = menu_;
    menu_ = hovering_ = open_ = suppress_ = fromStrip_ = held_ = stay_ = anchored_ = false;
    leaveDue_ = restDue_ = Never;
    if (linger_ != 0) linger_ = std::max(linger_, now + 1);
    for (auto& e : sessions_)
        if (e.takeUntil != 0) e.takeUntil = std::max(e.takeUntil, now + .3);
    turn(now);
}

// The button under the mouse: what a click there would press. Only while the island is in use, and while one is held
// down no other. Between two buttons the last one stays for .15 s, so that nothing flashes on the way; off the island it
// goes at once.
void Logic::light(double now) {
    const bool held = pressed_ != Control::None, on = hovering_ && inside();
    const Control c = t_ < deafUntil_ ? Control::None : held ? pressed_ : on ? controlAt(px_, py_) : Control::None;
    // the bare island is no button, and nor is one while a click on it does nothing
    // nor a call's logo and name: the two buttons would step back for it
    if (c != Control::None && c != Control::Body && c != Control::CallShow && !dead(c, hasLyrics_, extras_) &&
        (!answers(c) || c == over_ || (c == Control::HelpStop && helpWorks())))
        lit_ = c, unlitAt_ = Never;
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

bool Logic::asked() const {
    return std::any_of(sessions_.begin(), sessions_.end(), [](const Tracked& e) {
        return e.latest.state == ClaudeState::Needs && e.revealAt == Never;
    });
}

bool Logic::finished() const {
    const auto s = shown();
    return !s.empty() && s[0].state == ClaudeState::Done;
}

std::vector<Session> Logic::shown() const { return ordered(target_.look == Look::Large && target_.front == Front::Claude); }

std::vector<Session> Logic::ordered(bool card) const {
    std::vector<Session> out;
    for (const auto& e : sessions_)
        if (const Session* s = onScreen(e)) out.push_back(*s);
    stableSort(out, [](const Session& a, const Session& b) {
        if (rank(a.state) != rank(b.state)) return rank(a.state) < rank(b.state);
        return a.state == ClaudeState::Needs ? a.since < b.since : a.since > b.since;
    });
    // The pinned one is on top, but on the card one that asks goes before it: only the top has Deny and Allow.
    const auto pin = std::find_if(out.begin(), out.end(), [this](const Session& s) { return s.id == pinned_; });
    if (pin != out.end()) {
        pin->pinned = true;
        const bool behind = card && out[0].state == ClaudeState::Needs && pin->state != ClaudeState::Needs;
        std::rotate(out.begin() + behind, pin, pin + 1);
    }
    // the open Claude card keeps the order it has, newcomers go to the end
    const auto place = [this](const Session& s) { return std::find(kept_.begin(), kept_.end(), s.id) - kept_.begin(); };
    stableSort(out, [&](const Session& a, const Session& b) { return place(a) < place(b); });
    if (out.size() > 5) out.resize(5);
    return out;
}

void Logic::aim() {
    // A dictation's wave that had the pill gives it back: what waited has it now. Under the mouse the island is no longer in
    // use, and what comes there takes no click for half a second.
    const bool voice = dictating_ != Dictating::No && !forHelp_ && !off_ && !going_;   // the assistant's listening is its own
    if (waveMain_ && !voice && !rang_) {
        waveMain_ = false;
        pressed_ = Control::None;
        if (hovering_) leave(t_), deafUntil_ = t_ + .5;
        else turn(t_);
    }
    // A ringing call's card comes up as soon as no button of the mouse is held, and then stays, whatever is held on it. As
    // it comes and as it goes the island is no longer in use: nothing that was open is open after it. Claude's seconds are
    // kept. A menu opened from the line while it rings holds the card back until it has closed.
    if (!menu_) overCall_ = false;
    const bool ringing = phoneRings() && !overCall_ && (rang_ || pressed_ == Control::None);
    // A running call's card with nothing more to show (over, or not known any more) goes as a ringing one does: else the
    // player or Claude's card would grow out of it, under the pointer
    const bool over = !ringing && !menu_ && target_.look == Look::Large && target_.note == NoteKind::Call && !opens(NoteKind::Call);
    if (ringing != rang_ || over) {
        if (!ringing) {
            pressed_ = Control::None;
            if (target_.look == Look::Large) deafUntil_ = t_ + .5;
        } else keepTurns();
        leave(t_);   // and as it goes, turn() in here gives the seconds back
        menuLeft_ = false;
        rang_ = ringing;
    }
    // The assistant, from the first word of a question until it is over: as it comes an open card or the menu closes and
    // Claude's seconds are kept, as for a ringing call. As it goes, what comes under the mouse takes no click meant for it.
    if (const bool help = helping(); help != helped_) {
        helped_ = help;
        pressed_ = Control::None;
        if (help) {
            keepTurns();
            leave(t_);
            menuLeft_ = false;
        } else if (hovering_ && !rang_) leave(t_), deafUntil_ = t_ + .5;
        else turn(t_);
    }
    Target t;
    const bool claudeOn = anyShown();
    const bool expired = music_ == Music::Paused && linger_ == 0;
    // What the mouse in use is on, on the slim island: a click there must not go to something else for WhatsApp's sake
    const bool under = hovering_ && present_ && target_.look == Look::Slim;
    // On a circle until the mouse has left that spot, also once the circle has gone from under it: the island then no longer
    // counts the mouse as on it, and the next circle there would be WhatsApp's
    const double ring = target_.left + target_.w - R + Gap;  // the circle's middle
    if (under && target_.split > 0 && std::hypot(px_ - ring, py_ - (target_.y + R)) <= R) circleAt_ = ring;
    else if (!present_ || std::hypot(px_ - circleAt_, py_ - (Top + R)) > R) circleAt_ = Never;
    const bool onCircle = circleAt_ != Never;
    const bool onPill = under && inBox(px_, py_, target_.left, target_.y, target_.w, target_.h, R);
    // a paused song stays beside Claude for as long as there is one; alone it gives way to the time when the 30 s are over,
    // and the mouse brings it back only out of the line: not from the time's pill, nor from WhatsApp's own
    const bool ownPill = target_.front == Front::Chat || (target_.front == Front::Note && target_.alone);
    const bool mouseBack = hovering_ && !ownPill && (target_.look == Look::Strip || target_.front == Front::Music);
    const bool musicOn = music_ == Music::Playing || (music_ == Music::Paused && (linger_ != 0 || mouseBack || claudeOn));
    // opened, or only the spark: no pill of WhatsApp's own, and nothing late afterwards
    if (!waiting_ || off_ || onlyTheLine()) chatAt_ = Never, chatUntil_ = 0;
    if (off_ || onlyTheLine()) short_ = NoteKind::None;   // only the line there: nothing, and nothing late
    // A question goes before a finish, in the pill and in time: while one is on screen only a question's takeover counts
    const bool question = asked();
    // A pinned one on screen has the pill, over a playing song too, and no other's alert takes anything
    const bool pinOn = std::any_of(sessions_.begin(), sessions_.end(),
                                   [this](const Tracked& e) { return e.latest.id == pinned_ && onScreen(e); });
    const bool take = std::any_of(sessions_.begin(), sessions_.end(), [&](const Tracked& e) {
        return e.takeUntil != 0 && (pinOn ? e.latest.id == pinned_ : !question || e.latest.state == ClaudeState::Needs);
    });
    t.front = claudeOn && (take || pinOn || !musicOn || expired) ? Front::Claude : musicOn ? Front::Music : Front::None;
    if (forced_ == Front::Claude && claudeOn) t.front = Front::Claude;
    if (forced_ == Front::Music && musicOn && !take) t.front = Front::Music;  // a new alert still has its turn
    // the open Claude card stays: a player in its place would take a click meant for a session
    const bool claudeCard = open_ && claudeOn && !kept_.empty();
    if (claudeCard) t.front = Front::Claude;
    if (pressed_ == Control::Seek && musicOn) t.front = Front::Music;  // nor is the held time bar taken away
    const Front behind = t.front;   // the song or Claude: the circle, while a note has been brought into the pill
    const bool talk = talks();
    const int notes = (timerTotal_ != 0) + has(NoteKind::Meeting) + has(NoteKind::Shot) + talk;   // two of them can change places alone
    if (!has(chosen_) || (music_ == Music::None && !claudeOn && notes < 2)) chosen_ = NoteKind::None;
    if (chosen_ != NoteKind::None && !take && !claudeCard) t.front = Front::Note, t.note = chosen_;
    // A meeting has the pill for its 8 s, as a question does: not from under the mouse, from over a card or from a question
    const bool meetingShown = target_.front == Front::Note && target_.note == NoteKind::Meeting;
    if (meetingPill_ != 0 && t.front != Front::None && (meetingShown || (!open_ && !onPill && !onCircle && pressed_ == Control::None)) &&
        !(t.front == Front::Claude && question))
        t.front = Front::Note, t.note = NoteKind::Meeting;
    // WhatsApp's own pill where there is nothing else: while a message waits, when the mouse moves onto the line (not
    // when another pill ends under it)
    const bool fromLine = hovering_ && (target_.look == Look::Strip || target_.front == Front::Chat);
    if (t.front == Front::None && waiting_ && fromLine) t.front = Front::Chat;
    // Nothing else on: the pill is a lasting note's, else the time's. A meeting and a screenshot have it for their 8 seconds,
    // and after that where the mouse brings them out of the line; a meeting also where no timer runs, until it has gone.
    const auto out = [this](NoteKind k) { return hovering_ && (target_.look == Look::Strip || (target_.front == Front::Note && target_.note == k)); };
    if (off_ || onlyTheLine()) meetingPill_ = shotPill_ = 0;   // only the line there: no pill late
    if (t.front == Front::None) {
        t.note = rings() ? NoteKind::Timer
                 : has(NoteKind::Meeting) && (meetingPill_ != 0 || out(NoteKind::Meeting)) ? NoteKind::Meeting
                 : has(NoteKind::Shot) && (shotPill_ != 0 || out(NoteKind::Shot)) ? NoteKind::Shot
                 : timerTotal_ != 0 ? NoteKind::Timer : has(NoteKind::Meeting) ? NoteKind::Meeting : NoteKind::None;
        if (t.note != NoteKind::None) t.front = Front::Note;
    }
    if (onPill && target_.front != Front::Chat && t.front == Front::Chat) t.front = Front::None;  // nor does it take another's place
    if (onPill && target_.front != Front::Note && t.front == Front::Note && chosen_ == NoteKind::None) t.front = Front::None;
    if (onPill && target_.front == Front::Chat) t.front = Front::Chat;                            // or lose its own
    // nor does a note's pill, but to a new alert of Claude's or to a click on its circle; and its open card stays until it closes
    if (target_.front == Front::Note && has(target_.note) &&
        (((onPill || (onCircle && chosen_ == NoteKind::None)) && !take) || (open_ && target_.look == Look::Large)))
        t.front = Front::Note, t.note = target_.note;
    // A short note borrows the pill: at once if no mouse is on it or on its circle, no card or menu is open, no button is
    // held and no question is in it; else it waits for that, and lapses when its time is over.
    if (short_ != NoteKind::None && (shortOut() || (!open_ && !onPill && !onCircle && pressed_ == Control::None)) &&
        !(t.front == Front::Claude && question))
        t.front = Front::Note, t.note = short_;
    // A call that runs has the pill over all of that: short notes wait, a question or a finish is the circle. Put aside by
    // a click on its circle it is the circle, for as long as something else has the pill; "Call ended" is on the pill.
    if (!musicOn && !claudeOn && chosen_ == NoteKind::None) aside_ = false;
    if (talk && (!aside_ || call_.stage == CallStage::Ended)) t.front = Front::Note, t.note = NoteKind::Call;
    // The empty island's open card keeps the island: what comes meanwhile waits, but for what is below
    const bool today = today_ && open_;
    if (today) t.front = Front::None, t.note = NoteKind::None;
    // The wave has the pill with nothing else on and where only the line shows, and keeps it: what starts meanwhile waits.
    // Else it has the circle, below.
    if (voice && (waveMain_ || t.front == Front::None || onlyTheLine() || helped_)) t.front = Front::Voice;
    if (menu_) t.front = Front::Menu;  // over all of that: while it is open nothing else takes the island
    if (helped_ && t.front != Front::Voice) t.front = Front::Help;   // the assistant, also from the line; a dictation's wave has its turn
    if (ringing) t.front = Front::Note, t.note = NoteKind::Call;   // and a call over everything
    else waveMain_ = t.front == Front::Voice;
    if (t.front != Front::Note) t.note = NoteKind::None;
    // For 5 s after a message WhatsApp's pill borrows the pill, whatever has it, by the rules a short note has. It takes
    // nothing from the menu, a question, a finish in its 8 s, a call, a short note or a meeting in its 8 s.
    const bool finish = std::any_of(sessions_.begin(), sessions_.end(), [](const Tracked& e) {
        return e.latest.state == ClaudeState::Done && e.takeUntil != 0 && e.takeUntil != Never;
    });
    // (a card with nothing left in it is none: it goes to WhatsApp's pill at once, not to the time's under the mouse first)
    const bool borrows = (target_.front == Front::Chat ||
                          ((!open_ || (t.front == Front::None && !today)) && !onPill && !onCircle && pressed_ == Control::None)) &&
                         !menu_ && !helped_ && !(t.front == Front::Claude && (question || finish)) && t.note != NoteKind::Call && !isShort(t.note) &&
                         !(t.note == NoteKind::Meeting && meetingPill_ != 0);
    // The message's card that was opened keeps the island for as long as it is open. None comes by itself over a
    // dictation's wave.
    const bool reads = reading_ && open_ && waiting_ && !words_.empty() && !menu_ && !helped_ && !ringing;
    if (reads || (chatUntil_ != 0 && borrows && (words_.empty() || !voice))) t.front = Front::Chat, t.note = NoteKind::None;
    else if (reading_ && !menu_) open_ = false;   // it has given way: nothing else opens in its place
    if (t.front == Front::Chat && target_.front != Front::Chat) chatSince_ = t_;
    // taking the pill under a mouse is no move onto it, and nor is what takes the time's place
    if (t.front != target_.front && (t.front == Front::Claude || t.front == Front::None || target_.front == Front::None)) restDue_ = Never;
    // nothing left to open: what comes later does not open by itself
    if ((t.front == Front::None && !today) || (t.front == Front::Chat && words_.empty()) || t.front == Front::Voice || t.front == Front::Help ||
        (t.front == Front::Note && !opens(t.note)))
        open_ = false;
    // the assistant has words to show once it has heard; its card only where there is room for them
    const bool words = t.front == Front::Help && !hearsForHelp();
    // and with no room for its pill either it is see-through, as with Ctrl, and not in use: what is ringed lies under it, and
    // a click, the owner's or its own, has to reach that
    const bool through = words && room_ == Room::None;
    if (through && !helpThrough_) leave(t_);
    helpThrough_ = through;
    // an answer is read from when it is seen: 6 s and .05 for each letter
    if (!(words && help_.state == Helping::Showing && helpAt_.r <= helpAt_.l)) {
        if (readUntil_ != Never) readUntil_ = 0;
    } else if (readUntil_ == 0) readUntil_ = t_ + 6 + .05 * help_.say.size();
    t.look = ringing ? (going_ || (away_ && !hovering_) ? Look::Strip : Look::Large)
             : menu_ ? Look::Large : off_ || going_ ? Look::Strip : words && room_ == Room::Card ? Look::Large
             : t.front == Front::Voice || t.front == Front::Help ? Look::Slim : open_ && (t.front != Front::None || today) ? Look::Large
             : t.front == Front::Chat && !words_.empty() && chatUntil_ != 0 ? Look::Large : hovering_ || !onlyTheLine() ? Look::Slim : Look::Strip;
    t.lyr = t.front == Front::Music && lyrics_ && hasLyrics_;
    // whatever takes the card from "Today" closes the town's page
    if (typing_ && !(t.look == Look::Large && t.front == Front::None)) closeTown();
    // another card: what closes later is not "Today", nor the message's
    if (t.look == Look::Large && t.front != Front::None) today_ = false;
    if (t.look == Look::Large) reading_ = t.front == Front::Chat;   // also one that came by itself
    // a hold on the time bar ends, without a jump, where the card loses the bar
    if (pressed_ == Control::Seek && !(t.look == Look::Large && t.front == Front::Music && seekable(extras_, dur_))) pressed_ = Control::None;

    // the dot of the microphone or the camera makes a slim pill 12 wider at its right end
    const double extra = (mic_ || camera_) && !off_ ? 12 : 0;
    const double slim = extra + (words ? metrics_.helpSlim : t.front == Front::Help ? 193
                                 : t.note == NoteKind::Trouble && helpTrouble_ != HelpTrouble::None ? 230
                                 : t.note == NoteKind::Meeting ? metrics_.meetingSlim
                                 : t.front == Front::Claude ? metrics_.claudeSlim
                                 : t.front == Front::Chat ? metrics_.chatSlim
                                 : t.note == NoteKind::Power ? 125
                                 : t.front == Front::None && soon() ? metrics_.soonSlim
                                 : t.lyr ? std::clamp(std::ceil(metrics_.widestLine) + 42.8 + 8 + 122, 193.0, 420.0)
                                         : 193);
    // a note with the song or Claude beside it as the circle: one brought in by a click, and a meeting in its 8 s
    // And a paused song stays reachable beside a timer or a meeting, however long it has been paused.
    t.alone = !musicOn && !claudeOn;
    const bool talking = t.note == NoteKind::Call && !ringing;   // the running call's pill or card
    const bool paused = music_ == Music::Paused && (hasCard(t.note) || talking);
    const bool beside = t.front == Front::Note &&
                        (paused || (!t.alone && (t.note == chosen_ || talking || (t.note == NoteKind::Meeting && meetingPill_ != 0))));
    const auto any = [this](ClaudeState state) {
        return std::any_of(sessions_.begin(), sessions_.end(), [&](const Tracked& e) {
            const Session* s = onScreen(e);
            return s && s->state == state;
        });
    };
    // The round lasts as long as what it began with: the paused song, Claude at work, the note.
    if (music_ != Music::Paused || t.front == Front::Claude || !claudeOn || any(ClaudeState::Done) || !has(round_) || rings())
        round_ = NoteKind::None;
    // Beside a note it is the song's cover, and Claude's mark where Claude asks or has finished; under the mouse it stays.
    t.cover = t.front == Front::Claude ||
              (t.front == Front::Note && (beside && !(onCircle && target_.front == Front::Note)
                                              ? (behind == Front::Music || paused) && !any(ClaudeState::Needs) && !any(ClaudeState::Done)
                                              : target_.cover)) ||
              // and a paused song that has given way to the time is its circle; under the mouse none comes
              (t.front == Front::None && music_ == Music::Paused && !(onPill && target_.gap == 0));
    // The circle belongs to the first of: Claude asks, a timer that has ended, a meeting, WhatsApp, a screenshot, Claude
    // has finished, a running timer, and else Claude at work or the song's cover. mark: it would show Claude's.
    const bool mark = t.front == Front::Music || (t.front == Front::Note && !t.cover);
    const bool timer = timerTotal_ != 0 && t.note != NoteKind::Timer && round_ != NoteKind::Timer;   // not while the pill shows it
    const bool put = talk && t.note != NoteKind::Call;   // a running call that is not in the pill
    t.sign = mark && any(ClaudeState::Needs) ? Sign::None
           : put                              ? Sign::Call
           : timer && rings()                 ? Sign::Timer
           : has(NoteKind::Meeting) && t.note != NoteKind::Meeting && round_ != NoteKind::Meeting ? Sign::Meeting
           : waiting_ && (chatAt_ == Never || !borrows || target_.sign == Sign::Chat) ? Sign::Chat   // where its pill comes, that is first
           : has(NoteKind::Shot) && t.note != NoteKind::Shot ? Sign::Shot
           : mark && any(ClaudeState::Done)   ? Sign::None
           : timer                            ? Sign::Timer
                                              : Sign::None;
    // under the mouse the circle does not change, nor does one come or go that would move the pill there
    if (onCircle || (onPill && !(musicOn && claudeOn))) t.sign = target_.gap > 0 ? target_.sign : Sign::None;  // gap 0: there is none
    if (t.sign == Sign::Call && !put) t.sign = Sign::None;   // there too: a call that is over is on no circle
    // The wave on the circle, whatever that showed, and where there was none it comes out. Under the mouse it goes as any.
    if (t.front == Front::Voice || t.front == Front::Help) t.sign = Sign::None;
    else if (voice) t.sign = Sign::Voice;
    // Beside a short note there is no circle. A lasting one with nothing else on has one for a second thing that waits.
    const bool stays = (onPill || onCircle) && target_.gap > 0;    // and under the mouse none goes
    const bool two = t.sign == Sign::Voice ||
                     (t.front == Front::Note ? !isShort(t.note) && (beside || (t.alone ? t.sign != Sign::None : stays))
                      : t.front == Front::None ? t.cover || t.sign != Sign::None
                                             : t.front != Front::Chat && t.front != Front::Voice && t.front != Front::Help && (musicOn || claudeOn) &&
                                                   ((musicOn && claudeOn) || t.sign != Sign::None));
    t.gap = two ? Gap : 0;
    t.pillL = -(slim + t.gap) / 2;
    t.pillR = t.pillL + slim;
    if (t.look == Look::Slim) t.w = slim, t.extra = extra, t.h = PillH, t.rTop = t.rBottom = R, t.y = Top;
    if (t.look == Look::Strip) t.h = t.rBottom = 4 / size_;  // the line is 4 px high at every size
    if (t.look == Look::Large) {
        t.w = menu_ ? kMenuWidth : LargeW;
        t.h = menu_ ? (keys_.open ? kKeysHeight : menuHeight(demo_, screens_ > 1))
              : t.front == Front::Help ? helpHeight(helpLines(), help_.state == Helping::Asking || helpAt_.r > helpAt_.l, help_.state == Helping::Asking)
              : t.front == Front::Note ? kNoteCard
              : t.front == Front::Claude ? metrics_.claudeLarge
              : t.front == Front::Chat ? messageHeight(metrics_.chatLines, metrics_.chatBubbles)
              : t.front == Front::None ? todayHeight(later(), typing_) : 200.5 + (t.lyr ? 50 : 0);
        t.rTop = t.rBottom = std::min(44.0, t.h / 2);  // the Claude card alone is that low
        t.y = Top;
    }
    t.split = t.look == Look::Slim && t.gap > 0 ? 1 : 0;
    t.p = t.look == Look::Large && t.front == Front::Music ? 1 : 0;
    if (t.split == 0) anchored_ = false;  // no circle, nothing to hold in place
    // Held in place, the circle stays at anchorX_. Else the dot's room goes to the right: everything keeps its distance
    // from the pill's left end.
    const double held = anchored_ ? anchorX_ + R - t.w / 2 - Gap * t.split / 2 : 0;
    const double grown = anchored_ ? 0 : extra / 2;
    const double offset = held + (t.look == Look::Slim ? grown : 0);
    t.left = -(t.w + Gap * t.split) / 2 + offset;
    t.pillL += held + grown, t.pillR += held + grown;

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
        for (const Session& s : ordered(true)) kept.push_back(s.id);
    kept_ = std::move(kept);
    target_ = t;
    const double to[] = {t.w, t.h, t.rTop, t.rBottom, t.y, t.p, t.lyr ? 1.0 : 0, t.lyr ? 1.0 : 0, t.split, offset};
    for (int i = 0; i < Springs; ++i)
        if (i != Split) s_[i].to = to[i];
    arm();
}

bool Logic::opens(NoteKind kind) const { return hasCard(kind) || (kind == NoteKind::Call && talks() && call_.stage == CallStage::Runs); }

// What waits for a turn that would run out unseen: its seconds are kept for later
void Logic::keepTurns() {
    for (auto& e : sessions_)
        if (e.takeUntil != 0 && e.takeUntil != Never) e.owed = std::max({e.owed, .3, e.takeUntil - t_}), e.takeUntil = 0;
}

Logic::Buttons Logic::buttons() const {
    if (target_.front == Front::Help)   // on its card as on its pill
        return help_.state == Helping::Asking && !hearsForHelp() ? Buttons{helpAsks_, {}, helpLines(), false, 3} : Buttons{};
    if (target_.look != Look::Large) return {};
    if (target_.note == NoteKind::Call) return {call_.id, {}, 0, false, rang_ ? 1 : 2};
    if (target_.front != Front::Claude) return {};
    const auto list = shown();
    if (list.empty()) return {};
    const CardTop card = cardTop(list[0], metrics_.claudeLines);
    // while a spark runs the card still has what was there before: never an answer to a request that has gone
    const bool current = std::any_of(sessions_.begin(), sessions_.end(), [&](const Tracked& e) {
        return e.latest.id == list[0].id && e.latest.request == list[0].request;
    });
    if (!card.deny || !current) return {};
    return {list[0].request, list[0].ask, card.lines, card.allow};
}

// Claude's buttons lie still from when the island has come to rest with them, a call's from when they can be seen. A
// change of what they are, or of where, starts that again, and with it the move they need.
// And a held button belongs to what was under it as it went down: another request, text or place ends a press on Allow or
// Deny, another conversation one on the arrow or a row.
void Logic::arm() {
    const Buttons b = buttons();
    if (answers(pressed_) ? !(b == rested_) : sessionAt(pressed_) != pressedOn_) pressed_ = Control::None;
    const bool there = b.request != 0 && (b.call == 1 || b.call == 2 ? layer(Nl).opacity > Seen : !moving());
    if (there && restedAt_ != Never && b == rested_) return;
    rested_ = b;
    restedAt_ = there ? t_ : Never;
    over_ = Control::None;
}

// ---------------------------------------------------------------- time and motion

double Logic::due() const {
    double d = std::min({restDue_, leaveDue_, repeatAt_, chatAt_, timerEnd_, meetingAt_, sureUntil_, demoDone_});
    // an hour before a meeting the empty island's pill begins to say it
    if (!meetingId_.empty() && meetingStart_ - 3600 > t_) d = std::min(d, meetingStart_ - 3600);
    for (const double at : saidUntil_) d = std::min(d, at);
    if (!hovering_)   // nothing expires under the pointer
        for (const double at : {meetingPill_, meetingUntil_, shotPill_, shotUntil_})
            if (at != 0) d = std::min(d, at);
    if (!hovering_ && linger_ != 0) d = std::min(d, linger_);
    if (chatUntil_ != 0 && !(hovering_ && target_.front == Front::Chat)) d = std::min(d, chatUntil_);   // as a short note
    if (short_ != NoteKind::None && !(hovering_ && shortOut())) d = std::min(d, shortUntil_);   // one that only waits lapses anyway
    if (talks() && call_.stage == CallStage::Ended) d = std::min(d, overAt_ + 2);   // under the mouse too
    if (!hovering_ && readUntil_ != 0) d = std::min(d, readUntil_);
    for (const auto& e : sessions_) {
        d = std::min(d, e.revealAt);
        if (!hovering_ && e.takeUntil != 0) d = std::min(d, e.takeUntil);  // nothing expires under the pointer
    }
    return d;
}

void Logic::fire(double now) {
    if (now >= restDue_) { restDue_ = Never; openUp(); }
    // "Sure?" and "Copy the key first" have had their time, under the mouse too
    if (now >= sureUntil_) keys_.sure = -1, sureUntil_ = Never;
    for (int i = 0; i < kKeys; ++i)
        if (now >= saidUntil_[i]) said_[i] = KeyLine::None, saidUntil_[i] = Never;
    if (now >= demoDone_) demoDone_ = Never, engine_ = Updating::UpToDate, row_ = menu_ ? engine_ : Updating::Idle;
    if (now >= leaveDue_) leave(now);
    if (!hovering_ && linger_ != 0 && now >= linger_) linger_ = 0;
    if (now >= chatAt_) chatAt_ = Never, chatUntil_ = now + (words_.empty() ? 5 : readTime(words_));
    if (chatUntil_ != 0 && now >= chatUntil_ && !(hovering_ && target_.front == Front::Chat)) chatUntil_ = 0;
    if (short_ != NoteKind::None && now >= shortUntil_ && !(hovering_ && shortOut())) short_ = NoteKind::None;
    if (now >= meetingAt_) {   // it appears, and again as it starts: a spark and its pill for 8 s
        meetingAt_ = now < meetingStart_ ? meetingStart_ : Never;
        round_ = NoteKind::None;
        if (now < meetingStart_ + 300) {
            meetingUntil_ = meetingStart_ + 300, meetingPill_ = now + 8;
            if (!off_) sparkAt_ = now;
        }
    }
    if (!hovering_) {
        if (meetingPill_ != 0 && now >= meetingPill_) meetingPill_ = 0;
        if (meetingUntil_ != 0 && now >= meetingUntil_) dropMeeting();
        if (shotPill_ != 0 && now >= shotPill_) shotPill_ = 0;
        if (shotUntil_ != 0 && now >= shotUntil_) dropShot(), actions_.push_back({Action::ShotGone});
    }
    if (now >= timerEnd_) {   // one sound, and the spark every 5 s as for a question, until it is clicked away
        timerEnd_ = Never;
        if (!off_) actions_.push_back({Action::Ring}), sparkAt_ = now, repeatAt_ = now + Again;
    }
    if (now >= repeatAt_) sparkAt_ = repeatAt_, repeatAt_ += Again;  // only light: nothing else moves or restarts
    // an answer that has been read; the mouse on it keeps it
    if (!hovering_ && readUntil_ != 0 && now >= readUntil_) actions_.push_back({Action::HelpStop}), readUntil_ = Never;
    for (auto& e : sessions_) {
        if (now >= e.revealAt) reveal(e, now);
        if (!hovering_ && e.takeUntil != 0 && now >= e.takeUntil) e.takeUntil = holds(e) ? Never : 0;
    }
}

// Timers split the way, so a late caller sees the same motion as one that woke exactly on time.
void Logic::advance(double now) {
    born_ = std::min(born_, now);
    // the PC slept or the loop was held up: one spark now and the rhythm from here, the missed ones stay missed
    if (now - repeatAt_ > Late) repeatAt_ = now;
    if (now - timerEnd_ > Late) timerEnd_ = now;   // and a timer that ran out meanwhile ends now: its rhythm starts here too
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
        case Sw: return look == Look::Slim && front == Front::Chat;
        // WhatsApp's logo and ring on the circle. A circle on its way into the pill keeps them
        case Cw: return target_.sign != Sign::None || (target_.split == 0 && s_[Split].x > .15 && ramp_[Cw] > 0);
        case Sm: return look == Look::Slim && front == Front::Music;
        case Cl: return look == Look::Slim && front == Front::Claude;
        case Sn: return look == Look::Slim && front == Front::None;
        case Td: return look == Look::Large && front == Front::None;
        case Vo: return look == Look::Slim && front == Front::Voice;
        case Hp: return look == Look::Slim && front == Front::Help;
        case Hc: return look == Look::Large && front == Front::Help;
        case Ms: return look == Look::Large && front == Front::Chat;
        case Nt: return look == Look::Slim && front == Front::Note;
        case Nl: return look == Look::Large && front == Front::Note;
        case Dt: return (mic_ || camera_ || (look == Look::Strip && live())) && !off_;   // in every look, also on the line
        // The cover and the wave come in once a closing card is nearly the pill: not into its top corners over its words
        case Mu: return look != Look::Strip && front == Front::Music && (look == Look::Large || ramp_[Mu] > 0 || s_[H].x <= Closed);
        default: return target_.cover;   // Ci
    }
}

bool Logic::voiceLive() const {
    return dictating_ != Dictating::No || std::any_of(voice_, voice_ + kVoice, [](double v) { return v != 0; });
}

bool Logic::waveVisible() const {
    return music_ == Music::Playing && target_.look != Look::Strip && target_.front == Front::Music &&
           !(target_.look == Look::Slim && target_.lyr);
}

// the dot, the word or the ring of a session at work is on screen
bool Logic::blueSeen() const {
    const auto list = shown();
    const auto works = [](const Session& s) { return s.state == ClaudeState::Working; };
    if (target_.look == Look::Strip || list.empty()) return false;
    if (target_.look == Look::Large)  // the card has every session, the player and the menu none
        return target_.front == Front::Claude && std::any_of(list.begin(), list.end(), works);
    // slim: the word on Claude's pill, or the ring beside a song, which says the most urgent of all
    if (target_.front == Front::Claude) return works(list[0]);
    return urgent(list) == ClaudeState::Working && target_.split > 0 && target_.sign == Sign::None && !target_.cover;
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
    if (moving() || waveVisible() || voiceLive()) {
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
        if (i == Cw && s_[Split].x <= .15) ramp_[i] = wanted(i) ? r.full : 0;  // unseen, it changes at once
    }

    const bool playing = music_ == Music::Playing;  // no music draws like paused music
    paused_ = std::clamp(paused_ + (playing ? -dt : dt) / .2, 0.0, 1.0);
    if (playing && wake_ > 0) wake_ -= dt;
    else amp_ = std::clamp(amp_ + (playing ? dt / .22 : -dt / .35), 0.0, 1.0);
    if (voiceLive()) {
        // the stream moves on 30 times a second; each bar follows its place in it, the middle one the newest
        if (dictating_ == Dictating::Listening && t >= heardAt_) {
            std::copy_backward(heard_, heard_ + kVoice - 1, heard_ + kVoice);
            heard_[0] = voiceLevel_;
            heardAt_ = std::max(heardAt_ + 1.0 / 30, t);
        }
        // while the text is written they follow one soft ripple instead, from the middle outwards, once a second: `at` is
        // where it is, in bars. With animations off it stands still.
        const double at = reduced_ ? 4 : std::fmod(t - writingAt_, 1.0) * 16 - 2;
        for (int i = 0; i < kVoice; ++i) {
            const double to = dictating_ == Dictating::Listening ? heard_[i]
                            : dictating_ == Dictating::Writing ? .45 * std::max(0.0, 1 - std::abs(i - at) / 2.5) : 0;
            voice_[i] = follow(voice_[i], to, dt, 18);
            if (to == 0 && voice_[i] < .002) voice_[i] = 0;   // at rest: dots
        }
    }
    if (!waveVisible()) return;
    const double tall = std::lerp(18.0, 33.0, std::clamp(s_[P].x, 0.0, 1.0));  // never faster than 108 DIP/s up, 54 down
    const bool heard = t - levelsAt_ < .5;
    for (int i = 0; i < 6; ++i) {
        const double to = heard ? level_[i] : Outline[i] * (.75 + .25 * std::sin(2 * Pi * t / Period[i] + i));
        bars_[i] = follow(bars_[i], to, dt, tall);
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
    if (ramp == Lg || ramp == Cg || ramp == Mn || ramp == Nl || ramp == Hc || ramp == Ms) {
        const double at = ramp == Nl ? r + Sooner : r;
        return {static_cast<float>(curve(at, {{200, 0}, {270, .8}, {370, .9}, {430, 1}})),
                static_cast<float>(curve(at, {{200, 10}, {270, 3}, {330, 1.2}, {430, 0}}))};
    }
    const double o = ramp == Mu ? std::min(1.0, r / Rates[Mu].full) : std::clamp((r - 130) / 100, 0.0, 1.0);
    return {static_cast<float>(o), static_cast<float>((1 - o) * 6)};
}

const Frame& Logic::step(double now) {
    if (levelsNew_) levelsAt_ = now, levelsNew_ = false;
    advance(now);
    hover(now);
    aim();
    light(now);
    if (going_ && !asked_ && !moving()) actions_.push_back({Action::Move}), asked_ = true;  // the line: nothing jumps now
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
    f.keys = page();
    f.update = row_;
    f.slimMusic = layer(Sm);
    f.slimClaude = layer(Cl);
    f.slimNone = layer(Sn);
    f.today = layer(Td);
    f.soon = soon();
    f.later = later();
    f.picking = picking_;
    f.typing = typing_;
    f.marked = marked_;
    f.shared = layer(Mu);
    f.circleCover = static_cast<float>(std::min(1.0, ramp_[Ci] / (reduced_ ? Reduced : Rates[Ci]).full));
    f.circleSign = static_cast<float>(std::min(1.0, ramp_[Cw] / (reduced_ ? Reduced : Rates[Cw]).full));
    // it stays while anything of it is seen, so that it can fade out
    if (target_.sign != Sign::None) f.sign = target_.sign;
    else if (f.circleSign == 0) f.sign = Sign::None;
    f.slimChat = layer(Sw);
    f.largeChat = layer(Ms);
    f.chatOld = now >= came_ + 60;
    f.slimVoice = layer(Vo);
    for (int i = 0; i < kVoice; ++i) f.voice[i] = static_cast<float>(voice_[i]);
    f.trouble = trouble_;
    f.helpTrouble = helpTrouble_;
    if (target_.front == Front::Help) f.helping = hearsForHelp() ? Helping::No : help_.state;   // as note: it stays while seen
    f.slimHelp = layer(Hp);
    f.largeHelp = layer(Hc);
    f.slimNote = layer(Nt);
    f.largeNote = layer(Nl);
    f.dot = static_cast<float>(std::min(1.0, ramp_[Dt] / (reduced_ ? Reduced : Rates[Dt]).full));
    // it keeps its colour while it goes. On the line a running call is its green right end.
    const bool green = target_.look == Look::Strip && live();
    if (mic_ || camera_ || green) f.dotGreen = camera_ || green;
    if (target_.note != NoteKind::None) f.note = target_.note;   // as sign: it stays while anything of it is seen
    else if (f.slimNote.opacity == 0 && f.largeNote.opacity == 0) f.note = NoteKind::None;
    if (timerTotal_ != 0) {   // they stay as they were while the note fades out
        const double rest = timerEnd_ < Never ? std::max(0.0, timerEnd_ - now) : timerRest_;
        f.timerLeft = rings() ? 0 : std::max(1, static_cast<int>(std::ceil(rest - 1e-7)));   // 0 only once it has rung
        f.timerShare = static_cast<float>(f.timerLeft / timerTotal_);
        f.timerPaused = timerRest_ != 0;
        f.timerEnded = rings();
    }
    if (meetingUntil_ != 0) f.meetingIn = static_cast<int>(std::max(0.0, std::ceil((meetingStart_ - now - 1e-7) / 60)));
    if (talks())   // as the timer's: it stays while the pill fades out
        f.callTime = call_.stage == CallStage::Connects ? 0
                   : std::max(0, static_cast<int>((call_.stage == CallStage::Ended ? call_.until : now) - call_.since + 1e-7));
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
    f.pulse = reduced_ ? 1 : pulseAt(now);
    return f;
}

double Logic::nextWake(double now) const {
    const bool animating = now - sparkAt_ < .9 || (!reduced_ && (now - glyphAt_ < .5 || now - savedAt_ < .5 || now - lineAt_ < .32));
    if (dirty_ || animating || moving() || !actions_.empty()) return 0;
    double d = std::min(due(), unlitAt_);  // not a timer of advance(): step() alone looks at it
    if (now < deafUntil_) d = std::min(d, deafUntil_);  // nor this: a button under a still mouse lights then
    if (waveVisible() || voiceLive()) d = std::min(d, now + 1.0 / 30);
    // "Looking" and "Clicking" pulsate as what is blue does
    if (!reduced_ && target_.front == Front::Help && !hearsForHelp() && (help_.state == Helping::Looking || help_.state == Helping::Doing))
        d = std::min(d, now + 1.0 / 15);
    if (!reduced_ && blueSeen()) d = std::min(d, now + 1.0 / 15);  // the pulse, which needs no more
    if (showing_ && metrics_.title > TitleRoom) {
        const double phase = std::fmod(now - marqueeFrom_, TitleWait + (metrics_.title + TitleGap) / TitleSpeed);
        if (phase >= TitleWait) return 0;
        d = std::min(d, now + TitleWait - phase);
    }
    // a running timer counts its seconds while it is seen
    if (target_.look != Look::Strip && timerEnd_ < Never && (target_.note == NoteKind::Timer || (target_.split > 0 && target_.sign == Sign::Timer)))
        d = std::min(d, timerEnd_ - std::ceil(timerEnd_ - now - 1e-7) + 1);
    // a running call its own
    if (target_.look != Look::Strip && target_.note == NoteKind::Call && call_.stage == CallStage::Runs)
        d = std::min(d, call_.since + std::floor(now - call_.since + 1e-7) + 1);
    // and a meeting its minutes
    if (target_.look != Look::Strip && has(NoteKind::Meeting) && now < meetingStart_ &&
        (target_.note == NoteKind::Meeting || (target_.split > 0 && target_.sign == Sign::Meeting)))
        d = std::min(d, meetingStart_ - (std::ceil((meetingStart_ - now - 1e-7) / 60) - 1) * 60);
    // the message's card says "now" for a minute
    if (target_.look == Look::Large && target_.front == Front::Chat && now < came_ + 60) d = std::min(d, came_ + 60);
    // the large Claude look counts each session's seconds
    if (target_.look == Look::Large && target_.front == Front::Claude)
        for (const Session& s : shown()) d = std::min(d, s.since + std::floor(now - s.since) + 1);
    return d;
}

std::vector<Action> Logic::actions() { return std::exchange(actions_, {}); }
