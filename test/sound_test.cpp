// The wave's hearing: the splitting on made-up sound, then the real capture of this program's own tone.
//   sound_test             the checks, under 30 s. Its tones are 16 of 32767 (-66 dB), 3 s at most each.
//   sound_test --spotify   listens for 20 s to a Spotify that is playing, and says what the bars did and what it cost.
//                          It presses nothing.
// Nothing is written but a copy of this program, and only heights and numbers are printed.
#include "../src/logic.h"
#include "../src/sound.h"
#include <windows.h>
#include <intrin.h>
#include <mmsystem.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr int Rate = Splitter::Rate, PerFrame = Rate / 60;

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    fflush(stdout);
    failures += !ok;
}
std::string num(double v, int places = 2) {
    char text[32];
    snprintf(text, sizeof text, "%.*f", places, v);
    return text;
}

// ====================================================================== what the bars did

using Bars = std::array<float, 6>;
using Series = std::vector<Bars>;   // one entry for each screen frame, 60 a second

Bars six(const float (&v)[6]) { return { v[0], v[1], v[2], v[3], v[4], v[5] }; }

// the height under which `share` of the frames [from, to) lie
double under(const Series& s, int bar, double share, size_t from = 0, size_t to = SIZE_MAX) {
    std::vector<float> v;
    for (size_t i = from; i < std::min(to, s.size()); ++i) v.push_back(s[i][bar]);
    std::sort(v.begin(), v.end());
    return v.empty() ? -1 : v[static_cast<size_t>(share * (v.size() - 1))];
}
double pinned(const Series& s, int bar, size_t from = 0) {   // the share of frames at 0.95 or more
    size_t n = 0;
    for (size_t i = from; i < s.size(); ++i) n += s[i][bar] >= .95f;
    return s.size() > from ? static_cast<double>(n) / (s.size() - from) : 1;
}
std::string row(const Series& s, double share, size_t from = 0) {
    std::string text;
    for (int i = 0; i < 6; ++i) text += " " + num(under(s, i, share, from));
    return text;
}

// ====================================================================== made-up sound

// The splitter as the island uses it: read at every screen frame, and the logic's smoothing after it.
struct Listener {
    Splitter split;
    Logic logic;
    float bars[6] = {};
    double t = 0;
    Series raw, shown;

    Listener() { logic.music(Music::Playing, false, 0); }
    void hear(const std::vector<float>& sound, float gain = 1) {
        float block[PerFrame];
        for (size_t at = 0; at + PerFrame <= sound.size(); at += PerFrame) {
            for (int i = 0; i < PerFrame; ++i) block[i] = sound[at + i] * gain;
            split.add(block, PerFrame, bars);
            logic.levels(bars);
            const Frame& f = logic.step(t += 1.0 / 60);
            raw.push_back(six(bars));
            shown.push_back(six(f.bars));
        }
    }
};

float noise(uint32_t& seed) {   // the same in every run
    seed = seed * 1664525 + 1013904223;
    return static_cast<float>(seed >> 8) / 8388608 - 1;
}

// A bass-heavy song at 120 beats: kick, bass line, snare, hats, and a voice that sings for 4 s and rests for 2.
std::vector<float> pop(double seconds) {
    std::vector<float> v(static_cast<size_t>(seconds * Rate));
    uint32_t seed = 1;
    float last = 0;
    for (size_t n = 0; n < v.size(); ++n) {
        const double t = static_cast<double>(n) / Rate;
        const double beat = std::fmod(t, .5), eighth = std::fmod(t, .25), second = std::fmod(t + .5, 1.0);
        const float white = noise(seed), hiss = white - last;
        last = white;
        const double note = std::array{ 82.0, 98.0, 110.0, 73.0 }[static_cast<int>(t / 2) % 4];
        double x = .5 * std::exp(-beat / .09) * std::sin(2 * Pi * 55 * beat)
                 + .25 * std::exp(-eighth / .2) * (std::sin(2 * Pi * note * t) + .4 * std::sin(4 * Pi * note * t))
                 + .12 * std::exp(-second / .07) * white
                 + .03 * std::exp(-eighth / .02) * hiss;
        if (std::fmod(t, 6) < 4) {
            const double syllable = std::fmod(t, .35), pitch = std::array{ 220.0, 262.0, 247.0, 330.0, 294.0 }[static_cast<int>(t / .35) % 5];
            for (int h = 1; h <= 12; ++h) x += .08 / h * std::sin(Pi * syllable / .35) * std::sin(2 * Pi * pitch * h * t);
        }
        v[n] = static_cast<float>(x);
    }
    return v;
}

