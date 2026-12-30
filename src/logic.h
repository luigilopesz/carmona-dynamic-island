// What the island shows, when, and how it moves. No Windows header, no clock, no thread:
// time only ever comes in as `now` (seconds, any origin), so a test can play a minute in a millisecond.
// All coordinates are island coordinates: DIP at size 100 %, x from the middle of the screen, y from its top.
#pragma once
#include "frame.h"
#include <limits>

struct Action { enum Kind { Toggle, Next, Prev, OpenSession, OpenSpotify, ModeChanged, Shuffle, Loop, Save, Menu, Seek, OpenWhatsApp,
    Ring, OpenShot, DragShot, ShotGone, OpenMeeting, Allow, Deny, Move, Accept, Decline, HangUp, Mute, ShowCall,
    Finish, ChooseKey, StopChoosing, HelpOk, HelpStop, ChooseAskKey, StopChoosingAsk, GetKey, PasteKey, RemoveKey, CheckUpdate, Connect, TryKeys, OpenClaude,
    TypeTown, TakeTown, CloseTown } kind; std::string session; Control item = Control::None; double at = 0; bool shuffle = false; Repeat loop = Repeat::Off; unsigned request = 0; };
// at: where Seek goes, seconds; shuffle, loop: what those two ask for; session: of OpenSession, Allow and Deny, and of
// OpenMeeting the meeting's id; request: the one Allow or Deny was clicked for, or the call's id for Accept, Decline,
// HangUp, Mute (the other way round than it is) and ShowCall (WhatsApp's window comes back, to the front)
// Finish: a click on the dictation's wave. ChooseKey, StopChoosing: the menu's "Dictation key". HelpOk: the owner's click
// on the assistant's OK. HelpStop: it is over, by its Stop, by a click on what it shows or because an answer's reading
// time is. ChooseAskKey, StopChoosingAsk: the menu's "Assistant key".
// GetKey, PasteKey, RemoveKey, Connect: a button of the API keys page; request: which of its four. TryKeys: that page
// has opened.
// TypeTown: the town's page of "Today" has opened, and the keys are wanted. TakeTown: its row request was taken.
// CloseTown: it has closed, whether one was taken or not.
// Move: another monitor was chosen (a Menu action, earlier) and the island is only its line now: put it there, then
// call moved().

// The hand's way from a wheel's delta, up above 0. A touchpad's page follows the fingers, so
// its delta is turned round, unless the owner has set "Down motion scrolls down": ScrollDirection, 0 or missing: follows.
constexpr int handWay(int delta, bool touchpad, unsigned long scrollDirection) { return touchpad && !scrollDirection ? -delta : delta; }

// What the town's page takes of the keys besides what is typed. Esc: also where the keys are gone.
enum class TownKey { Up, Down, Enter, Esc };

