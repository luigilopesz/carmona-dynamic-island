// The made-up player and Claude sessions of stage 1, as the mockup has them. Stages 2 and 3 throw this away.
#pragma once
#include "frame.h"
#include <cstdint>
#include <limits>

struct Song {
    const wchar_t *title, *artist;
    double dur, pos;               // seconds; pos: where the song is when it is picked
    bool lyrics;
    uint32_t waveTop, waveFoot;    // 0xrrggbb
    const char* art;               // SVG, 64 x 64
};
extern const Song kSongs[3];              // with lyrics, without, with a long title
extern const wchar_t* const kWords[8];    // the lyric lines, 4.2 s each
extern const wchar_t* const kProjects[3];
extern const wchar_t* const kAsk;

std::vector<uint32_t> art(const Song& song);   // the cover, 192 x 192, premultiplied BGRA; COM must be on

enum class Claude { Working, Needs, Done, Two, None };

// What is playing and which sessions there are. `now` is the logic's clock.
struct Demo {
    int song = 0;
    Music music = Music::Playing;
    std::vector<Session> sessions;
    Dictation::News dictation;   // the made-up one's: no key hook and no microphone; a test says what it does
    Assistant::News assistant;   // and the assistant's: no picture of the screen and no click

    explicit Demo(double now) : since(now) {}
    double pos(double now) const;
    void play(Music to, double now);
    void pick(int which, double now);                     // that song, from where it starts
    void seek(double to, double now) { start = to, since = now; }
    void claude(Claude which, double now);                // acts 3 s later, so the pointer can be moved away first
    void open(const std::string& session, double now);
    bool tick(double now);                                // true: something changed by itself
    double nextWake(double now) const;
    int line(double now) const;                           // the lyric line being sung; -1: the song has none
    void levels(double now, float (&bars)[6]) const;      // the mockup's recording of a real song

private:
    double start = kSongs[0].pos, since;                  // the position was `start` at `since`
    double due = std::numeric_limits<double>::infinity();
    Claude later = Claude::None;
};
