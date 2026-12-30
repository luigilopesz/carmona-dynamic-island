#pragma once
#include "assistant.h"   // Helping, HelpTrouble
#include "call.h"
#include "dictation.h"   // Dictating, Trouble
#include "library.h"   // Saved: the state of the "+"
#include "update.h"    // Updating: the menu's update row
#include <algorithm>
#include <optional>
#include <string>
#include <vector>

enum class Look { Strip, Slim, Large };
enum class Front { None, Music, Claude, Menu, Chat, Note, Voice, Help };   // Menu: the right-click menu is open. Chat: WhatsApp's own pill. Note: a note's. Voice: the wave of a dictation. Help: the assistant's
enum class Sign { None, Chat, Shot, Meeting, Timer, Call, Voice };       // on the circle
// with Front::Note; a ringing call: its card only. Trouble: a dictation that went wrong, a short note
enum class NoteKind { None, Power, Headphones, Shot, Meeting, Timer, Call, Trouble, Updated, Connected };
enum class ClaudeState { Working, Needs, Done };
enum class Music { None, Paused, Playing };
enum class Control { None, Mode, Toggle, Next, Prev, Circle, Open, Row0, Row1, Row2, Row3, Spotify, Body, Shuffle, Loop, Save, Seek,
    Allow, Deny,          // on Claude's card
    NoteMain, NoteStop,   // the two round buttons of a note's card
    Decline, Accept,      // and of a call's, in the same two places
    CallMute, HangUp,     // and of a call that runs
    CallShow,             // and its logo and name: WhatsApp's window comes back
    Ok, Ok0, Ok1, Ok2, Ok3,       // a finished conversation's, cleared with no window asked for: the top one's, the rows'
    Pin, Pin0, Pin1, Pin2, Pin3,  // the pins, in the same order
    HelpStop, HelpOk,     // the assistant's: of its card that asks, and also on its pill: OK where it asks, Stop where it looks or works
    // of the empty island's card: its round buttons (Spotify is the third, above)
    ChatApp, TimerPick, ClaudeApp,
    // and its town's name, and the three rows of the page that a click on it brings
    Town, Town0, Town1, Town2,
    // the right-click menu's, kept together: the four sizes, the timer's four, the monitors' four, its eight rows, and
    // from Demo on the made-up player's choices
    Size80, Size90, Size100, Size110, Timer5, Timer10, Timer25, Timer60, Screen1, Screen2, Screen3, Screen4, Pause, Startup, Weather, Key, AskKey, ApiKeys, CheckUpdates, Quit, Demo, DemoEnd = Demo + 10,   // Key: the dictation's, AskKey: the assistant's
    // and its API keys page's: the way back, then for each of the four entries Get and the button at its right
    Back, Get0, Get1, Get2, Get3, Do0, Do1, Do2, Do3 };
constexpr int kChoices = static_cast<int>(Control::DemoEnd) - static_cast<int>(Control::Size80) + 1;   // the menu's
// The API keys page: what an entry's line says. Copy, Refused and Workspace are what became
// of a Paste and stand for a while; the others are what lies there. Browser, Failed and Ended are of the two that
// connect, Spotify and the calendar: the sign-in is open in the browser, did not work, or was ended at their end.
enum class KeyLine { None, Checking, Works, Saved, Browser, Failed, Ended, Copy, Refused, Workspace };
enum class Repeat { Off, All, One };   // in the order a click on loop goes through them
inline Repeat after(Repeat r) { return static_cast<Repeat>((static_cast<int>(r) + 1) % 3); }

// WhatsApp's own slim pill says who wrote: this wide at least, growing with the name to kChatPillMost.
constexpr float kChatPill = 246, kChatPillMost = 340;
// A meeting's says its name: 193 wide at least, growing with the name to this.
constexpr float kMeetingPillMost = 300;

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
inline bool menuItem(Control c) { return c >= Control::Size80 && c <= Control::Do3; }
// monitors: there is more than one, and so a row of their numbers under the timer's, with what follows it 40 lower
inline float menuHeight(bool demo, bool monitors = false) { return (demo ? 544.f : 432.f) + (monitors ? 40 : 0); }
inline MenuBox menuBox(Control c, bool monitors = false) {
    // 46 each; the white field in one is 42 wide, so the last one's ends at 280, where the switch ends
    if (c <= Control::Size110) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Size80)), 22, 46, 28 };
    if (c < Control::Screen1) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Timer5)), 62, 46, 28 };   // under the sizes
    if (c < Control::Pause) return { 98.f + 46 * (static_cast<int>(c) - static_cast<int>(Control::Screen1)), 102, 46, 28 };
    const float down = monitors ? 40.f : 0;
    if (c <= Control::Quit) return { 0, 96 + down + 40 * (static_cast<int>(c) - static_cast<int>(Control::Pause)), kMenuWidth, 40 };
    const int i = static_cast<int>(c) - static_cast<int>(Control::Demo);   // three to a line, below the rows
    return { 16 + 268 / 3.f * (i % 3), 416 + down + 28.f * (i / 3), 268 / 3.f, 28 };
}