class Logic {
public:
    struct Box { double l, t, r, b; };
    Logic();
    void music(Music m, bool hasLyrics, double now);          // state from the player
    void track(double pos, double dur, double now);           // position is extrapolated while playing
    void player(const Extras& e, double now);                 // shuffle, loop and the "+" as they are now
    void newSong(double now);                                 // resets the scrolling title
    void line(double now);                                    // the lyric line changed
    void sessions(const std::vector<Session>& s, double now);  // `since` must not change while the state does not
    // WhatsApp, told whenever something changed. arrived counts up with each message; unread: not opened since.
    // who, words: of the newest one. With words its turn is the card, without them the slim pill.
    void chat(unsigned arrived, bool unread, double now, const std::wstring& who = {}, const std::wstring& words = {});
    // A call, told whenever it changes; id 0: none. While it rings it goes over everything else;
    // accepted, it has the pill for as long as it runs. since and until: as `now`.
    void call(const Call& c, double now);
    // Dictation, told whenever its news changes. While there is one the wave is on
    // screen: in the pill with nothing else on or only the line, else on the circle. One more trouble: a short note.
    void dictation(const Dictation::News& n, double now);
    void voice(float level);                                  // 0..1, the newest loudness, as levels()
    // The assistant, told whenever its news changes. target: what the ring is round, in
    // island coordinates; r <= l: none. From the first word of a question (Dictation::News::forAssistant) until it is over
    // it has the island, over everything but a ringing call, and never covers the target. Its sizes are metrics()'s.
    void assistant(const Assistant::News& n, const Box& target, double now);
    // The notes, the timer and the dot, told when something changed. What each does: docs/plan.md, section 2.
    void notice(NoteKind kind, double seconds, double now);   // Power or Headphones: a short note in the pill
    void timer(double seconds, double now);                   // starts one; 0: none
    void shot(unsigned arrived, bool waiting, double now);    // a new screenshot, as chat() has a message
    // empty id: none; same clock as `now`, as is midnight: a start before it is today's
    void meeting(const std::string& id, double start, double end, double now, double midnight = Never);
    void device(bool mic, bool camera, double now);           // in use now
    void metrics(const Metrics& m);
    void fullScreen(bool on, double now);
    void reducedMotion(bool on);                              // short fades, no spring, no blur
    void mode(bool lyrics);                                   // restored at start
    void levels(const float (&v)[6]);                         // 0..1 per bar (share of the tallest), newest sound
    // The pointer. While the island is open or closing the caller must keep reporting where the pointer is, also outside the
    // shape, and pointerGone() means the POINTER left, not that the shape shrank away from a still pointer.
    // real, here and for press and release: it came from the hardware, not from a program. Allow and Deny take no other.
    void pointer(float x, float y, double now, bool real = true);
    // Where the pointer lies as the shape is about to change under it. While the island is not in use nothing may have
    // reported it, so this is no move, only what the next report is compared with: without it, the report Windows then
    // makes of a still pointer would count as one.
    void pointerSeen(float x, float y);
    void pointerGone(double now);
    void press(float x, float y, double now, bool real = true);
    void release(float x, float y, double now, bool real = true);
    // Another window took the mouse: the press that is down gets no release.
    void cancel(double now);
    // Ctrl and Alt as they are now, told after the report of where the pointer is. With Ctrl on the island it is
    // see-through until the pointer has left: not in use, and the caller lets every click through.
    void keys(bool ctrl, bool alt, double now);
    bool seeThrough() const { return through_ || helpThrough_; }
    bool onShape() const;                                     // the pointer is on the pill, the circle or the card
    // The wheel turned on the island or near it (tell where the pointer is first): a turn up tucks it away into the line,
    // one down there or on the pill that comes out brings it back. delta: the hand's way, see handWay(). touchpad: inside
    // a swipe a turn round counts from its second step. held: Ctrl, Alt or a mouse button is down, and then only what the
    // island shows takes the turn.
    void wheel(int delta, double now, bool touchpad = false, bool held = false);
    // Where the pointer can be for wheel() to take a turn: near the slim pill, and on what the island shows.
    Box reach() const;
    // A right click there: the island opens into its menu, in any look, and a second one takes the menu away. demo: with
    // the made-up player's choices. What is chosen comes out of actions() as Menu; a size and the switch leave it open.
    void rightClick(float x, float y, bool demo, double now);
    // Every length on screen is k times as large from now on. The line stays 4 px high, and a pointer that lies still,
    // now elsewhere in island coordinates, has not moved.
    void size(double k, double now);
    // The monitors, told when they change: how many the menu offers and which one the island is on, as in MenuText.
    void screens(int count, int at, double now);
    void moved(double now);                                   // after Move: it comes out of the line
    // The town's page, told as what is typed or found there changes. rows: how many there are to take; coming: the
    // answer to what is typed now is still to come.
    void towns(int rows, bool coming, double now);
    void townKey(TownKey key, double now);
    bool typing() const { return typing_; }                   // the page is open
    // What lies at the i-th entry of the menu's API keys page (None, Saved, Works; of a sign-in Browser, Failed, Ended), or
    // that it is being tried
    // (Checking), for the calendar's entry also Browser, Failed and Ended, or what became of a Paste there (Copy, Refused,
    // Workspace), which stands until the next click on that entry or until the menu closes, "Copy the key first" for 4 s
    // at most.
    void apiKey(int i, KeyLine l, double now);
    void shutMenu(double now);                                // a sign-in has opened the browser: the menu goes
    // Where looking for a newer island stands, as the engine says it: the menu's update row. A click on that row asks for
    // it (Action::CheckUpdate) and says "Checking" at once; how it ends stands until the menu closes or the next click.
    // With the demo choices on the menu nothing is asked: up to date after a second.
    void update(Updating u, double now);
    // Keep reporting the pointer while this says so: it is in use on the island, the island still moves, it is
    // see-through, or it lies where a circle was, when no window of ours hears of the pointer at all.
    bool pointerMatters() const { return through_ || hovering_ || moving() || circleAt_ != Never; }
    // "Pause the island": only the line, hover does nothing, no alert and no spark.
    void pauseIsland(bool on, double now);
    // Call step after every event. nextWake says when to call it again if nothing happens.
    const Frame& step(double now);                            // advances the motion to `now`
    double nextWake(double now) const;                        // 0: draw again now; infinity: sleep until an event
    std::vector<Action> actions();                            // returns and clears
    // Sessions in display order, [0] in the pill or on top of the card. It also changes by itself (the spark ends), so
    // compare after step.
    std::vector<Session> shown() const;
    // Where the song is, as the dot has it (a hold aside): after a jump the wanted place, before the player says so.
    double posAt(double now) const;

private:
    static constexpr double Never = std::numeric_limits<double>::infinity();

