#pragma once
#include "call.h"
#include "dictation.h"   // Dictating, Trouble
#include "library.h"   // Saved: the state of the "+"
#include <algorithm>
#include <string>
#include <vector>

enum class Look { Strip, Slim, Large };
enum class Front { None, Music, Claude, Menu, Chat, Note, Voice };   // Menu: the right-click menu is open. Chat: WhatsApp's own pill. Note: a note's. Voice: the wave of a dictation
enum class Sign { None, Chat, Shot, Meeting, Timer, Call, Voice };       // on the circle
// with Front::Note; a ringing call: its card only. Trouble: a dictation that went wrong, a short note
enum class NoteKind { None, Power, Headphones, Shot, Meeting, Timer, Call, Trouble };
enum class ClaudeState { Working, Needs, Done };
enum class Music { None, Paused, Playing };
enum class Control { None, Mode, Toggle, Next, Prev, Circle, Open, Row0, Row1, Row2, Row3, Spotify, Body, Shuffle, Loop, Save, Seek,
    Allow, Deny,          // on Claude's card
    NoteMain, NoteStop,   // the two round buttons of a note's card
    Decline, Accept,      // and of a call's, in the same two places
    CallMute, HangUp,     // and of a call that runs
    CallShow,             // and its logo and name: WhatsApp's window comes back
    // the right-click menu's, kept together: the four sizes, the timer's four, the monitors' four, its four rows, and
    // from Demo on the made-up player's choices
    Size80, Size90, Size100, Size110, Timer5, Timer10, Timer25, Timer60, Screen1, Screen2, Screen3, Screen4, Pause, Startup, Key, Quit, Demo, DemoEnd = Demo + 10 };   // Key: the dictation's
constexpr int kChoices = static_cast<int>(Control::DemoEnd) - static_cast<int>(Control::Size80) + 1;   // the menu's
enum class Repeat { Off, All, One };   // in the order a click on loop goes through them
inline Repeat after(Repeat r) { return static_cast<Repeat>((static_cast<int>(r) + 1) % 3); }

// WhatsApp's own slim pill says who wrote: this wide at least, growing with the name to kChatPillMost.
constexpr float kChatPill = 246, kChatPillMost = 340;

// The bars of a dictation's wave from its middle outwards: the middle one is now, further out is a moment ago.
constexpr int kVoice = 13;

// A closing island this low has closed: moving back no longer reopens it, and the second circle comes out of it.
constexpr float kClosed = 45;

// What the player's shuffle, loop and "+" show.
struct Extras {
    bool shuffle = false, canShuffle = false;   // can: Spotify allows it now
    Repeat loop = Repeat::Off;
    bool canLoop = false;
    Saved saved = Saved::Off;
    bool canSeek = false;   // the time bar can be dragged; last, so that the lists that fill the rest by place still do
};

// A button that is seen but does nothing: at 30 %, no look under the mouse, no press, and a click asks for nothing.
inline bool dead(Control c, bool hasLyrics, const Extras& e) {
    return (c == Control::Mode && !hasLyrics) || (c == Control::Shuffle && !e.canShuffle) || (c == Control::Loop && !e.canLoop) ||
           (c == Control::Save && e.saved == Saved::Unknown);
}

// The large player's time bar. Its dot can be dragged where the player allows it and the song has a length. On the card:
// the bar's ends, where the dot's middle stops too, and the y of its middle (50 lower with lyrics).
inline bool seekable(const Extras& e, double dur) { return e.canSeek && dur > 0; }
constexpr float kBarLeft = 60.5f, kBarRight = 343, kBarY = 112.95f;

// The squish, what a turn of the wheel downwards does to the picture: the DIP one notch takes off the height of the slim
// pill and of a card (it gets wider by as much), how many notches deep many can press, and the spring that takes it back:
// deepest after 80 ms, past normal once by a fifth of the way, at rest after 450.
constexpr double kSquishPill = 6, kSquishCard = 12, kSquishMost = 1.3, kSquishResponse = .4, kSquishDamping = .44;