// The menu's API keys page, on the same card in the place of its rows: the way back, 40
// high, then Groq, Claude, Spotify and the calendar, 54 each, with the menu's margins above and below.
// The two that sign in: Spotify, whose Client ID is pasted first, and the calendar.
constexpr int kKeys = 4, kSpotifyKey = 2, kCalendarKey = 3;
constexpr float kKeysHeight = 16 + 40 + 54 * kKeys + 16;
// line: what each entry says; sure: whose Remove asks "Sure?", -1: none; id: Spotify's Client ID is there, whatever its
// line says for the moment
struct KeysPage {
    bool open = false;
    KeyLine line[kKeys]{};
    int sure = -1;
    bool id = false;
};
// Get is there while nothing is that works; at the right Remove where something is kept (Spotify's Saved is its ID alone:
// nothing to remove), else Connect (the calendar's, and Spotify's once it has its ID) or Paste, and none while tried
inline bool hasGet(KeyLine l) { return l == KeyLine::None || l >= KeyLine::Copy; }
inline bool hasRemove(int i, KeyLine l) { return l == KeyLine::Works || (l == KeyLine::Saved && i != kSpotifyKey); }
inline bool connects(int i, const KeysPage& p) { return i == kCalendarKey || (i == kSpotifyKey && p.id); }
// Where the page's buttons are on the card, as menuBox is for the menu's choices; w 0: it is not there
inline MenuBox keysBox(Control c, const KeysPage& p) {
    if (c == Control::Back) return { 0, 16, kMenuWidth, 40 };
    const bool get = c < Control::Do0;
    const int i = static_cast<int>(c) - static_cast<int>(get ? Control::Get0 : Control::Do0);
    const float y = 56 + 54.f * i + 13;
    const KeyLine l = p.line[i];
    if (get && i == kSpotifyKey && p.id)   // its Paste, beside Connect: in Get's place
        return { 144, y, l == KeyLine::Works || l == KeyLine::Checking ? 0.f : 58.f, 28 };
    if (get) return { 168, y, i != kCalendarKey && hasGet(l) ? 48.f : 0.f, 28 };   // the calendar's has Connect alone
    const float w = l == KeyLine::Checking ? 0.f : hasRemove(i, l) || connects(i, p) ? 72.f : 58.f;
    return { 280 - w, y, w, 28 };   // it ends where the switch ends
}

// The assistant's card, as wide as Claude's: its logo in a disc, to the right of it the sentence in up to three lines
// and a grey line under them (none on an answer), and where it asks Stop and OK under both. The top of the words, where
// the buttons start, the card's height, and where the two are on it.
inline float helpTop(int lines, bool grey) { return lines == 1 && !grey ? 34.5f : 25; }   // one line alone: beside the logo's middle
inline float helpButtons(int lines) { return 25 + 19.f * (lines + 1) + 12; }
inline float helpHeight(int lines, bool grey, bool asks) {
    return asks ? helpButtons(lines) + 44 + 21 : std::max(88.f, helpTop(lines, grey) + 19.f * (lines + grey) + 25);
}
inline MenuBox helpBox(Control c, int lines) { return { c == Control::HelpOk ? 208.f : 23.5f, helpButtons(lines), 176.5f, 44 }; }

// The card of the empty island, "Today": the next meeting's row is there only where one is still to come today, and without
// it the card and its round buttons are 36 lower. Four buttons, their middles evenly from 64 to 344; Timer's four minutes,
// once it is picked, are in the same places.
inline float todayHeight(bool later, bool typing = false) { return typing ? 210.f : later ? 226.f : 190.f; }
// The town's page on that card: the field with what is typed, and under it three rows of 40
constexpr MenuBox kTownField{ 27, 24, 354, 40 };
inline MenuBox townRow(int i) { return { 27, 76.f + 40 * i, 354, 40 }; }
inline float todayX(int i) { return 64 + 280 / 3.f * i; }
inline float todayY(bool later) { return later ? 159.f : 123.f; }
// What its i-th button is: Spotify, WhatsApp, Timer and Claude; or once Timer is picked the four minutes
inline Control todayButton(int i, bool picking) {
    const Control first[] = { Control::Spotify, Control::ChatApp, Control::TimerPick, Control::ClaudeApp };
    return picking ? static_cast<Control>(static_cast<int>(Control::Timer5) + i) : first[i];
}

