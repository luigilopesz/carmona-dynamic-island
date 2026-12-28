// The assistant: what was said with its key goes to Claude with a
// picture of the screen and the list of its controls, and back comes a sentence, a ring round the thing, or steps that it
// does itself, asking for the owner's OK before what matters. The picture is only ever in memory, and nothing is sent unless
// they ask.
#pragma once
#include "hands.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

enum class Helping { No, Looking, Showing, Asking, Doing };  // Looking: Claude has the picture. Asking: it waits for an OK
enum class HelpTrouble { None, NoKey, KeyRefused, NoCredit, Limit, Offline, Declined };
enum class Press { Click, Double, Right, ScrollDown, ScrollUp };

// The picture of one monitor, as Claude gets it.
struct Shot {
    RECT desk{};                  // the monitor, desk pixels
    int width = 0, height = 0;    // the picture's own
    std::string jpeg;             // base64; empty: the screen could not be had
};
// What a test replaces. As they stand, these are the real ones. Waits are in seconds.
struct AssistantSetup {
    std::wstring api = L"https://api.anthropic.com";
    double timeout = 60;          // the most a question to Claude has
    double reading = 60;          // a ring, or a wait for an OK, before it is over
    double glide = .3;            // from the ring to the step
    double between = .15;         // from a step to the next
    double again = .7;            // after the last step, or their click, before the next picture
    // Windows, all of it asked on the assistant's thread; an empty one is the real one
    std::function<Shot()> look;
    std::function<std::vector<Thing>(HWND)> list;     // the controls of the window in front, desk pixels
    std::function<Thing(POINT)> at;
    std::function<Thing()> focus;                     // what has the keyboard
    std::function<About(HWND)> about;                 // a window: its program, title and class
    std::function<HWND()> front;                      // the window in front
    std::function<HWND(POINT)> under;                 // the window at a point
    std::function<bool(HWND)> admins;                 // is it an administrator's program's
    std::function<bool(POINT&)> pressed;              // the left button: down, or pressed since last asked; and where
    std::function<void(POINT, Press)> press;          // the click itself
    std::function<bool()> held;                       // Ctrl, Alt, Shift or Win
    std::function<void(const std::wstring&)> type;    // letters, at the cursor
    std::function<void(const std::wstring&)> key;     // "enter", "ctrl+a"
    std::function<std::vector<Listed>()> apps;
    std::function<HWND(const Listed&)> raise;         // the app's window to the front (no id: by title); none: null
    std::function<void(const std::wstring&)> start;   // a "shell:" place or an https address
    std::function<void(const RECT&)> ring;            // round this; empty: gone. From any thread
};

class Assistant {
public:
    struct News {
        Helping state = Helping::No;
        std::wstring say;      // the sentence to show; Showing with an empty target: only an answer
        std::wstring name;     // what the ring is round, as the screen calls it: "Attach"
        std::wstring ask;      // Asking: the question itself: Click “Send”?
        RECT target{};         // desk pixels, empty: no ring
        bool more = false;     // Showing: the next step comes once they have clicked it
        bool theirs = false;   // Showing: Claude would have done it, but this one is only theirs
        unsigned troubles = 0; HelpTrouble trouble = HelpTrouble::None;   // as Dictation::News has them
    };
    // changed: called from its threads and from the calls below; the island posts itself a message. ours: its windows.
    explicit Assistant(std::function<void()> changed, std::vector<HWND> ours, AssistantSetup setup = {});
    ~Assistant();                       // within 0.5 s, whatever the network, Windows or a program that hangs does
    News now() const;
    void ask(std::wstring words);       // a new question; while one is open: more words to that one ("no, the other one")
    void ok();                          // only in Asking: do it
    void stop();                        // it is over: the ring goes, what is on its way is dropped, all is forgotten
    void still(bool on);                // Windows' animations are off

private:
    struct Impl;
    std::shared_ptr<Impl> d;            // shared: a thread that Windows holds up outlives the destructor
};

SIZE pictureSize(int width, int height);                // the largest of that shape that Claude takes as it is
Shot screenshot(const std::vector<HWND>& ours);         // the monitor in front, `ours` left out of the picture
// What SendInput is given: the pointer to `at` and the click there. desk: the whole virtual screen; swapped: the buttons are.
std::vector<INPUT> mouseInputs(POINT at, Press how, const RECT& desk, bool swapped);
