// What Spotify is playing, from Windows' media controls: no login, no network.
#pragma once
#include "frame.h"
#include <cstdint>
#include <functional>
#include <memory>

struct Cover {
    std::vector<uint32_t> pixels;            // premultiplied BGRA, as Renderer::cover takes it
    int width = 0, height = 0;
    uint32_t waveTop = 0, waveFoot = 0;      // 0xrrggbb, for the bars of the wave
};

struct Track {
    Music music = Music::None;               // None: no Spotify, or nothing in it
    std::wstring title, artist, album;
    double pos = 0, at = 0, dur = 0;         // seconds; it was at `pos` at the time `at` of the clock given to the constructor
    unsigned song = 0;                       // another number for each new song
    std::shared_ptr<const Cover> cover;      // null until this song's cover has arrived
    bool shuffle = false, canShuffle = false, canLoop = false;   // can: Spotify allows a change of it now
    Repeat loop = Repeat::Off;
    bool canSeek = false;                    // likewise: a jump to another place of the song
};

class Spotify {
public:
    // `changed` comes from another thread and may only post a message. `clock`: seconds, the island's one clock.
    Spotify(std::function<double()> clock, std::function<void()> changed, std::wstring app = L"Spotify.exe");
    ~Spotify();                              // afterwards `changed` is never called again
    Track now() const;                       // from any thread, never waits for Windows
    void toggle(); void next(); void previous();   // return at once
    void shuffle(bool on); void loop(Repeat to);   // likewise; what is so is in now(), once Spotify says so
    void seek(double seconds);               // likewise: there in the song
    static void open();                      // starts Spotify or brings it to the front (the link spotify:)
private:
    struct Impl;
    std::shared_ptr<Impl> d;                 // shared: an answer from Windows may arrive after the destructor
};