// The message's card, as wide as Claude's: the logo and two lines, and under them what was written, a bubble for each
// message from y 84 down, 6 apart, each 12.5 above and below its lines of 23; the card ends 22 under the last one.
inline float messageHeight(int lines, int bubbles = 1) { return 100 + 31.f * bubbles + 23.f * lines; }

// A note's card is this high, with two round buttons of 48 in its middle, their centres at these x.
constexpr float kNoteCard = 88, kNoteMain = 306, kNoteStop = 364;

// What the menu says. screens: how many monitors it offers, with one there is no row for them; screen: the one the
// island is on, from the left, from 0 (-1: none of those).
// key: the dictation's talk key, as written; choosing: the next keys pressed become it
struct MenuText { int size = 100; bool paused = false, startup = false, demo = false; int screens = 1, screen = 0; std::wstring key = L"Off"; bool choosing = false;
                  std::wstring askKey = L"Off"; bool choosingAsk = false;   // and the assistant's, the same way
                  std::wstring found;   // the newer island's version, for the update row
                  bool weather = false; };

struct Layer { float opacity = 0, blur = 0; };

// The battery, for the charger's note and the low one's.
struct Power { int percent = -1; bool plugged = false, saver = false; };   // percent below 0: not known
// A town somebody chose, which goes before Windows' place: its middle, in hundredths of a degree, and what it is called.
struct Town {
    int latitude, longitude;
    std::wstring name;
    bool operator==(const Town&) const = default;
};
// One the search found, and what is said behind its name: its region and country.
struct Found { Town town; std::wstring where; };
// The weather where the PC is (weather.h), as the empty island shows it: whole degrees and WMO's code.
struct Sky {
    int degrees = 0, code = 0;
    bool day = true;
    std::wstring town;   // the place's name; empty: none
    bool operator==(const Sky&) const = default;
};
// Claude's limits, percent used; below 0: not known. until: when the 5 hours end, as the card says it.
struct Limits { float hours = -1, week = -1; std::wstring until; bool operator==(const Limits&) const = default; };

struct Session {
    std::string id;
    std::wstring project, ask;            // ask: the question or command for Needs, the answer's start for Done
    ClaudeState state = ClaudeState::Working;
    double since = 0;                     // when it entered this state, same clock as step()
    unsigned request = 0;                 // the one the card's buttons answer; 0: no buttons
    bool canAllow = false;                // Allow too, not only Deny
    bool pinned = false;                  // only as Logic::shown() says it
    bool operator==(const Session&) const = default;
};

// The most urgent state from the from-th on: a question, then a finish, then work. The circle's ring and the pin's dot
// say it.
inline ClaudeState urgent(const std::vector<Session>& of, size_t from = 0) {
    ClaudeState out = ClaudeState::Working;
    for (size_t i = from; i < of.size(); ++i) {
        if (of[i].state == ClaudeState::Needs) return ClaudeState::Needs;
        if (of[i].state == ClaudeState::Done) out = ClaudeState::Done;
    }
    return out;
}

// What the card shows of the session on top, whose text takes `lines` lines (all of them, as measured): how many of them
// (a request's up to 8, any other up to 3), and what is below: Deny and Allow, or a finished one's OK and Open. Allow only
// where the whole text is.
struct CardTop {
    int lines = 0;
    bool deny = false, allow = false, done = false;
    bool buttons() const { return deny || done; }
};
inline CardTop cardTop(const Session& s, int lines) {
    const bool asks = s.state == ClaudeState::Needs && s.request != 0;
    return { std::min(lines, asks ? 8 : 3), asks, asks && s.canAllow && lines >= 1 && lines <= 8, s.state == ClaudeState::Done };
}
// Where Deny and Allow are on the card: two capsules side by side under the text, inset 23.5 as the rows. Deny alone has
// the whole width. A finished one's OK and Open are in the same two places.
inline MenuBox answerBox(Control c, const CardTop& top) {
    return { c == Control::Allow || c == Control::Open ? 208.f : 23.5f, claudeRows(top.lines), top.allow || top.done ? 176.5f : 361.f, 44 };
}

// The OK of a finished conversation in the slim pill, from the pill's corner: at its right end with as much room as above
// and below; with the dot of the microphone or camera (dot: 0..1) left of that one's room.
constexpr float kOkWidth = 54, kOkHigh = 28, kOkInset = (36.7f - kOkHigh) / 2;
inline MenuBox okBox(float width, float dot) { return { width - 16 * dot - kOkInset - kOkWidth, kOkInset, kOkWidth, kOkHigh }; }
constexpr float kPillPin = 16;   // what the small pin after a pinned one's name takes of the pill
// The pin of the card's top part, from the card's corner: at the arrow's top left, and in its place where there is none.
inline MenuBox topPin(bool arrow) { return arrow ? MenuBox{ 309.5f, 8, 30, 30 } : MenuBox{ 347, 26.5f, 30, 30 }; }
// On the row that starts at y: a finished one's OK where the word "Done" was, and the pin at the row's right end.
constexpr float kRowWord = 244.5f;
inline MenuBox rowOk(float y) { return { kRowWord, y + 4, 44, 22 }; }
inline MenuBox rowPin(float y) { return { 360.5f, y, 30, 30 }; }