// The Claude card. Its top part is 83 high, with the logo, the two lines and the arrow in the middle of it; below come a
// question's lines or those of a finished one's answer (0: none), Deny and Allow where a request can be answered, the
// other sessions, 30 each, and Claude's limits. Under the last line of text there is about as much room as at the sides
// (23.5): a row brings most of it along and takes 14 more, a question takes 9. The buttons take 56, the limits 30.
inline float claudeRows(int lines, bool buttons = false) { return (lines ? 81 + 19.f * lines + 10 : 83) + (buttons ? 56 : 0); }   // where the sessions' rows start
inline float claudeHeight(int lines, int others, bool buttons = false, bool limit = false) {
    return claudeRows(lines, buttons) + (others ? 30.f * others + 14 : lines || buttons ? 9 : 0) + (limit ? 30 : 0);
}

// The right-click menu is a card 300 wide. Here is where each choice is on it: the logic clicks there, the renderer draws there.
struct MenuBox { float x, y, w, h; };
constexpr float kMenuWidth = 300;
inline bool menuItem(Control c) { return c >= Control::Size80 && c <= Control::DemoEnd; }
// monitors: there is more than one, and so a row of their numbers under the timer's, with what follows it 40 lower
inline float menuHeight(bool demo, bool monitors = false) { return (demo ? 384.f : 272.f) + (monitors ? 40 : 0); }
inline MenuBox menuBox(Control c, bool monitors = false) {
    // 46 each; the white field in one is 42 wide, so the last one's ends at 280, where the switch ends
    if (c <= Control::Size110) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Size80)), 22, 46, 28 };
    if (c < Control::Screen1) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Timer5)), 62, 46, 28 };   // under the sizes
    if (c < Control::Pause) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Screen1)), 102, 46, 28 };
    const float down = monitors ? 40.f : 0;
    if (c <= Control::Quit) return { 0, 96 + down + 40 * (static_cast<int>(c) - static_cast<int>(Control::Pause)), kMenuWidth, 40 };
    const int i = static_cast<int>(c) - static_cast<int>(Control::Demo);   // three to a line, below the rows
    return { 16 + 268 / 3.f * (i % 3), 256 + down + 28.f * (i / 3), 268 / 3.f, 28 };
}

// A note's card is this high, with two round buttons of 48 in its middle, their centres at these x.
constexpr float kNoteCard = 88, kNoteMain = 306, kNoteStop = 364;

// What the menu says. screens: how many monitors it offers, with one there is no row for them; screen: the one the
// island is on, from the left, from 0 (-1: none of those).
// key: the dictation's talk key, as written; choosing: the next keys pressed become it
struct MenuText { int size = 100; bool paused = false, startup = false, demo = false; int screens = 1, screen = 0; std::wstring key = L"Off"; bool choosing = false; };

struct Layer { float opacity = 0, blur = 0; };

// The battery, for the charger's note and the low one's.
struct Power { int percent = -1; bool plugged = false, saver = false; };   // percent below 0: not known
// Claude's limits, percent used; below 0: not known. until: when the 5 hours end, as the card says it.
struct Limits { float hours = -1, week = -1; std::wstring until; bool operator==(const Limits&) const = default; };

struct Session {
    std::string id;
    std::wstring project, ask;            // ask: the question or command for Needs, the answer's start for Done
    ClaudeState state = ClaudeState::Working;
    double since = 0;                     // when it entered this state, same clock as step()
    unsigned request = 0;                 // the one the card's buttons answer; 0: no buttons
    bool canAllow = false;                // Allow too, not only Deny
    bool operator==(const Session&) const = default;
};

// What the card shows of the session on top, whose text takes `lines` lines (all of them, as measured): how many of them
// (a request's up to 8, any other up to 3), and whether Deny and Allow are below. Allow only where the whole text is.
struct CardTop { int lines = 0; bool deny = false, allow = false; };
inline CardTop cardTop(const Session& s, int lines) {
    const bool asks = s.state == ClaudeState::Needs && s.request != 0;
    return { std::min(lines, asks ? 8 : 3), asks, asks && s.canAllow && lines >= 1 && lines <= 8 };
}
// Where Deny and Allow are on the card: two capsules side by side under the text, inset 23.5 as the rows. Deny alone has
// the whole width.
inline MenuBox answerBox(Control c, const CardTop& top) {
    return { c == Control::Allow ? 208.f : 23.5f, claudeRows(top.lines), top.allow ? 176.5f : 361.f, 44 };
}

// A call's time as it is written: "0:42", from an hour on "1:02:07".
inline std::wstring callClock(int seconds) {
    const auto two = [](int n) { return (n < 10 ? L":0" : L":") + std::to_wstring(n); };
    return (seconds < 3600 ? std::to_wstring(seconds / 60) : std::to_wstring(seconds / 3600) + two(seconds / 60 % 60)) + two(seconds % 60);
}

