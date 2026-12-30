// The island: its two windows, the logic, the renderer, what it shows (Spotify with its sound, lyrics and "+", the
// Claude sessions and their questions, WhatsApp's news, the charger, headphones, microphone and camera, screenshots and
// meetings, or with --demo the made-up ones), the dictation, the assistant, the big pointer, what the right-click menu
// does and the loop. It joins them; what to show and when is the logic's business.
#pragma once
#include "asks.h"
#include "assistant.h"
#include "calls.h"
#include "claude.h"
#include "demo.h"
#include "dictation.h"
#include "keys.h"
#include "library.h"
#include "logic.h"
#include "lyrics.h"
#include "meetings.h"
#include "pointer.h"
#include "prefs.h"
#include "render.h"
#include "shots.h"
#include "signals.h"
#include "sound.h"
#include "spotify.h"
#include "update.h"
#include "weather.h"
#include "whatsapp.h"
#include "window.h"
#include <windows.h>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <thread>

// A choice made from outside, posted to the island's input window as (kChosen, Command): the live test's way in.
constexpr UINT kChosen = WM_APP + 1;
constexpr UINT kNews = WM_APP + 2;   // Spotify or the sessions have something new: posted there from their threads
// a step of the wheel as BigPointer heard it, posted there: the delta and whether it is a touchpad's, and the pointer
constexpr UINT kWheel = WM_APP + 3;
constexpr UINT kPlace = WM_APP + 4;  // whether Windows lets the weather have the place: wParam 1 or 0
enum class Command : UINT {
    Pause, Quit,
    SongLyrics, SongPlain, SongLong,      // in the order of kSongs
    Playing, Paused, NoMusic,
    Working, Needs, Done, TwoSessions, NoClaude,   // in the order of Claude
};

double seconds();      // the one clock: logic, sessions and renderer
// Held until it is closed or the process ends; null: an island is running already, also after `wait` ms of asking again.
HANDLE claimIsland(unsigned wait = 0);

struct App {
    // player: the app id of the player to follow; none: the made-up one. folder: the settings, and with a player the "+"
    // and in claude\ what the Claude add-on writes; none: no settings are read or written
    explicit App(const wchar_t* player = nullptr, const std::filesystem::path& folder = {});
    ~App();
    // One round: takes what came in, draws if something is due, then sleeps until there is more to do, but not past
    // `until`. False: Quit was chosen.
    bool turn(double until = std::numeric_limits<double>::infinity());

    // the rest is public for the live test, which looks at it
    Logic logic;
    Demo demo{ seconds() };         // not used with the real sources
    Extras extras{ false, true, Repeat::Off, true, Saved::No, true };   // the made-up player's shuffle, loop, "+" and time bar
    // The three clicks that take the focus. The live test puts its own here, and never calls the real ones.
    std::function<void()> openSpotify = [] { Spotify::open(); };
    std::function<void(const std::string&)> openSession;
    std::function<void()> openWhatsApp;
    // the empty island's card's Claude, and Windows' leave for the weather's place: the real program's alone
    std::function<void()> openClaude;
    std::function<void(std::function<void(bool)>)> askPlace;
    // the notes' and the card's: the same for the live test, which puts its own here
    std::function<void()> ring;                              // a timer has ended: one sound of Windows
    std::function<void()> openShot, dragShot;                // dragShot returns when the drag is over
    std::function<void(const std::string&)> openMeeting;
    std::function<std::vector<Asks::Request>()> requests;    // Claude's questions that wait for Allow or Deny
    std::function<void(unsigned, bool)> answer;              // the owner's click on one
    std::function<Call()> calling;                           // the call that rings, or was accepted here; id 0: none
    std::function<void(unsigned, CallDo)> pressCall;         // the owner's click on a button of its card
    std::function<void(bool)> restCalls;                     // the island is paused: WhatsApp's window is its own, and comes back
    std::function<void(bool)> allowPointer;                  // the big pointer on or off; empty: there is none
    std::function<void(const wchar_t*)> openPage;            // the API keys page's Get: in the browser
    std::function<void()> checkUpdate;                       // the menu's update row, clicked
    std::filesystem::path self;                              // this program's file as it was at the start: what an update replaces
    bool updated = false;                                    // a newer one is in its place: the island quits, and main starts it
    Content content;                 // what is drawn
    Metrics metrics;                 // what the logic was last told about it
    unsigned chats = 0;              // of WhatsApp's messages, as last seen
    // Whether Windows starts the island, and the only way it is changed: the owner's click. The live test puts its own
    // here and never touches the registry.
    std::function<bool()> startsWithWindows;
    std::function<void(bool)> startWithWindows;
    std::filesystem::path folder;    // the one the constructor was given
    std::function<void(const Frame&)> drawn;   // after every frame
    unsigned wakes = 0;              // times the loop slept and woke

