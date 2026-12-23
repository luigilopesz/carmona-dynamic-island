// What the island shows, when, and how it moves. No Windows header, no clock, no thread:
// time only ever comes in as `now` (seconds, any origin), so a test can play a minute in a millisecond.
// All coordinates are island coordinates: DIP at size 100 %, x from the middle of the screen, y from its top.
#pragma once
#include "frame.h"
#include <limits>

struct Action { enum Kind { Toggle, Next, Prev, OpenSession, OpenSpotify, ModeChanged, Shuffle, Loop, Save, Menu, Seek } kind; std::string session; Control item = Control::None; double at = 0; bool shuffle = false; Repeat loop = Repeat::Off; };   // at: where Seek goes, seconds; shuffle, loop: what those two ask for

class Logic {
public:
    Logic();
    void music(Music m, bool hasLyrics, double now);          // state from the player
    void track(double pos, double dur, double now);           // position is extrapolated while playing
    void player(const Extras& e, double now);                 // shuffle, loop and the "+" as they are now
    void newSong(double now);                                 // resets the scrolling title
    void line(double now);                                    // the lyric line changed
    void sessions(const std::vector<Session>& s, bool claudeInFront, double now);  // `since` must not change while the state does not
    void metrics(const Metrics& m);
    void fullScreen(bool on, double now);
    void reducedMotion(bool on);                              // short fades, no spring, no blur
    void mode(bool lyrics);                                   // restored at start
    void levels(const float (&v)[6]);                         // 0..1 per bar (share of the tallest), newest sound
    // The pointer. While the island is open or closing the caller must keep reporting where the pointer is, also outside the
    // shape, and pointerGone() means the POINTER left, not that the shape shrank away from a still pointer.
    void pointer(float x, float y, double now);
    // Where the pointer lies as the shape is about to change under it. While the island is not in use nothing may have
    // reported it, so this is no move, only what the next report is compared with: without it, the report Windows then
    // makes of a still pointer would count as one.
    void pointerSeen(float x, float y);
    void pointerGone(double now);
    void press(float x, float y, double now);
    void release(float x, float y, double now);
    // Another window took the mouse: the press that is down gets no release.
    void cancel(double now);
    // Ctrl and Alt as they are now, told after the report of where the pointer is. With Ctrl on the island it is
    // see-through until the pointer has left: not in use, and the caller lets every click through.
    void keys(bool ctrl, bool alt, double now);
    bool seeThrough() const { return through_; }
    bool onShape() const;                                     // the pointer is on the pill, the circle or the card
    // The wheel turned on the island (tell where the pointer is first): a turn tucks it away into the line, one there
    // or on the pill that comes out brings it back.
    void wheel(int delta, double now);
    // A right click there: the island opens into its menu, in any look, and a second one takes the menu away. demo: with
    // the made-up player's choices. What is chosen comes out of actions() as Menu; a size and the switch leave it open.
    void rightClick(float x, float y, bool demo, double now);
    // Every length on screen is k times as large from now on. The line stays 4 px high, and a pointer that lies still,
    // now elsewhere in island coordinates, has not moved.
    void size(double k, double now);
    // Keep reporting the pointer while this says so: it is in use on the island, the island still moves, or it is
    // see-through, when no window of ours hears of the pointer at all.
    bool pointerMatters() const { return through_ || hovering_ || moving(); }
    // "Pause the island": only the line, hover does nothing, no alert and no spark.
    void pauseIsland(bool on, double now);
    // Call step after every event. nextWake says when to call it again if nothing happens.
    const Frame& step(double now);                            // advances the motion to `now`
    double nextWake(double now) const;                        // 0: draw again now; infinity: sleep until an event
    std::vector<Action> actions();                            // returns and clears
    // Sessions in display order, [0] in the pill. It also changes by itself (the spark ends), so compare after step.
    std::vector<Session> shown() const;
    // Where the song is, as the dot has it (a hold aside): after a jump the wanted place, before the player says so.
    double posAt(double now) const;

private:
    static constexpr double Never = std::numeric_limits<double>::infinity();

    struct Spring { double x = 0, v = 0, to = 0; };
    enum { W, H, RT, RB, Y, P, LY, LM, Split, Dx, Springs };
    enum { Lg, Cg, Sm, Cl, Sn, Mu, Ci, Mn, Ramps };
    struct Box { double l, t, r, b; };

    // Where everything is heading: the island "as it will be when the motion ends".
    struct Target {
        Look look = Look::Strip;
        Front front = Front::None;
        bool lyr = false;
        double w = 120, h = 4, rTop = 0, rBottom = 4, y = 0, split = 0, p = 0;
        double left = -60;                    // of the pill or card
        double pillL = -62.5, pillR = 62.5;   // where this is as a slim pill
        double gap = 0;                       // what the circle adds beside that pill
    };

