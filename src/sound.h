// What the wave shows: how loud Spotify is in six bands, bass to treble. It hears Spotify's own sound only, never the
// microphone, and keeps none of it beyond the block being split.
#pragma once
#include <cstddef>
#include <memory>
#include <string>

// Samples in, six heights out. No Windows and no clock: time is counted in samples.
class Splitter {
public:
    static constexpr int Rate = 48000;
    Splitter();
    // Mono samples at Rate; null: that many of exact silence. True: `bars` was written (every 1/30 s of sound).
    bool add(const float* in, size_t n, float (&bars)[6]);
    bool heard() const { return zeros_ < Rate; }   // false: nothing but exact silence for a second
private:
    struct Band {
        double b = 0, a1 = 0, a2 = 0, z[4] = {};   // two band passes in a row
        double sum = 0;                            // of the squares so far
        double usual = -200, swing = 0;            // in dB: its level of late, and how far it strays from that
    } band_[6];
    size_t zeros_ = Rate, age_ = 0;                // samples: of silence in a row; of sound ever
    int in_ = 0;
};

// Listens to one program's own sound and splits it. All of it happens on a thread of its own.
class Sound {
public:
    explicit Sound(std::wstring exe = L"Spotify.exe");
    ~Sound();                                // ends within 0.5 s, whatever Windows is doing
    void listen(bool on);                    // on: music plays and the wave can be seen. Returns at once
    bool levels(float (&bars)[6]) const;     // 0..1 per bar, newest sound, bar 0 = bass. False: nothing is heard now
    unsigned wakes() const;                  // times the thread woke: for the test, that idle costs nothing
private:
    struct Impl;
    std::shared_ptr<Impl> d;                 // shared: a thread that Windows holds up outlives the destructor
};