// A call's time as it is written: "0:42", from an hour on "1:02:07".
inline std::wstring callClock(int seconds) {
    const auto two = [](int n) { return (n < 10 ? L":0" : L":") + std::to_wstring(n); };
    return (seconds < 3600 ? std::to_wstring(seconds / 60) : std::to_wstring(seconds / 3600) + two(seconds / 60 % 60)) + two(seconds % 60);
}

// The pill's Stop while it looks and works: round, as high as the small OK, and ending where
// that one ends.
inline MenuBox stopBox(float width, float dot) {
    const MenuBox ok = okBox(width, dot);
    return { ok.x + ok.w - ok.h, ok.y, ok.h, ok.h };
}

// What the assistant's card and pill say. say: the sentence; ask: what it asks, on the
// pill and under the sentence on the card; key: the assistant's, as written (empty: off). asks: it wants to do a step.
// ringed: there is a ring (else an answer). theirs: this one only the owner clicks. works: it looks or works, the pill
// says say ("Looking" without one) and has Stop.
struct Help {
    std::wstring say, ask, key;
    bool asks = false, ringed = false, theirs = false, works = false;
    bool operator==(const Help&) const = default;
};

// The menu's update row, by where looking for a newer island stands. found: the newer version, as "0.2.0".
inline std::wstring updateWords(Updating u, const std::wstring& found) {
    switch (u) {
        case Updating::Checking: return L"Checking\x2026";
        case Updating::Getting: case Updating::Ready: return L"Getting " + found + L"\x2026";
        case Updating::UpToDate: return L"Up to date";
        case Updating::Offline: return L"GitHub can't be reached";
        case Updating::Failed: return L"The update failed";
        case Updating::NotAllowed: return L"Windows didn't allow it";
        default: return L"Check for updates";
    }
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
    std::wstring words, wrote;                    // what was written, and at what time of day it came
    Help help;                                    // the assistant's words; the last ones stay while its card goes
    // The empty island's pill and card, while one of them is on screen: the time as the region writes it, the day in
    // English ("Mon 28 Dec", "Monday, 28 December"), the next meeting's start, and the weather where there is one
    std::wstring time, day, date, meetingAt;
    std::optional<Sky> sky;
    // The town's page of that card: what was typed, the rows under it, and what is said where there are none
    std::wstring typed, townsNote;
    std::vector<Found> towns;
};

// What the renderer measured, fed back to the logic whenever Content changes.
// claudeLines: of the text on the Claude card, all of them, not cut; claudeLimit: the card ends in Claude's limits
// helpLines: of the assistant's sentence on its card, 1 to 3; helpSlim: how wide its one-line pill is.
// soonSlim: how wide the empty island's pill is where it says the next meeting
struct Metrics { float title = 0, widestLine = 0, claudeSlim = 230, claudeLarge = 200; int claudeLines = 0; bool claudeLimit = false; float chatSlim = kChatPill;
                 int helpLines = 1; float helpSlim = 193, meetingSlim = 193, soonSlim = 193;
                 int chatLines = 1, chatBubbles = 1;   // the messages' bubbles on their card, and the lines of all, 1 to 4 each
                 float townX = 0; };   // where the town's name begins on "Today"; 0: no weather, so no button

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
    // The assistant, with Front::Help. helping No: it is listening. In the slim look its pill, in the large one its card.
    Helping helping = Helping::No;
    HelpTrouble helpTrouble = HelpTrouble::None;  // what the short note of NoteKind::Trouble says, if not a dictation's
    Layer slimHelp, largeHelp;
    KeysPage keys;                                // with Front::Menu: its API keys page, while that is open
    Updating update = Updating::Idle;             // with Front::Menu: what its update row says, see updateWords()
    // The empty island (Front::None): its card. soon: the pill says the next meeting; later: one is still to come today, and
    // the card has its row; picking: the card's four buttons are the timer's four
    Layer today;
    bool soon = false, later = false, picking = false;
    bool typing = false;                          // it shows the town's page
    int marked = 0;                               // and this row of it is marked
    Layer largeChat;                              // the message's card
    bool chatOld = false;                         // a minute after its message: it says when, not "now"
};