// one tone in each band, all as loud; `louder`: the band whose tone is three times as strong
std::vector<float> tones(double seconds, int louder = -1) {
    constexpr double hz[6] = { 60, 170, 450, 1100, 3000, 8000 };
    std::vector<float> v(static_cast<size_t>(seconds * Rate));
    for (size_t n = 0; n < v.size(); ++n)
        for (int i = 0; i < 6; ++i) v[n] += static_cast<float>((i == louder ? .15 : .05) * std::sin(2 * Pi * hz[i] * n / Rate));
    return v;
}

// ====================================================================== 1: the splitting

void eachBand() {
    Listener settled;
    settled.hear(tones(10));
    const size_t before = settled.raw.size();
    for (int louder = 0; louder < 6; ++louder) {
        Listener l = settled;
        l.hear(tones(.3, louder));
        double rise[6] = {};
        for (int i = 0; i < 6; ++i) {
            for (size_t k = before; k < l.raw.size(); ++k) rise[i] += l.raw[k][i] / (l.raw.size() - before);
            for (size_t k = before - 18; k < before; ++k) rise[i] -= l.raw[k][i] / 18.0;
        }
        const int most = static_cast<int>(std::max_element(rise, rise + 6) - rise);
        check(most == louder && rise[louder] > .05, "a louder tone in band " + std::to_string(louder) + " raises bar " + std::to_string(most) +
                                                        " most, by " + num(rise[most]));
    }
}

void song() {
    Listener l;
    l.hear(pop(40));
    const size_t from = 2 * 60;
    for (const auto* s : { &l.raw, &l.shown }) {
        const std::string what = s == &l.raw ? "split" : "after the logic";
        printf("     %-16s median%s\n     %-16s p10   %s\n     %-16s p90   %s\n", what.c_str(), row(*s, .5, from).c_str(), "",
               row(*s, .1, from).c_str(), "", row(*s, .9, from).c_str());
        double worst = 0, least = 1;
        for (int i = 0; i < 6; ++i) {
            worst = std::max(worst, pinned(*s, i, from));
            least = std::min(least, under(*s, i, .9, from) - under(*s, i, .1, from));
        }
        check(worst <= .05, what + ": a bass-heavy song, no bar at 0.95 or more in over 5 % of frames (most " + num(100 * worst, 1) + " %)");
        check(least >= .3, what + ": every bar moves by 0.3 or more from p10 to p90 (least " + num(least) + ")");
    }
}

void volume() {
    Listener full, tenth;
    full.hear(pop(12)), tenth.hear(pop(12), .1f);
    double apart = 0;
    for (size_t k = 3 * 60; k < full.raw.size(); ++k)
        for (int i = 0; i < 6; ++i) apart += std::abs(full.raw[k][i] - tenth.raw[k][i]) / (6.0 * (full.raw.size() - 3 * 60));
    check(!full.raw.empty() && apart < .01 && under(full.raw, 0, .9) - under(full.raw, 0, .1) > .1,
          "a tenth of the volume: the same picture (bars " + num(apart, 3) + " apart)");

    Listener turned = full;
    full.hear(pop(30)), turned.hear(pop(30), .1f);
    const size_t late = full.raw.size() - 6 * 60;
    double most = 0;
    for (int i = 0; i < 6; ++i) most = std::max(most, std::abs(under(full.raw, i, .5, late) - under(turned.raw, i, .5, late)));
    check(most < .1, "turned down to a tenth in the middle: 24 s later the medians are within " + num(most));
}

void verse() {
    Listener l;
    l.hear(pop(24));
    const size_t chorus = l.raw.size() - 6 * 60;
    double loud = 0, soft = 0;
    for (int i = 0; i < 6; ++i) loud += under(l.raw, i, .5, chorus) / 6;
    l.hear(pop(6), .5f);
    for (int i = 0; i < 6; ++i) soft += under(l.raw, i, .5, chorus + 6 * 60) / 6;
    check(loud - soft > .1, "a verse at half the volume looks quieter: median " + num(soft) + " against " + num(loud));
}

