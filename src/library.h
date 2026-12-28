// Whether the song is in the owner's Liked Songs, and the button that puts it there. Spotify's Web API, one login.
// Only the state leaves this part: nothing Spotify answers goes anywhere else.
#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

enum class KeyLine;   // frame.h: what an entry of the API keys page says
enum class Saved { Off, Login, Unknown, No, Yes };
//  Off      no client id: the island shows no "+"
//  Login    a click opens Spotify's login page in the browser
//  Unknown  not known (asking, offline, blocked, no match): dimmed, a click does nothing
//  No, Yes  "+", check

// What a test replaces. As they stand, these are the real ones. Waits are in seconds.
struct LibrarySetup {
    std::wstring accounts = L"https://accounts.spotify.com", api = L"https://api.spotify.com";
    std::function<void(const std::wstring&)> open;   // shows the login page; none: in the owner's browser
    unsigned short port = 8912;                      // where the login comes back to; taken: a free one
    double settle = .5;                // a song skipped sooner than this costs no request
    double again[2] = { 1, 3 };        // Spotify still names another song: ask again after these
    double retry = 5;                  // after a 5xx or no answer, once
    double timeout = 5;                // the most a request has
    double quiet = 60, most = 86400;   // after a 429 that names no wait, and the longest wait believed
    double login = 180, visit = 2;     // how long the login is waited for, and one connection to it
};

class Library {
public:
    // `folder`: %USERPROFILE%\.dynamic-island. `changed` comes from another thread and may only post a message.
    Library(std::filesystem::path folder, std::function<void()> changed, LibrarySetup setup = {});
    ~Library();                                          // ends within 0.5 s, also in the middle of a request or a login
    void song(unsigned id, std::wstring title, std::wstring artist);   // as Windows reports it; empty title: none. Returns at once
    void click(unsigned id);                             // the song the button was shown for. Returns at once
    Saved now() const;                                   // from any thread, never waits
    // The API keys page. `changed` is told of a new line() too.
    void connect();                                      // the owner's click: the ID read anew, Spotify's sign-in in the browser
    void disconnect();                                   // Remove: signed out, the ID stays
    KeyLine line() const;                                // None: no ID; Saved: not signed in; Works: signed in; Browser, Failed, Ended

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