    bool dirty = true;               // something came in: draw
    bool changed = true;             // the player or the sessions did something: tell the logic
    Track track;                     // what Spotify last said
    std::shared_ptr<const Cover> cover;   // the picture content.cover was made from; null: the dark square
    bool settings = false, fullScreen = false, deskFull = false, darkBehind = false, reducedMotion = false;   // from the window
    bool pointing = false, islandPaused = false;
    double wheeledAt = 0;            // the wheel's last step
    DWORD scrollDirection = 0;       // the touchpad's setting, as read when the running turn began
    bool lyrics = false;             // the wave/lyrics choice: the logic only says that it was changed
    std::wstring monitor;            // the chosen monitor's name; empty: never chosen
    std::optional<Town> town;        // the weather's chosen one; none: where Windows says the PC is
    std::vector<int> talkKeys;       // the dictation's talk key as settings.txt has it
    std::vector<int> askKeys;        // and the assistant's
    Dictating dictating = Dictating::No;   // as last told
    double drawAt = 0, pollAt = 0;
    std::vector<Session> told;       // the sessions as the logic was last told of them
    unsigned plugged = 0, low = 0, connected = 0, shots = 0;   // the sources' counters as last read
    POINT polled{};
    int song = -1, line = -1;        // what the content shows
    float widest = 0;                // the widest lyric line of that song
    // The real song's lyrics. While a new song's answer is still coming the last one's look is kept, until awaitUntil at
    // most (0: not waiting): hasLyrics, which the logic is told, and widest stay as they were, so the pill does not jump.
    std::shared_ptr<const Lines> lines;   // of the song the content shows; null: none, or not known yet
    bool hasLyrics = false;
    double awaitUntil = 0;
    HANDLE timer = nullptr;
    Prefs kept;                      // as read at the start
    Window window;
    Renderer renderer;
    std::jthread writer;             // writes the settings
    // All null: the made-up ones. Last, so that they go first: their threads post to the window.
    std::unique_ptr<Spotify> spotify;
    std::unique_ptr<ClaudeSessions> claude;
    std::unique_ptr<Library> library;   // the "+"
    std::unique_ptr<Sound> sound;       // the player's own sound, for the wave
    // only for Spotify.exe: a made-up song never goes to the service, and a test neither hears of the owner's messages,
    // screenshots, meetings, devices or questions nor touches their pointer
    std::unique_ptr<Lyrics> texts;
    std::unique_ptr<WhatsApp> whatsapp;
    std::unique_ptr<BigPointer> pointer;   // the big one, when the mouse is shaken
    std::unique_ptr<Signals> signals;
    std::unique_ptr<Shots> screenshots;
    std::unique_ptr<Meetings> meetings;
    std::unique_ptr<Weather> weather;
    std::unique_ptr<Asks> asks;
    std::unique_ptr<Calls> calls;
    std::unique_ptr<Keys> apiKeys;   // the API keys page's; none: all of it is made up, and nothing on the PC is touched
    std::unique_ptr<Update> updater;   // made at the first click on the menu's update row, not before
    std::unique_ptr<Assistant> assistant;   // only the real program's; else demo.assistant stands for it
    std::unique_ptr<Dictation> dictation;   // the same, and after the assistant, which it tells: it goes first

private:
    Events events();
    bool pump();
    void poll(double now);
    void wheel(float x, float y, int delta, bool touchpad);
    void lookAtKeys();
    void act(const Action& action, double now);
    void choose(Command command);
    void tell(double now);
    bool refill(double now);
    bool fillReal(double now);
    bool fillMadeUp(double now);
    void frame(double now);
    bool refillEmpty();
    void useWeather(bool on);
    void typeTown(wchar_t ch, int vk);   // a key on the town's page
    void askTowns(double now);           // what stands under its field for what is typed
    void rightClick(int x, int y);
    void pick(Control item, double now);
    void remember();
    void sleep(double until);
};