    struct Spring { double x = 0, v = 0, to = 0; };
    enum { W, H, RT, RB, Y, P, LY, LM, Split, Dx, Springs };
    // Hp, Hc: the assistant's pill and card; Td: the empty island's card; Ms: the message's
    enum { Lg, Cg, Sm, Cl, Sn, Mu, Ci, Mn, Sw, Cw, Nt, Nl, Dt, Vo, Hp, Hc, Td, Ms, Ramps };

    // Where everything is heading: the island "as it will be when the motion ends".
    struct Target {
        Look look = Look::Strip;
        Front front = Front::None;
        bool lyr = false;
        double w = 120, h = 4, rTop = 0, rBottom = 4, y = 0, split = 0, p = 0;
        double left = -60;                    // of the pill or card
        double pillL = -62.5, pillR = 62.5;   // where this is as a slim pill
        double gap = 0;                       // what the circle adds beside that pill
        Sign sign = Sign::None;               // what lies on the circle
        NoteKind note = NoteKind::None;       // what the pill or card shows with Front::Note
        bool cover = false;                   // the circle shows the song's cover, not Claude's mark
        bool alone = false;                   // no song and no session has a claim to the pill
        double extra = 0;                     // of w: the dot's room at the right end of a slim pill
    };

    struct Tracked {
        Session latest, before;               // `before` stays on screen while the spark runs
        bool hadBefore = false, dismissed = false;
        double revealAt = Never;              // Never: `latest` is what is shown
        double takeUntil = 0;                 // holds the pill until then; 0: no alert; Never: until answered or opened, or the song plays
        double owed = 0;                      // seconds of takeover waiting for the large player or the menu to close, or see waits()
        bool missed = false;                  // a question or a finish that has not had the pill, as the island was away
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
    double born_ = Never;                     // the first `now` it was told: when the island started
    std::vector<Action> actions_;
    Extras extras_;                           // shuffle, loop and the "+"
    double savedAt_ = -Never;                 // when the song was last saved or removed
    // Shuffle and loop as a click last asked for them, until the player reports that, 2 s at most. Its news is 0.2 to
    // 0.8 s late, and a second click in that time counts from what was asked.
    bool shuffleAsked_ = false;
    Repeat loopAsked_ = Repeat::Off;
    double shuffleUntil_ = 0, loopUntil_ = 0;
    double soughtUntil_ = 0;                  // after a jump: until then a report of another place is an old one
    double askedUntil_ = 0;                   // after a click asked for a conversation: until then another asks for none

