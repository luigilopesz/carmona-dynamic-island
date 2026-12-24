// The next meeting, from the owner's own script at Google.
#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

class Meetings {
public:
    // `changed` comes from another thread and may only post a message. `clock`: seconds, the island's one clock.
    // folder: where calendar-address.txt lies; without it nothing is ever asked.
    Meetings(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder);
    ~Meetings();                             // at once; afterwards `changed` is never called again
    struct Next { std::string id; std::wstring title; double start = 0, end = 0; };   // id empty: none; start, end: of `clock`
    Next now() const;                        // from any thread, never waits for the net
    void resumed();                          // the PC woke up
    void open(const std::string& id);        // its link, or the calendar
private:
    struct Impl;
    std::shared_ptr<Impl> d;                 // the thread holds it too: it is not waited for
};