// Changes rarely. The renderer redraws text only when `version` changes.
struct Content {
    unsigned version = 0;
    std::wstring title, artist, line, nextLine;   // line: the lyric being sung
    std::vector<Session> sessions;                // [0] is the one in the pill
    unsigned cover = 0;                           // renderer's handle of the current cover
    MenuText menu;                                // drawn when it differs, whatever the version says
    float waveTop[3] = {1, 1, 1}, waveFoot[3] = {1, 1, 1};   // r g b, 0..1
    Power power;
    std::wstring device;                          // the headphones' name
    int devicePercent = -1;                       // their battery; below 0: Windows has no number
    unsigned shot = 0;                            // renderer's handle of the screenshot
    std::wstring meeting, meetingTime;            // the next one's title, and the time below it
    Limits limits;
    Call call;                                    // the one its card says; the last one's words stay while the card goes
    std::wstring who;                             // who wrote last on WhatsApp, or the group's name; empty: not known
};

// What the renderer measured, fed back to the logic whenever Content changes.
// claudeLines: of the text on the Claude card, all of them, not cut; claudeLimit: the card ends in Claude's limits
struct Metrics { float title = 0, widestLine = 0, claudeSlim = 230, claudeLarge = 200; int claudeLines = 0; bool claudeLimit = false; float chatSlim = kChatPill; };

// Everything that moves, for one frame.
struct Frame {
    Look look = Look::Strip;
    Front front = Front::None;
    Music music = Music::None;
    bool lyrics = false, hasLyrics = false;
    float left = -60, top = 0, w = 120, h = 4, rTop = 0, rBottom = 4;
    float split = 0, stretch = 1;                 // circle centre = right end - 18.35 + 44.2 * split, both in proportion on a low pill: see outline()
    float torn = 0;                               // its neck: 0 whole; up to .5 the middle thins away; up to 1 the tips draw back
    float p = 0, lm = 0, ly = 0;                  // slim to large; slim lyrics layout; large lyrics band
    Layer largeMusic, largeClaude, slimMusic, slimClaude, slimNone, shared;
    Layer largeMenu;                              // the right-click menu
    float circleCover = 0;                        // 0 Claude glyph, 1 cover
    Sign sign = Sign::None;                       // what lies on the circle over either, while anything of it is seen
    float circleSign = 0;                         // how much of it
    Layer slimChat;                               // WhatsApp's own pill
    NoteKind note = NoteKind::None;               // what the pill and the card show with Front::Note
    Layer slimNote, largeNote;
    Layer slimVoice;                              // the wave in the pill
    float voice[kVoice] = {};                     // its bars, 0..1, and the circle's
    Trouble trouble = Trouble::None;              // what the short note of NoteKind::Trouble says
    int timerLeft = 0;                            // seconds
    float timerShare = 0;                         // of the timer still to run, 1..0
    bool timerPaused = false, timerEnded = false;
    int meetingIn = 0;                            // minutes to the meeting's start; 0: now
    int callTime = 0;                             // seconds a running call has run, or an ended one ran
    float dot = 0;                                // microphone or camera: how much of the dot is seen
    bool dotGreen = false;                        // the camera
    float paused = 0, amp = 1, bars[6] = {};
    float marquee = 0;                            // seconds the large look has been showing this title
    float spark = 9;                              // seconds since it started, 0.9 and more = none
    float glyph = 9;                              // seconds since play and pause were swapped
    float lineAge = 9;                            // seconds since the lyric line changed
    Control pressed = Control::None;
    Control lit = Control::None;   // the button the mouse is on: it grows, the others step back
    double pos = 0, dur = 0, now = 0;            // pos: of the dot, which a hold moves
    double hover = -1;                           // seconds under the mouse on the time bar; below 0: it is not on it
    bool idle = false;                           // not in use (left, tucked away, paused): no spot under a still mouse is kept for it
    Extras extras;
    float saveAge = 9;                            // seconds since the song was saved or removed: "+" and check swap
    float squish = 0;                             // DIP the picture is lower by for a moment, and wider; below 0: the bounce
    float pulse = 1;                              // how strong what is blue is, the signs of a session at work: 1 to .72
};