    // pointer and hover
    double px_ = 0, py_ = 0, heldX_ = 0, heldY_ = 0, openedL_ = 0, openedR_ = 0, anchorX_ = 0;
    bool havePos_ = false, present_ = false, hovering_ = false, open_ = false, suppress_ = false,
         fromStrip_ = false, held_ = false, stay_ = false, anchored_ = false;
    Control pressed_ = Control::None;
    std::string pressedOn_;                   // the conversation a click on the held button would have opened then
    // The open card is the empty island's "Today", and on it Timer was picked: both as the next opening forgets them
    bool today_ = false, picking_ = false;
    // The town's page is open on it: the marked row, how many there are, whether an answer is coming, and Enter waiting
    bool typing_ = false, coming_ = false, enter_ = false;
    int marked_ = 0, rows_ = 0;
    bool reading_ = false;                    // the card that was opened is the message's
    Control lit_ = Control::None;             // the button the mouse is on
    double circleAt_ = Never;                 // the middle of the circle the mouse got onto, until it has left that spot
    // The circle's choice, over what the rules would put in front. Music: until Claude's circle is clicked or there is no
    // song. Claude: until the sessions change.
    Front forced_ = Front::None;
    bool through_ = false;                    // see-through, by Ctrl
    Box from_{};                              // what it showed when that began
    bool tucked_ = false;                     // tucked away by the wheel: as in full screen, until the wheel again
    bool gone_ = false;                       // just tucked: moving onto what still shows does not bring it back
    Box hid_{};                               // near it as the wheel last hid it
    int screens_ = 1, screen_ = 0;            // the monitors, as screens() said
    // Another monitor was chosen: only the line, and not in use, until moved(). asked_: Move is out.
    bool going_ = false, asked_ = false;
    double wheelAt_ = -Never;                 // the wheel's last step
    int steps_ = 0;                           // of a turn that has not made its change yet
    int way_ = 0;                             // of the turn that made the last change: 1, -1, or 0 once the wheel was still
    int run_ = 0;                             // the way the running turn goes: 1, -1, or 0 once the wheel was still
    bool against_ = false;                    // a touchpad's last step went the other way, and counted for nothing yet
    bool menu_ = false, demo_ = false;        // the menu is open, and with the demo choices
    bool menuLeft_ = false;                   // it is closing because the pointer left: moving back onto it brings it back
    double size_ = 1;                         // what every length is multiplied by
    // The menu's API keys page. keys_: whether it is shown, what lies at each entry, and whose Remove asks "Sure?" (until
    // sureUntil_). said_: what became of a Paste there, shown over that until a click on the entry, the menu's end or
    // saidUntil_.
    KeysPage keys_;
    KeyLine said_[kKeys]{};
    double saidUntil_[kKeys]{Never, Never, Never, Never}, sureUntil_ = Never;
    // The menu's update row. engine_: what was last heard of the looking; row_: what the row says, which is that, but how
    // it ended only while the menu has not closed since. demoDone_: when the made-up looking is over.
    Updating engine_ = Updating::Idle, row_ = Updating::Idle;
    double demoDone_ = Never;
    std::vector<std::string> kept_;           // the sessions as the Claude card has them until it has closed; empty: no card
    // The conversation that has the pill for as long as it is on screen; empty: none. It stays set while it is cleared.
    // ponytail: in memory only, so a restart of the island forgets it; it would go into settings.txt
    std::string pinned_;

    // A call: the one that was last told of, id 0: none, and the one last answered or
    // declined here, whose ringing card is gone
    Call call_;
    unsigned answered_ = 0;
    bool rang_ = false;                       // the card of a ringing call has the island
    bool overCall_ = false;                   // the menu was opened from the line while it rang: the card waits for it
    bool away_ = false;                       // scrolled up: the line, for this call alone
    bool aside_ = false;                      // a running call was put aside by a click on its circle: it is the circle
    double deafUntil_ = 0;                    // its card has just gone: until then a click on what came instead does nothing
    double overAt_ = 0;                       // when an ended call was told of

    // Deny and Allow on the open card (docs/plan.md, section 2): the request they answer and what places them,
    // as they have been lying still since restedAt_. over_: what a hardware move since they armed is on.
    struct Buttons {
        unsigned request = 0;                 // 0: none
        std::wstring ask;
        int lines = 0;
        bool allow = false;
        int call = 0;                         // of a call's card, request: the call's id; 1: Decline and Accept, 2: mute and hang up
                                              // 3: the assistant's Stop and OK, request: helpAsks_
        bool operator==(const Buttons&) const = default;
    };
    Buttons rested_;
    double restedAt_ = Never;                 // Never: not lying still, or no buttons
    Control over_ = Control::None;
    double realX_ = Never, realY_ = Never;    // where the hardware last had the pointer
    Buttons buttons() const;                  // what is on the card now
    void arm();                               // after every aim()

