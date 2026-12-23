// The timed lyrics of the song that is playing, from LRCLIB, a free public service without a login. It is given the
// title, artist, album and length, and nothing else. What it says is kept in a folder on this PC.
#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct Line { double at; std::wstring words; };          // seconds from the start of the song, rising
using Lines = std::vector<Line>;
int lineAt(const Lines& lines, double pos);              // the line being sung; -1: before the first

// What a test replaces. As they stand, these are the real ones. Waits are in seconds.
struct LyricsSetup {
    std::wstring address = L"https://lrclib.net";
    double settle = 1;                 // title, artist and length are this long still before a song is asked about
    double retry = 5;                  // after a 5xx or no answer, once
    double timeout = 10;               // the most a request has
    double quiet = 60, most = 86400;   // after a 429 that names no wait, and the longest wait believed
};

class Lyrics {
public:
    // folder: %USERPROFILE%\.dynamic-island\lyrics. `changed` comes from another thread and may only post a message.
    Lyrics(std::filesystem::path folder, std::function<void()> changed, LyricsSetup setup = {});
    ~Lyrics();                                           // ends within 0.5 s, also in the middle of a request
    // as Windows reports it; returns at once
    void song(unsigned id, std::wstring title, std::wstring artist, std::wstring album, double dur);
    std::shared_ptr<const Lines> now(unsigned id) const; // null: none, or not known yet. From any thread, never waits
    // The answer for that song is still on its way. `changed` is not called for "none": it is seen here.
    bool coming(unsigned id) const;                      // from any thread, never waits

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
