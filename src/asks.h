// Claude's questions that wait for Allow or Deny, handed to the running island by island.exe --ask through a named
// pipe. Each end listens only to a program that is this same file.
#pragma once
#include "frame.h"   // Session
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class Asks {
public:
    // `changed` comes from another thread and may only post a message.
    explicit Asks(std::function<void()> changed);
    ~Asks();                                 // the helpers go with it; afterwards `changed` is never called again
    struct Request { unsigned id = 0; std::string session; std::wstring text; };
    std::vector<Request> now() const;        // from any thread
    void answer(unsigned id, bool allow);    // the owner's click

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

int askMain();                               // island.exe --ask

// The sessions as the island is to have them: one with a request asks for its oldest, in the request's words and never
// the state file's, and a request whose session has no file yet has a session of its own. before: what this gave the
// last time. since does not go back while a session waits, or the logic would take it for a new question.
inline std::vector<Session> withRequests(std::vector<Session> list, const std::vector<Asks::Request>& requests,
                                         const std::vector<Session>& before, double now) {
    for (const Asks::Request& r : requests) {
        auto s = std::find_if(list.begin(), list.end(), [&](const Session& x) { return x.id == r.session; });
        if (s == list.end()) s = list.insert(s, { r.session, L"Claude", L"", ClaudeState::Needs });
        if (s->request) continue;
        if (s->state != ClaudeState::Needs) s->state = ClaudeState::Needs, s->since = 0;
        s->request = r.id, s->canAllow = true, s->ask = r.text;   // the add-on asks only for what may be allowed
    }
    for (Session& s : list) {
        if (s.state != ClaudeState::Needs) continue;
        const auto was = std::find_if(before.begin(), before.end(), [&](const Session& x) { return x.id == s.id && x.state == ClaudeState::Needs; });
        s.since = was != before.end() ? std::max(s.since, was->since) : s.since != 0 ? s.since : now;
    }
    return list;
}