    // Dictation, as last told
    Dictating dictating_ = Dictating::No;
    unsigned troubles_ = 0;
    Trouble trouble_ = Trouble::None;
    bool choosing_ = false;                   // the menu says "Press a key"
    bool waveMain_ = false;                   // the wave has the pill, and keeps it: what starts meanwhile waits
    // the stream of loudness, 30 a second, [0] now, and the bars that follow it (or the ripple, while the text is written)
    float voiceLevel_ = 0, heard_[kVoice] = {};
    double heardAt_ = 0, writingAt_ = 0, voice_[kVoice] = {};

    // The assistant, as last told
    Assistant::News help_;
    Box helpAt_{};                            // its target
    enum class Room { Card, Pill, None } room_ = Room::Card;   // where there is room beside the target; None: see-through
    bool forHelp_ = false;                    // what the dictation hears is for it
    bool choosingAsk_ = false;                // the menu says "Press a key" for its key
    bool helped_ = false;                     // it has the island (a ringing call aside): what starts meanwhile waits
    bool helpThrough_ = false;                // no room: see-through, so that a click reaches the target
    unsigned helpAsks_ = 0;                   // counts what it has said: its buttons are armed for one of them
    double okAt_ = -Never;                    // the last OK by mouse: for half a second its pill's Stop takes no press
    unsigned helpTroubles_ = 0;
    HelpTrouble helpTrouble_ = HelpTrouble::None;   // what the short note says, if not the dictation's trouble
    double readUntil_ = 0;                    // an answer is read until then; 0: not running, Never: asked to be over
    bool hearsForHelp() const { return forHelp_ && dictating_ != Dictating::No; }
    bool helping() const { return !off_ && !going_ && (hearsForHelp() || help_.state != Helping::No); }
    // its pill has Stop: it looks or works
    bool helpWorks() const {
        return target_.front == Front::Help && !hearsForHelp() && (help_.state == Helping::Looking || help_.state == Helping::Doing);
    }
    int helpLines() const { return std::clamp(metrics_.helpLines, 1, 3); }
    void keepTurns();                         // as a ringing call or the assistant comes

    // WhatsApp
    unsigned arrived_ = 0;                    // as last told
    bool waiting_ = false;                    // a message arrived and WhatsApp has not been opened since
    std::wstring who_, words_;                // who wrote the newest and what, as last told
    double chatSpark_ = -Never;               // its last spark: the next one 5 s later at the earliest
    // its own pill: comes when the spark has run, and is out, or waits for its turn, until then; 0: neither
    double chatAt_ = Never, chatUntil_ = 0;
    double chatSince_ = 0, came_ = -Never;    // when its turn came out, and when the newest message came

    // the notes
    NoteKind short_ = NoteKind::None;         // Power or Headphones: waits for its turn or has it, until shortUntil_
    double shortUntil_ = 0;
    NoteKind chosen_ = NoteKind::None;        // a lasting note brought into the pill by a click on its circle
    // the note beside which a click brought the paused song in, Claude at work: its sign stays off the song's circle, which
    // is Claude's, so that the clicks go round: note, song, Claude
    NoteKind round_ = NoteKind::None;
    double timerTotal_ = 0, timerRest_ = 0;   // seconds; total 0: no timer; rest: what was left as it was paused
    // the next meeting: there from meetingUntil_ on, which also ends it (0: not there), its own pill until meetingPill_
    std::string meetingId_;
    double meetingStart_ = 0, meetingUntil_ = 0, meetingPill_ = 0;
    double midnight_ = Never;                 // as meeting() was last told it
    // one is still to come today: the empty island's card has its row, and from an hour before its pill says it, until at
    // ten minutes the meeting's own takes over (where the mouse keeps that out, the pill goes on saying it)
    bool later() const { return !meetingId_.empty() && meetingStart_ > t_ && meetingStart_ < midnight_; }
    bool soon() const { return later() && meetingStart_ - t_ <= 3600 && (meetingStart_ - t_ > 600 || meetingUntil_ != 0); }
    // the newest screenshot: there until shotUntil_ (0: not there), its own pill until shotPill_
    unsigned shots_ = 0;
    double shotUntil_ = 0, shotPill_ = 0;
    double downX_ = 0, downY_ = 0;            // where the button went down
    bool mic_ = false, camera_ = false;       // in use now

