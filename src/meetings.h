// The next meeting, from the owner's Google Calendar: the sign-in, one question every
// 5 minutes, and what the API keys page says of it.
#pragma once
#include "frame.h"   // KeyLine
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

// The client "secret" the program was built with (google_secret.h, not in the repository); empty: nobody can sign in, and
// Connect opens the guide. The tests set a made-up one.
extern const char* googleSecret;

class Meetings {
public:
    // `changed` comes from another thread and may only post a message. `clock`: seconds, the island's one clock.
    // folder: where the sign-in lies; without one nothing is asked and nothing runs. wait: how long the browser is waited for.
    Meetings(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder, double wait = 300);
    ~Meetings();                             // at once; afterwards `changed` is never called again
    struct Next { std::string id; std::wstring title; double start = 0, end = 0; };   // id empty: none; start, end: of `clock`
    Next now() const;                        // from any thread, never waits for the net
    void resumed();                          // the PC woke up
    void open(const std::string& id);        // its link, or the calendar
    void connect();                          // the owner's click: Google's sign-in, in the browser
    void disconnect();                       // Remove: forgotten here at once, then Google is told
    KeyLine line() const;                    // None: not signed in; Works: signed in; Browser, Failed, Ended
    bool came();                             // true once after a sign-in that worked
private:
    struct Impl;
    std::shared_ptr<Impl> d;                 // the thread holds it too: it is not waited for
};
