// The Claude Code sessions, as the add-on writes them down: one small file per session, <session id>.json, in one folder.
// Windows says when the folder or a session's program changes; nothing is polled, and at rest nothing wakes.
#pragma once
#include "frame.h"
#include <windows.h>
#include <filesystem>
#include <functional>
#include <memory>

class ClaudeSessions {
public:
    // `changed` comes from another thread and may only post a message. `clock`: seconds, the island's one clock.
    // `folder` is made if it is not there.
    ClaudeSessions(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder);
    ~ClaudeSessions();                       // afterwards `changed` is never called again
    std::vector<Session> now() const;        // from any thread, never waits for the disk
    void open(const std::string& id);        // to that session
    bool inFront() const;                    // is a window with one of these sessions the one the owner is using?

    // What open() is about to do, without doing it: the test looks here. The link goes first; the window is for when
    // there is none, or Windows refuses it. Both empty: nothing.
    struct Way { std::wstring link; HWND window = nullptr; };
    Way way(const std::string& id) const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