    // deadlines; 0 in linger_ means not lingering, Never elsewhere means not armed
    double linger_ = 0, restDue_ = Never, leaveDue_ = Never, repeatAt_ = Never, unlitAt_ = Never, timerEnd_ = Never, meetingAt_ = Never;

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
    KeysPage page() const;                    // the API keys page as it is shown
    void forgetSaid();                        // as the menu closes: the API keys page's lines, the update row's end
    void stopChoosing(Control but = Control::None);   // by another click, or as the menu closes: the other row's key, or both
    void takeTown(int row);                   // of the town's page: that row, and the page closes
    void closeTown();                         // the town's page, if it is open
    void fire(double now);
    double due() const;
    void act(Control c);
    Layer layer(int ramp) const;
    Control controlAt(double x, double y) const;
    std::string sessionAt(Control c) const;   // of the arrow, a row, an OK or a pin: the conversation it is for; else empty
    std::vector<Session> ordered(bool card) const;   // shown(), as the pill has them or as the card does
    bool shortOut() const;                    // a short note has the pill
    bool has(NoteKind kind) const;            // there is that lasting note
    void startTimer(double seconds);
    void dropShot() { shotUntil_ = shotPill_ = 0; }
    void dropMeeting() { meetingUntil_ = meetingPill_ = 0, meetingAt_ = Never; }
    // the timer has ended and has not been clicked away
    bool rings() const { return timerTotal_ != 0 && timerEnd_ == Never && timerRest_ == 0; }
    bool phoneRings() const { return call_.id != 0 && call_.stage == CallStage::Rings && call_.id != answered_ && !off_; }
    // a call that was accepted has the pill or the circle: it connects, it runs, or "Call ended" stands for its 2 s
    bool talks() const { return call_.id != 0 && call_.stage != CallStage::Rings && !off_ && (call_.stage != CallStage::Ended || t_ < overAt_ + 2); }
    bool live() const { return talks() && call_.stage != CallStage::Ended; }
    bool opens(NoteKind kind) const;          // there is a card behind that note's pill
    bool repeats() const { return anyNeeds() || rings() || phoneRings(); }   // the spark comes every 5 s
    bool finished() const;                    // the session in front is Done
    Box place() const;                        // the slim pill and its circle
    Box around() const;                       // what counts as near it, for the wheel
    double share() const;                     // of the circle's room that the pill has given way for
    bool onlyTheLine() const { return full_ || tucked_; }
    bool inside() const;
    bool canOpen() const;
    bool wanted(int ramp) const;
    bool moving() const;
    bool waveVisible() const;
    bool voiceLive() const;                   // the dictation's bars move, or are about to
    bool blueSeen() const;                    // something of a session at work, which pulsates
    void reveal(Tracked& e, double now);
    void comeBack(double now);
    void turn(double now);                    // gives what waited the pill
    // a finish takes nothing from under a mouse in use, nor while a button is held: a click there was meant for what is there
    bool waits(const Tracked& e) const { return e.latest.state == ClaudeState::Done && (hovering_ || pressed_ != Control::None); }
    const Session* onScreen(const Tracked& e) const;  // null: not shown
    bool anyShown() const;
    bool anyNeeds() const;
    bool asked() const;                       // a question is on screen, its spark over
    // asks, or has finished and not been opened: what sparks and has the pill for it
    static bool calls(const Tracked& e) { return e.latest.state == ClaudeState::Needs || (e.latest.state == ClaudeState::Done && !e.dismissed); }
    // over a paused song: once Claude has the pill for it, it keeps the pill
    bool holds(const Tracked& e) const { return calls(e) && music_ == Music::Paused; }
    double timeAt(double x) const;            // under x on the time bar, stopping at its ends
};
