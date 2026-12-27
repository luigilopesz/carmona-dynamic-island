// A WhatsApp call: ringing, and a voice call also while it runs. WhatsApp's window is taken off the desk, and
// island.exe --call reads it through UI Automation and presses its buttons: the island itself never loads UI Automation,
// which would stay.
#pragma once
#include "call.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// The names of the call window's buttons in one language, as UI Automation has them. A group call's accept and decline
// are "open" and "ignore". unmute: what the running call's microphone button is called while the microphone is off.
struct CallNames { std::wstring answer, decline, open, ignore, unmute; };

// From the package in `folder`: the owner's language, then English. A name that cannot be had is empty.
std::vector<CallNames> callNames(const std::wstring& folder);

// What a test makes up, before any Calls: the monitors a window is put back onto, and how one is brought to the front.
extern std::vector<MONITORINFO> (*callScreens)();
extern void (*callFront)(HWND);

class Calls {
public:
    // `changed` comes from another thread and may only post a message. program: the file name of WhatsApp's process.
    // longest: ms a helper stays with one ringing call; only a test sets it.
    explicit Calls(std::function<void()> changed, std::wstring program = L"WhatsApp.Root.exe", DWORD longest = 3 * 60 * 1000);
    // WhatsApp's window is where it was, or on a monitor that is there; afterwards `changed` is never called
    ~Calls();
    Call now() const;                        // from any thread
    // the owner's click: Accept and Decline while it rings, the others while it connects or runs
    void press(unsigned id, CallDo what);
    void rest(bool on);                      // the island is paused: hands off

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// The last two windows that had the keyboard. A ringing window that takes it is to hand it back: the owner's typing
// must not go into a window that is not seen.
struct Keyboard {
    HWND now = nullptr, before = nullptr;
    void took(HWND w) {
        if (w && w != now) before = now, now = w;
    }
    // the one to have it again, if the ringing window has it now; else none
    HWND back(HWND ringing) const { return ringing && now == ringing ? before : nullptr; }
};

int callMain();                              // island.exe --call: the helper