    struct Tracked {
        Session latest, before;               // `before` stays on screen while the spark runs
        bool hadBefore = false, dismissed = false;
        double revealAt = Never;              // Never: `latest` is what is shown
        double takeUntil = 0;                 // holds the pill until then; 0: no alert; Never: until answered or the song plays
        double owed = 0;                      // seconds of takeover waiting for the large player to close
        bool missed = false;                  // a question that has not had the pill, as the island was away
    };

    // state from outside
    Music music_ = Music::None;
    bool hasLyrics_ = false, lyrics_ = false, full_ = false, reduced_ = false, dirty_ = false, off_ = false;  // off_: paused from the menu
    double pos_ = 0, dur_ = 0, posTime_ = 0;
    Metrics metrics_;
    float level_[6] = {};
    bool levelsNew_ = false;
    double levelsAt_ = -Never;
    std::vector<Tracked> sessions_;
    std::vector<Action> actions_;
    Extras extras_;                           // shuffle, loop and the "+"
    double savedAt_ = -Never;                 // when the song was last saved or removed
    // Shuffle and loop as a click last asked for them, until the player reports that, 2 s at most. Its news is 0.2 to
    // 0.8 s late, and a second click in that time counts from what was asked.
    bool shuffleAsked_ = false;
    Repeat loopAsked_ = Repeat::Off;
    double shuffleUntil_ = 0, loopUntil_ = 0;
    double soughtUntil_ = 0;                  // after a jump: until then a report of another place is an old one

    // pointer and hover
    double px_ = 0, py_ = 0, heldX_ = 0, heldY_ = 0, openedL_ = 0, openedR_ = 0, anchorX_ = 0;
    bool havePos_ = false, present_ = false, hovering_ = false, open_ = false, suppress_ = false,
         fromStrip_ = false, held_ = false, stay_ = false, anchored_ = false;
    Control pressed_ = Control::None;
    Control lit_ = Control::None;             // the button the mouse is on
    // The circle's choice, over what the rules would put in front. Music: until Claude's circle is clicked or there is no
    // song. Claude: until the sessions change.
    Front forced_ = Front::None;
    bool through_ = false;                    // see-through, by Ctrl
    Box from_{};                              // what it showed when that began
    bool tucked_ = false;                     // tucked away by the wheel: as in full screen, until the wheel again
    bool gone_ = false;                       // just tucked: moving onto what still shows does not bring it back
    double wheelAt_ = -Never;                 // the wheel's last step
    int steps_ = 0;                           // of a turn that has not made its change yet
    int way_ = 0;                             // of the turn that made the last change: 1, -1, or 0 once the wheel was still
    bool menu_ = false, demo_ = false;        // the menu is open, and with the demo choices
    bool menuLeft_ = false;                   // it is closing because the pointer left: moving back onto it brings it back
    double size_ = 1;                         // what every length is multiplied by
    std::vector<std::string> kept_;           // the sessions as the Claude card has them until it has closed; empty: no card

    // deadlines; 0 in linger_ means not lingering, Never elsewhere means not armed
    double linger_ = 0, restDue_ = Never, leaveDue_ = Never, repeatAt_ = Never, unlitAt_ = Never;

    // motion
    double t_ = 0;
    Target target_;
    Spring s_[Springs];
    double response_ = .53, damping_ = .76, area_ = 120 * 4;
    bool quick_ = false;                      // the wheel's collapse, until the target's size changes again
    double ramp_[Ramps] = {};                 // ms
    double paused_ = 1, amp_ = 0, wake_ = 0;   // at rest as with no music
    double torn_ = 0, stretch_ = 0, farthest_ = 0;   // the second circle's neck, stretch and swing: see substep()
    double bars_[6] = {};
    Spring squish_;                           // of a turn downwards, in notches, at rest 0: the picture's alone

    // clocks
    bool showing_ = false;                    // the large player is up
    double marqueeFrom_ = 0, marquee_ = 0, sparkAt_ = -Never, glyphAt_ = -Never, lineAt_ = -Never;
    Frame frame_;

    void advance(double now);
    void integrate(double to);
    void substep(double dt, double t);
    void aim();
    void hover(double now);
    void light(double now);
    void leave(double now);
    void openUp();
    void closeMenu();                         // by a choice or a second right click
    void fire(double now);
    double due() const;
    void act(Control c);
    Layer layer(int ramp) const;
    Control controlAt(double x, double y) const;
    Box place() const;                        // the slim pill and its circle
    double share() const;                     // of the circle's room that the pill has given way for
    bool onlyTheLine() const { return full_ || tucked_; }
    bool inside() const;
    bool canOpen() const;
    bool wanted(int ramp) const;
    bool moving() const;
    bool waveVisible() const;
    void reveal(Tracked& e, double now);
    void comeBack(double now);
    const Session* onScreen(const Tracked& e) const;  // null: not shown
    bool anyShown() const;
    bool anyNeeds() const;
    // a question over a paused song: once Claude has the pill for it, it keeps the pill
    bool holds(const Tracked& e) const { return e.latest.state == ClaudeState::Needs && music_ == Music::Paused; }
    double timeAt(double x) const;            // under x on the time bar, stopping at its ends
};