void silence() {
    Splitter s;
    float bars[6];
    std::vector<float> quiet(Rate);   // -66 dB
    for (int n = 0; n < Rate; ++n) quiet[n] = static_cast<float>(.0005 * std::sin(2 * Pi * 440 * n / Rate));
    check(!s.heard(), "nothing fed: nothing heard");
    s.add(quiet.data(), quiet.size(), bars);
    check(s.heard(), "a tone at -66 dB is heard");
    s.add(nullptr, Rate / 2, bars);
    check(s.heard(), "half a second of exact silence: still heard");
    s.add(nullptr, Rate * 7 / 10, bars);
    check(!s.heard(), "over a second of exact silence: not heard");
    s.add(quiet.data(), 480, bars);
    check(s.heard(), "and heard again with the next block");
}

// ====================================================================== 2: the real capture

double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// This program's own sound, at 16 of 32767 (-66 dB): nobody hears it.
struct Tone {
    std::vector<short> samples;
    HWAVEOUT out = nullptr;
    WAVEHDR block{};
    explicit Tone(double length) : samples(static_cast<size_t>(length * Rate)) {
        for (size_t n = 0; n < samples.size(); ++n) samples[n] = static_cast<short>(std::lround(16 * std::sin(2 * Pi * 440 * n / Rate)));
        const WAVEFORMATEX format{ WAVE_FORMAT_PCM, 1, Rate, Rate * 2, 2, 16, 0 };
        if (waveOutOpen(&out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            check(false, "no sound output to play the test's tone on");
            return;
        }
        block.lpData = reinterpret_cast<LPSTR>(samples.data());
        block.dwBufferLength = static_cast<DWORD>(samples.size() * 2);
        waveOutPrepareHeader(out, &block, sizeof block);
        waveOutWrite(out, &block, sizeof block);
    }
    ~Tone() {
        if (!out) return;
        waveOutReset(out);
        waveOutUnprepareHeader(out, &block, sizeof block);
        waveOutClose(out);
    }
};

// seconds until levels() answers `wanted`; -1: not within `most`
double until(const Sound& s, bool wanted, double most) {
    float bars[6];
    for (const double begun = seconds(); seconds() - begun < most; Sleep(5))
        if (s.levels(bars) == wanted) return seconds() - begun;
    return -1;
}

void ends(std::unique_ptr<Sound>& s, const std::string& when) {
    const double begun = seconds();
    s.reset();
    const double took = seconds() - begun;
    check(took < .5, "the destructor " + when + " returns after " + num(took, 3) + " s");
}

void own(const wchar_t* self) {
    const Tone tone(2.9);
    auto s = std::make_unique<Sound>(self);
    float bars[6] = {};
    Sleep(200);
    check(!s->levels(bars) && s->wakes() == 0, "not told to listen: nothing, and the thread sleeps");
    s->listen(true);
    const double came = until(*s, true, 1.5);
    check(came >= 0, "its own tone: heights after " + num(came, 3) + " s");
    Sleep(200);
    const bool there = s->levels(bars);
    check(there && std::all_of(bars, bars + 6, [](float v) { return v > 0 && v < 1; }) && bars[2] > .5,
          "the tone at 440 Hz: bar 2 at " + num(bars[2]) + ", all within 0 and 1");
    s->listen(false);
    check(!s->levels(bars), "listen(false): nothing is heard at once");
    Sleep(100);
    const unsigned woke = s->wakes();
    Sleep(300);
    check(woke > 0 && s->wakes() == woke, "and then the thread sleeps (" + std::to_string(s->wakes() - woke) + " wakes in 0.3 s, " + std::to_string(woke) + " before)");
    s->listen(true);
    const double again = until(*s, true, 1.5);
    check(again >= 0 && again < .3, "listen(true): heights are back after " + num(again, 3) + " s");
    ends(s, "while listening");

    s = std::make_unique<Sound>(self);
    ends(s, "never told to listen");
    s = std::make_unique<Sound>(self);
    s->listen(true);
    ends(s, "right after listen(true)");
    s = std::make_unique<Sound>(self);
    s->listen(true);
    until(*s, true, 1);
    s->listen(false);
    ends(s, "after listen(false)");
}

// ====================================================================== 3: a process that is not there yet

// A copy of this program under another name, playing the tone for 1.2 s and gone then.
struct Copy {
    PROCESS_INFORMATION running{};
    explicit Copy(const std::wstring& path) {
        std::wstring line = L"\"" + path + L"\" --tone";
        STARTUPINFOW how{ sizeof how };
        if (!CreateProcessW(path.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &running))
            check(false, "the copy does not start");
    }
    ~Copy() {
        WaitForSingleObject(running.hProcess, 5000);
        CloseHandle(running.hThread);
        CloseHandle(running.hProcess);
    }
};

void later(const std::wstring& self) {
    const wchar_t* const name = L"island_sound_copy.exe";
    const std::wstring path = self.substr(0, self.find_last_of(L"\\/") + 1) + name;
    auto s = std::make_unique<Sound>(name);
    float bars[6];
    s->listen(true);
    Sleep(2100);
    check(!s->levels(bars), "no such process: nothing is heard");
    check(s->wakes() <= 3, "and nothing spins: " + std::to_string(s->wakes()) + " wakes in 2.1 s");
    check(CopyFileW(self.c_str(), path.c_str(), FALSE), "a copy of the test, to be that process");
    for (const std::string when : { "that starts later", "that comes back after it has gone" }) {
        const Copy copy(path);
        const double came = until(*s, true, 3);
        check(came >= 0, "a process " + when + ": heights after " + num(came) + " s");
        WaitForSingleObject(copy.running.hProcess, 5000);
        check(until(*s, false, 1.5) >= 0, "and nothing once it is gone");
    }
    ends(s, "with no such process");
    DeleteFileW(path.c_str());
}

// ====================================================================== 4: the owner's Spotify, by hand

int spotify() {
    Sound s;
    s.listen(true);
    if (until(s, true, 3) < 0) {
        printf("nothing heard from Spotify: it is not playing here, or there is no capture\n");
        return 0;
    }
    Logic logic;
    logic.music(Music::Playing, false, 0);
    Series raw, shown;
    int frames = 0;
    // what the whole program spends beside this thread: the listening, the splitting and Windows' part in our process
    ULONG64 all[2], mine[2];
    QueryProcessCycleTime(GetCurrentProcess(), &all[0]);
    QueryThreadCycleTime(GetCurrentThread(), &mine[0]);
    const ULONG64 ticks = __rdtsc();
    for (const double begun = seconds(); seconds() - begun < 20; Sleep(16), ++frames) {
        float bars[6];
        const bool heard = s.levels(bars);
        if (heard) logic.levels(bars);
        const Frame& f = logic.step(seconds() - begun);
        if (!heard) continue;
        raw.push_back(six(bars));
        shown.push_back(six(f.bars));
    }
    QueryProcessCycleTime(GetCurrentProcess(), &all[1]);
    QueryThreadCycleTime(GetCurrentThread(), &mine[1]);
    const double core = static_cast<double>((all[1] - all[0]) - (mine[1] - mine[0])) / (__rdtsc() - ticks);
    printf("heard in %d of %d frames\n", static_cast<int>(raw.size()), frames);
    if (raw.empty()) return 0;
    printf("target median     .63 .38 .81 .58 .47 .16\n");
    for (const auto* series : { &raw, &shown }) {
        const char* const what = series == &raw ? "split" : "after the logic";
        std::string loud;
        for (int i = 0; i < 6; ++i) loud += " " + num(100 * pinned(*series, i), 1);
        printf("%s\n  median%s\n  p10   %s\n  p90   %s\n  %% of frames at 0.95 or more%s\n", what, row(*series, .5).c_str(),
               row(*series, .1).c_str(), row(*series, .9).c_str(), loud.c_str());
    }
    printf("listening and splitting: %.2f %% of one core over 20 s\n", 100 * core);
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && std::wstring(argv[1]) == L"--tone") {
        const Tone tone(1.2);
        Sleep(1300);
        return 0;
    }
    if (argc > 1 && std::wstring(argv[1]) == L"--spotify") return spotify();
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    eachBand();
    song();
    volume();
    verse();
    silence();
    own(wcsrchr(self, L'\\') + 1);
    later(self);
    printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
