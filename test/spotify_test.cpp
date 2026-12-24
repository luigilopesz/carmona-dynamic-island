// Spotify against a made-up player, which is this program again under another name, so that it has another app id.
//   spotify_test [group...]            the checks, under a minute; each group in a process of its own
//   spotify_test --pictures <folder>   also saves each made-up cover beside its bars
//   spotify_test --owner               reads the Spotify that is running for 10 s. It never controls it.
// The made-up player plays no sound. While it exists Windows may send it the media keys, so each lives for seconds.
#include "../src/spotify.h"
#include "player.h"
#include <windows.h>
#include <psapi.h>
#include <roapi.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winstring.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowsapp.lib")

namespace {

using namespace madeup;

const wchar_t* const kOther = L"island_other.exe";      // some other player
const wchar_t* const kShop = L"SpotifyAB.SpotifyMusic_island_madeup.exe";   // an app id like the Store's Spotify has
const wchar_t* const kGone = L"island_gone.exe";        // one that leaves
const wchar_t* const kModes = L"island_modes.exe";      // for modes(): no other test runs a player of this name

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

double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// ====================================================================== the part under test, watched

struct Watched {
    std::mutex m;
    std::vector<Track> seen;              // what now() said at every call of `changed`
    std::atomic<int> changes = 0;
    bool record = true;
    std::unique_ptr<Spotify> spotify;

    explicit Watched(const wchar_t* app = kOurs) {
        spotify = std::make_unique<Spotify>([] { return seconds(); }, [this] {
            ++changes;
            if (!record || !spotify) return;
            const Track t = spotify->now();
            std::lock_guard lock(m);
            seen.push_back(t);
        }, app);
    }
    ~Watched() { spotify.reset(); }
    Track now() const { return spotify->now(); }
    // true as soon as `wanted` holds, false after `ms`
    template <class F> bool until(F wanted, int ms) {
        for (const double end = seconds() + ms / 1000.0; seconds() < end; Sleep(5))
            if (wanted(now())) return true;
        return wanted(now());
    }
    template <class F> bool ever(F seenThen) {
        std::lock_guard lock(m);
        return std::any_of(seen.begin(), seen.end(), seenThen);
    }
    void forget() {
        std::lock_guard lock(m);
        seen.clear();
        changes = 0;
    }
};

// Waits for the cover that `wanted` describes. Windows now and then loses a made-up player's picture, also with no island
// beside it: it then has none, however long it is asked. Then, and only then, the player is told the song once more.
template <class Wanted, class Again> void untilShown(Watched& w, Wanted wanted, Again again) {
    using Manager = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
    for (int tries = 0; tries < 3 && !w.until(wanted, 1000); ++tries)
        for (const auto& one : Manager::RequestAsync().get().GetSessions())
            if (one.SourceAppUserModelId() == kOurs && !one.TryGetMediaPropertiesAsync().get().Thumbnail()) again();
}

// where the song is now, as the island computes it from a Track
double running(const Track& t) { return t.music == Music::Playing ? t.pos + seconds() - t.at : t.pos; }

// ====================================================================== the groups

void start() {
    Watched w;
    Sleep(500);
    check(w.now().music == Music::None && w.changes == 0, "no player: None, changed not called");

    Player p;
    const double began = seconds();
    p.song("First", "Album One", "c86414");
    p.time(10, 200);
    p.status("playing");
    const bool came = w.until([](const Track& t) { return t.music == Music::Playing && t.title == L"First"; }, 3000);
    check(came && seconds() - began < 1, "a player starts while the island runs: its song after " + num(seconds() - began) + " s");
    const Track t = w.now();
    check(t.artist == L"Made Up" && t.album == L"Album One" && t.song == 1, "title, artist, album, song 1");
    check(t.dur == 200 && std::abs(running(t) - 10) < .6, "length 200, position " + num(running(t)) + " near 10");
}

void position() {
    {   // a player that has never set a timeline: Windows then says position 0 as of the year 1601
        Player p;
        p.song("Untimed", "Album One", "-");
        p.status("playing");
        Watched w;
        const bool came = w.until([](const Track& t) { return t.music == Music::Playing; }, 2000);
        Sleep(200);
        const Track t = w.now();
        check(came && t.dur == 0 && running(t) >= 0 && running(t) < 2, "no time given (year 1601): counts from now, at " + num(running(t), 3) + " s");
    }
    Player p;
    p.song("Clock", "Album One", "-");
    p.time(10, 200);
    p.status("playing");
    const double set = seconds();
    Sleep(1200);
    Watched w;   // the island starts while the song is already running
    w.until([](const Track& t) { return t.music == Music::Playing; }, 2000);
    double off = running(w.now()) - (10 + seconds() - set);
    check(std::abs(off) < .1, "attached 1.2 s after the report: position = reported + its age, off by " + num(off * 1000, 0) + " ms");

    // reports that agree change nothing: they are what a real player sends all the time
    Sleep(200);
    w.forget();
    const Track before = w.now();
    for (double slip : { 0.0, 0.15, -0.15, 0.0 }) {
        p.time(running(before) + slip, 200);
        Sleep(150);
    }
    check(w.changes == 0, "4 reports within 0.25 s of the running position: changed called " + std::to_string(w.changes) + " times");

    w.forget();
    double want = running(w.now()) + .6, from = seconds();
    p.time(want, 200);
    w.until([&](const Track& t) { return std::abs(running(t) - (want + seconds() - from)) < .1; }, 1000);
    off = running(w.now()) - (want + seconds() - from);
    check(std::abs(off) < .1 && w.changes == 1, "a report 0.6 s off is taken, off by " + num(off * 1000, 0) + " ms, changed " + std::to_string(w.changes));

    // no timeline report at pause or play, as Spotify may do it
    Sleep(500);
    w.forget();
    from = seconds(), want = running(w.now());
    p.status("paused");
    w.until([](const Track& t) { return t.music == Music::Paused; }, 1000);
    const double frozen = running(w.now());
    check(w.now().music == Music::Paused && std::abs(frozen - (want + seconds() - from)) < .1, "paused, with no report: stands at " + num(frozen));
    Sleep(700);
    check(running(w.now()) == frozen && w.changes == 1, "0.7 s later it still stands there, changed " + std::to_string(w.changes));
    w.forget();
    for (int i = 0; i < 3; ++i) {   // Spotify reports about every 4 s while paused
        p.time(frozen, 200);
        Sleep(100);
    }
    check(w.changes == 0, "3 reports while paused, same position: changed " + std::to_string(w.changes));
    from = seconds();
    p.status("playing");
    w.until([](const Track& t) { return t.music == Music::Playing; }, 1000);
    Sleep(300);
    off = running(w.now()) - (frozen + seconds() - from);
    check(w.now().music == Music::Playing && std::abs(off) < .1, "playing again: goes on from there, not counting the pause, off by " + num(off * 1000, 0) + " ms");

    w.forget();
    p.time(150, 200);
    w.until([](const Track& t) { return std::abs(running(t) - 150) < .5; }, 1000);
    check(std::abs(running(w.now()) - 150) < .5 && w.changes == 1, "seek: the new position, " + num(running(w.now())));

    const unsigned song = w.now().song;
    p.time(0, 200);
    w.until([](const Track& t) { return running(t) < 1; }, 1000);
    check(running(w.now()) < 1 && w.now().song == song, "the same song again: position starts over, same song number");

    p.time(199.8, 200);
    Sleep(600);
    p.status("paused");
    w.until([](const Track& t) { return t.music == Music::Paused; }, 1000);
    check(running(w.now()) == 200, "never past the end of the song: " + num(running(w.now()), 3) + " of 200");
}

void status() {
    Watched w;
    const auto playing = [](const Track& t) { return t.music == Music::Playing; };
    const auto none = [](const Track& t) { return t.music == Music::None; };
    auto p = std::make_unique<Player>();
    p->song("Stay", "Album One", "-");
    p->time(30, 200);
    p->status("playing");
    check(w.until(playing, 3000), "playing");

    for (const char* gone : { "stopped", "closed" }) {
        p->status(gone);
        check(w.until(none, 1000) && w.now().title.empty(), std::string("status ") + gone + ": None");
        p->status("playing");
        check(w.until(playing, 1000) && w.now().title == L"Stay", "and back to playing");
    }
    Sleep(300);
    w.forget();
    p->status("changing");
    Sleep(400);
    check(playing(w.now()) && w.changes == 0, "status changing: as before, changed " + std::to_string(w.changes));
    p->status("playing");
    Sleep(300);

    {   // somebody else plays at the same time, and speaks last
        w.forget();
        Player other(kOther);
        other.song("Theirs", "Elsewhere", "-");
        other.time(5, 99);
        other.status("playing");
        Sleep(400);
        other.song("Theirs again", "Elsewhere", "-");
        other.status("paused");
        Sleep(400);
        check(w.now().title == L"Stay" && playing(w.now()) && w.changes == 0,
              "another player at the same time: still ours, changed " + std::to_string(w.changes));
    }

    for (const bool killed : { false, true }) {
        const double closed = seconds();
        if (killed) p->kill();
        p.reset();
        const bool went = w.until(none, 3000);
        check(went && seconds() - closed < 2, std::string(killed ? "killed" : "closed") + " while playing: None after " + num(seconds() - closed) + " s");
        w.forget();
        p = std::make_unique<Player>();
        const double back = seconds();
        const std::wstring title = killed ? L"Back once more" : L"Back";
        p->status("playing");
        Sleep(100);
        p->song(killed ? "Back once more" : "Back", "Album One", "-");
        p->time(1, 200);
        check(w.until([&](const Track& t) { return t.music == Music::Playing && t.title == title && t.dur == 200; }, 3000) && seconds() - back < 1.1,
              "and it comes back: its song again after " + num(seconds() - back) + " s");
        check(!w.ever([&](const Track& t) { return !t.title.empty() && t.title != title; }), "without a glimpse of the old one");
    }
}

// the cover's colour at its middle, 0xaarrggbb
uint32_t middle(const Cover& c) { return c.pixels[size_t(c.height / 2) * c.width + c.width / 2]; }
bool has(const Track& t, uint32_t colour) { return t.cover && middle(*t.cover) == (0xff000000 | colour); }

void covers() {
    Watched w;
    Player p;
    p.song("Square", "Album One", "c86414");
    p.time(1, 200);
    p.status("playing");
    untilShown(w, [](const Track& t) { return t.cover != nullptr; }, [&] { p.song("Square", "Album One", "c86414"); });
    Track t = w.now();
    const Cover* c = t.cover.get();
    check(has(t, 0xc86414), "the cover arrives, premultiplied BGRA");
    check(c && c->width == 299 && c->height == 299 && c->pixels.size() == 299u * 299 && (c->pixels[0] >> 24) == 255,
          "300 x 300 with a half transparent top row and left column: cut to " + (c ? std::to_string(c->width) + " x " + std::to_string(c->height) : "?"));

    const struct { const char* spec; int width, height; const char* what; } sizes[] = {
        { "2ee6a6:64x48", 64, 48, "64 x 48 stays" }, { "1450c8:1200x900", 300, 225, "1200 x 900 is brought down to 300 x 225" } };
    for (int i = 0; i < 2; ++i) {
        const auto told = [&] { p.song("Size " + std::to_string(i), "Sizes " + std::to_string(i), sizes[i].spec); };
        told();
        untilShown(w, [&](const Track& s) { return s.cover && s.cover->width == sizes[i].width; }, told);
        const Track s = w.now();
        check(s.cover && s.cover->width == sizes[i].width && s.cover->height == sizes[i].height, sizes[i].what);
    }
    p.song("Bare", "No Pictures", "-");
    w.until([](const Track& s) { return s.title == L"Bare"; }, 1000);
    Sleep(300);
    check(w.now().title == L"Bare" && !w.now().cover, "no cover: null");
}

void changes() {
    constexpr uint32_t orange = 0xc86414, blue = 0x1450c8;
    Watched w;
    Player p;
    const auto named = [&](const wchar_t* title) { return [title](const Track& t) { return t.title == title; }; };
    p.song("Alpha", "One", "c86414");
    p.time(100, 200);
    p.status("playing");
    check(w.until([](const Track& t) { return t.cover != nullptr; }, 3000), "Alpha with its cover");

    // a change in pieces: length and position first, title and artist up to 850 ms later
    w.forget();
    p.time(0, 180);
    Sleep(600);
    Track t = w.now();
    check(t.title == L"Alpha" && t.dur == 200 && running(t) > 100,
          "new length, old title: held, still " + num(t.dur, 0) + " s at " + num(running(t), 1));
    p.song("Beta", "Two", "1450c8");
    check(w.until([](const Track& s) { return s.title == L"Beta" && s.dur == 180; }, 500) && running(w.now()) < 2,
          "the title comes: with the new length and position " + num(running(w.now())));
    check(!w.ever([](const Track& s) { return s.title == L"Alpha" && s.dur == 180; }), "never the old title with the new length");
    check(!w.ever([](const Track& s) { return s.title == L"Beta" && s.dur == 200; }), "nor the new title with the old length");
    check(w.until([](const Track& s) { return has(s, blue); }, 1000), "and its own cover");
    check(!w.ever([](const Track& s) { return s.title == L"Beta" && has(s, orange); }), "never the previous cover for it");

    double from = seconds();
    p.time(5, 150);
    w.until([](const Track& s) { return s.dur == 150; }, 2000);
    double took = seconds() - from;
    check(w.now().dur == 150 && took > .9 && took < 1.5, "a new length that no title follows: taken after " + num(took) + " s");

    // the cover comes later than the title
    p.song("Delta", "Four", "-");
    w.until(named(L"Delta"), 1000);
    Sleep(300);
    check(w.now().title == L"Delta" && !w.now().cover, "no cover yet: null, not the previous one");
    p.song("Delta", "Four", "c86414");
    check(w.until([](const Track& s) { return has(s, orange); }, 1000), "it comes later");

    // the cover is still the previous song's at first
    w.forget();
    p.song("Epsilon", "Five", "keep");
    w.until(named(L"Epsilon"), 1000);
    Sleep(500);
    check(w.now().title == L"Epsilon" && !w.now().cover, "Windows still has the previous cover: not shown");
    p.song("Epsilon", "Five", "1450c8");
    check(w.until([](const Track& s) { return has(s, blue); }, 1000), "then its own comes");
    check(!w.ever([](const Track& s) { return s.title == L"Epsilon" && has(s, orange); }), "never the previous one");

    w.forget();
    p.song("Zeta", "Five", "keep");
    w.until(named(L"Zeta"), 1000);
    check(has(w.now(), blue) && !w.ever([](const Track& s) { return s.title == L"Zeta" && !s.cover; }), "same album: the same cover, at once");

    from = seconds();
    p.song("Eta", "Another edition", "keep");
    w.until(named(L"Eta"), 1000);
    Sleep(1500);
    const bool waited = !w.now().cover;
    w.until([](const Track& s) { return s.cover != nullptr; }, 3000);
    took = seconds() - from;
    check(waited && has(w.now(), blue) && took > 2.5 && took < 4, "another album with the very same picture: believed after " + num(took) + " s");

    // five songs skipped quickly
    w.forget();
    const char* const colour[5] = { "aa0000", "00aa00", "0000aa", "aaaa00", "aa00aa" };
    const uint32_t value[5] = { 0xaa0000, 0x00aa00, 0x0000aa, 0xaaaa00, 0xaa00aa };
    for (int i = 0; i < 5; ++i) {
        p.time(0, 101 + i);
        Sleep(20);
        p.song("Skip " + std::to_string(i), "Skipped " + std::to_string(i), colour[i]);
        Sleep(40);
    }
    w.until([&](const Track& s) { return s.title == L"Skip 4" && s.dur == 105 && has(s, value[4]); }, 3000);
    t = w.now();
    check(t.title == L"Skip 4" && t.dur == 105 && has(t, value[4]), "five skips: ends on the last, its own length and cover");
    check(!w.ever([&](const Track& s) {
        for (int i = 0; i < 5; ++i)
            if (s.title == L"Skip " + std::to_wstring(i) && s.cover && !has(s, value[i])) return true;
        return false;
    }), "and no song ever showed another's cover");
    {
        std::lock_guard lock(w.m);
        std::map<std::wstring, unsigned> numbers;
        std::set<unsigned> used;
        bool kept = true;   // a title keeps its number, and no two titles share one
        for (const Track& s : w.seen)
            if (const auto [at, added] = numbers.try_emplace(s.title, s.song); added) kept &= used.insert(s.song).second;
            else kept &= at->second == s.song;
        check(kept && numbers.size() >= 1, "each song seen had a number of its own, " + std::to_string(numbers.size()) + " of them");
    }

    w.forget();
    p.song("", "", "keep", "", "");
    Sleep(300);
    check(w.now().title == L"Skip 4" && w.now().music == Music::Playing && w.changes == 0, "an update with no title and no artist: as before");
    p.song("Advert", "", "-", "", "");
    w.until(named(L"Advert"), 1000);
    check(w.now().title == L"Advert" && w.now().artist.empty() && w.now().music == Music::Playing, "only a title: that is what is there");
}

// Windows' manager, stood in for. In the group "request" the first request is never answered, the second fails and the
// rest are the real ones. In the groups "hung" and "store" it shows only our made-up players, so the running Spotify is
// out of sight.
using ManagerClass = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
using ManagerStatics = winrt::Windows::Media::Control::IGlobalSystemMediaTransportControlsSessionManagerStatics;
using SessionClass = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession;
std::atomic<int> asks = 0;
bool onlyPlayers = false;
ManagerStatics realManager{ nullptr };
HANDLE neverSet;

// A made-up player's session as it is, but for reads of title and cover: with the title "Never" such a read never ends,
// with "Slow" it takes 5.5 s.
using PropertiesClass = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionMediaProperties;
std::atomic<int> slowReads = 0;

// Reads of status or timeline, by where they were made: in a handler of that session, or beside them.
std::atomic<int> readInside = 0, readBeside = 0;
thread_local bool inHandler = false;

struct Dawdling : winrt::implements<Dawdling, winrt::Windows::Media::Control::IGlobalSystemMediaTransportControlsSession> {
    using Operation = winrt::Windows::Foundation::IAsyncOperation<bool>;
    template <class Args> using Handler = winrt::Windows::Foundation::TypedEventHandler<SessionClass, Args>;
    using Timeline = Handler<winrt::Windows::Media::Control::TimelinePropertiesChangedEventArgs>;
    using Playback = Handler<winrt::Windows::Media::Control::PlaybackInfoChangedEventArgs>;
    using Media = Handler<winrt::Windows::Media::Control::MediaPropertiesChangedEventArgs>;
    SessionClass real;
    explicit Dawdling(SessionClass session) : real(std::move(session)) {}
    winrt::hstring SourceAppUserModelId() { return real.SourceAppUserModelId(); }
    winrt::Windows::Foundation::IAsyncOperation<PropertiesClass> TryGetMediaPropertiesAsync() {
        const auto got = co_await real.TryGetMediaPropertiesAsync();
        const winrt::hstring title = got ? got.Title() : winrt::hstring{};
        if (title == L"Never") co_await winrt::resume_on_signal(neverSet);
        if (title == L"Slow") {
            ++slowReads;
            co_await winrt::resume_after(std::chrono::milliseconds(5500));
        }
        co_return got;
    }
    auto GetTimelineProperties() { return count(), real.GetTimelineProperties(); }
    auto GetPlaybackInfo() { return count(), real.GetPlaybackInfo(); }
    static void count() { ++(inHandler ? readInside : readBeside); }
    // every handler is given this stand-in as its sender, so that what it reads there is counted too
    template <class Args> Handler<Args> watched(const Handler<Args>& h) {
        return [h, self = get_strong()](const SessionClass&, const Args& args) {
            inHandler = true;
            h(self.template as<SessionClass>(), args);
            inHandler = false;
        };
    }
    winrt::event_token TimelinePropertiesChanged(const Timeline& h) { return real.TimelinePropertiesChanged(watched(h)); }
    void TimelinePropertiesChanged(const winrt::event_token& t) noexcept { real.TimelinePropertiesChanged(t); }
    winrt::event_token PlaybackInfoChanged(const Playback& h) { return real.PlaybackInfoChanged(watched(h)); }
    void PlaybackInfoChanged(const winrt::event_token& t) noexcept { real.PlaybackInfoChanged(t); }
    winrt::event_token MediaPropertiesChanged(const Media& h) { return real.MediaPropertiesChanged(watched(h)); }
    void MediaPropertiesChanged(const winrt::event_token& t) noexcept { real.MediaPropertiesChanged(t); }
    // the buttons lead nowhere
    Operation TryPlayAsync() { return nullptr; }
    Operation TryPauseAsync() { return nullptr; }
    Operation TryStopAsync() { return nullptr; }
    Operation TryRecordAsync() { return nullptr; }
    Operation TryFastForwardAsync() { return nullptr; }
    Operation TryRewindAsync() { return nullptr; }
    Operation TrySkipNextAsync() { return nullptr; }
    Operation TrySkipPreviousAsync() { return nullptr; }
    Operation TryChangeChannelUpAsync() { return nullptr; }
    Operation TryChangeChannelDownAsync() { return nullptr; }
    Operation TryTogglePlayPauseAsync() { return nullptr; }
    Operation TryChangeAutoRepeatModeAsync(media::MediaPlaybackAutoRepeatMode) { return nullptr; }
    Operation TryChangePlaybackRateAsync(double) { return nullptr; }
    Operation TryChangeShuffleActiveAsync(bool) { return nullptr; }
    Operation TryChangePlaybackPositionAsync(int64_t) { return nullptr; }
};

struct OnlyPlayers : winrt::implements<OnlyPlayers, winrt::Windows::Media::Control::IGlobalSystemMediaTransportControlsSessionManager> {
    using Manager = ManagerClass;
    using Listed = winrt::Windows::Foundation::TypedEventHandler<Manager, winrt::Windows::Media::Control::SessionsChangedEventArgs>;
    using Current = winrt::Windows::Foundation::TypedEventHandler<Manager, winrt::Windows::Media::Control::CurrentSessionChangedEventArgs>;
    Manager real{ nullptr };
    winrt::Windows::Foundation::Collections::IVectorView<SessionClass> GetSessions() {
        auto ours = winrt::single_threaded_vector<SessionClass>();
        for (const auto& one : real.GetSessions())
            if (std::wstring_view(one.SourceAppUserModelId()).find(L"island_") != std::wstring_view::npos)
                ours.Append(winrt::make<Dawdling>(one).as<SessionClass>());
        return ours.GetView();
    }
    SessionClass GetCurrentSession() { return nullptr; }
    winrt::event_token SessionsChanged(const Listed& h) { return real.SessionsChanged(h); }
    void SessionsChanged(const winrt::event_token& t) noexcept { real.SessionsChanged(t); }
    winrt::event_token CurrentSessionChanged(const Current& h) { return real.CurrentSessionChanged(h); }
    void CurrentSessionChanged(const winrt::event_token& t) noexcept { real.CurrentSessionChanged(t); }
};

struct StandIn : winrt::implements<StandIn, ManagerStatics> {
    winrt::Windows::Foundation::IAsyncOperation<ManagerClass> RequestAsync() {
        if (onlyPlayers) {
            const auto shown = winrt::make_self<OnlyPlayers>();
            shown->real = co_await realManager.RequestAsync();
            co_return shown.as<ManagerClass>();
        }
        const int n = ++asks;
        if (n == 1) co_await winrt::resume_on_signal(neverSet);
        if (n == 2) throw winrt::hresult_error(E_FAIL);
        co_return co_await realManager.RequestAsync();
    }
};

int32_t __stdcall activate(void* classId, winrt::guid const& iid, void** factory) noexcept {
    const auto name = static_cast<HSTRING>(classId);
    if (std::wstring_view(WindowsGetStringRawBuffer(name, nullptr)) != L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager")
        return RoGetActivationFactory(name, reinterpret_cast<const GUID&>(iid), factory);
    const winrt::hstring real{ WindowsGetStringRawBuffer(name, nullptr) };
    if (!realManager && FAILED(RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(real)), reinterpret_cast<const GUID&>(winrt::guid_of<ManagerStatics>()),
                                                      winrt::put_abi(realManager))))
        return E_FAIL;
    return winrt::make<StandIn>().as(iid, factory);
}

void request() {
    neverSet = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    winrt_activation_handler = activate;
    Player p;
    p.song("Patience", "Album One", "-");
    p.time(10, 200);
    p.status("playing");
    const double began = seconds();
    Watched w;
    const auto playing = [](const Track& t) { return t.music == Music::Playing; };
    Sleep(2000);
    check(asks == 1 && w.now().music == Music::None, "the manager never answers: waiting, asked " + std::to_string(asks) + " time");
    const bool came = w.until(playing, 14000);
    const double took = seconds() - began;
    check(came && took > 9 && took < 11.5, "given up after 5 s, the next one fails, asked again 5 s later: the song after " + num(took) + " s");
    Sleep(1500);
    check(asks == 4, "and once more, half a second after the session appeared, then never: " + std::to_string(asks) + " requests");

    p.say("quit");
    w.until([](const Track& t) { return t.music == Music::None; }, 3000);
    Sleep(800);
    check(asks == 4, "a session that goes asks for nothing: " + std::to_string(asks));
    Player again;
    again.song("Back", "Album One", "-");
    again.status("playing");
    w.until(playing, 2000);
    Sleep(1500);
    check(playing(w.now()) && asks == 5, "one that appears asks once more: " + std::to_string(asks));
}

std::wstring pictures;   // --pictures <folder>

struct Rgb { int r, g, b; };
Rgb rgb(uint32_t c) { return { int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255) }; }
double luminance(uint32_t c) {   // WCAG's, against which black is 0
    const auto lin = [](int v) { const double s = v / 255.0; return s <= .04045 ? s / 12.92 : std::pow((s + .055) / 1.055, 2.4); };
    const Rgb a = rgb(c);
    return .2126 * lin(a.r) + .7152 * lin(a.g) + .0722 * lin(a.b);
}
double contrast(uint32_t c) { return (luminance(c) + .05) / .05; }
double hue(uint32_t c) {   // degrees; -1: grey
    const Rgb a = rgb(c);
    const int hi = std::max({ a.r, a.g, a.b }), lo = std::min({ a.r, a.g, a.b }), d = hi - lo;
    if (d < 12) return -1;
    const double h = hi == a.r ? std::fmod(double(a.g - a.b) / d + 6, 6.0) : hi == a.g ? double(a.b - a.r) / d + 2 : double(a.r - a.g) / d + 4;
    return h * 60;
}
bool tinted(uint32_t c, double degrees) { return hue(c) >= 0 && std::abs(std::remainder(hue(c) - degrees, 360.0)) < 20; }
std::string hex(uint32_t c) {
    char text[8];
    snprintf(text, sizeof text, "%06x", c);
    return text;
}

// Each cover with the six bars of the wave beside it, at the large player's sizes four times over, on black.
void sheet(const std::vector<std::shared_ptr<const Cover>>& covers, const std::wstring& file) {
    constexpr int side = 259, row = side + 20, width = 20 + side + 40 + 6 * 19 + 40;
    const int height = int(covers.size()) * row + 20;
    std::vector<uint8_t> out(size_t(width) * height * 4, 0);
    const auto put = [&](int x, int y, uint32_t c) {
        uint8_t* p = &out[(size_t(y) * width + x) * 4];
        p[0] = uint8_t(c), p[1] = uint8_t(c >> 8), p[2] = uint8_t(c >> 16), p[3] = 255;
    };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) put(x, y, 0);
    constexpr double bars[6] = { .63, .38, .81, .58, .47, .16 };
    for (size_t i = 0; i < covers.size(); ++i) {
        const Cover& c = *covers[i];
        const int top = 20 + int(i) * row;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) put(20 + x, top + y, c.pixels[size_t(y * c.height / side) * c.width + x * c.width / side]);
        for (int b = 0; b < 6; ++b) {
            const int h = int(bars[b] * 132), from = top + (side - h) / 2;
            for (int y = 0; y < h; ++y) {
                const double t = (from + y - top - (side - 132) / 2) / 132.0;   // one gradient over the wave's box
                const Rgb a = rgb(c.waveTop), z = rgb(c.waveFoot);
                const auto mix = [&](int p, int q) { return uint32_t(p + (q - p) * t + .5); };
                for (int x = 0; x < 11; ++x) put(20 + side + 40 + b * 19 + x, from + y, mix(a.r, z.r) << 16 | mix(a.g, z.g) << 8 | mix(a.b, z.b));
            }
        }
    }
    streams::InMemoryRandomAccessStream stream;
    const auto encoder = imaging::BitmapEncoder::CreateAsync(imaging::BitmapEncoder::PngEncoderId(), stream).get();
    encoder.SetPixelData(imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Ignore, width, height, 96, 96, out);
    encoder.FlushAsync().get();
    std::vector<uint8_t> bytes(size_t(stream.Size()));
    streams::DataReader reader{ stream.GetInputStreamAt(0) };
    reader.LoadAsync(uint32_t(bytes.size())).get();
    reader.ReadBytes(bytes);
    FILE* f = nullptr;
    const bool wrote = !_wfopen_s(&f, file.c_str(), L"wb") && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (f) fclose(f);
    check(wrote, "picture saved: " + winrt::to_string(file));
}

void colours() {
    winrt::init_apartment();   // for the picture
    Watched w;
    Player p;
    p.time(1, 200);
    p.status("playing");
    std::vector<std::shared_ptr<const Cover>> all;
    int n = 0;
    const auto of = [&](const char* spec) {
        const std::string title = "Colour " + std::to_string(++n);
        const std::wstring wide(title.begin(), title.end());
        p.song(title, title, spec);
        untilShown(w, [&](const Track& t) { return t.title == wide && t.cover != nullptr; }, [&] { p.song(title, title, spec); });
        const Track t = w.now();
        if (t.title != wide || !t.cover) return std::make_shared<const Cover>();
        all.push_back(t.cover);
        return t.cover;
    };
    const auto pair = [](const Cover& c) { return hex(c.waveTop) + " over " + hex(c.waveFoot); };
    const auto seen = [&](const Cover& c) {   // both on pure black, the lighter one on top
        return contrast(c.waveTop) >= 4.5 && contrast(c.waveFoot) >= 4.5 && luminance(c.waveTop) > luminance(c.waveFoot);
    };

    auto c = of("darkblue");
    check(seen(*c) && tinted(c->waveTop, 225) && tinted(c->waveFoot, 225), "dark blue: two blues, lifted: " + pair(*c));
    c = of("redspot");
    check(seen(*c) && tinted(c->waveTop, 0) && tinted(c->waveFoot, 0), "almost black with a small red spot: reds: " + pair(*c));
    c = of("pastel");
    check(seen(*c) && ((tinted(c->waveTop, 210) && tinted(c->waveFoot, 345)) || (tinted(c->waveTop, 345) && tinted(c->waveFoot, 210))), "pastel: its pink and its blue: " + pair(*c));
    for (const char* plain : { "grey", "white" }) {
        c = of(plain);
        check(seen(*c) && hue(c->waveTop) < 0 && hue(c->waveFoot) < 0 && rgb(c->waveTop).r > rgb(c->waveFoot).r + 40,
              std::string(plain) + ", without colour: light grey over mid grey: " + pair(*c));
    }
    c = of("2ee6a6");
    check(seen(*c) && tinted(c->waveTop, 159) && tinted(c->waveFoot, 159), "one flat colour: a light shade of it over it: " + pair(*c));
    c = of("two");
    check(seen(*c) && ((tinted(c->waveTop, 33) && tinted(c->waveFoot, 221)) || (tinted(c->waveTop, 221) && tinted(c->waveFoot, 33))), "two strong colours: both: " + pair(*c));
    const uint32_t top = c->waveTop, foot = c->waveFoot;
    of("2ee6a6");
    c = of("two");
    check(c->waveTop == top && c->waveFoot == foot, "the same cover, the same colours");

    if (!pictures.empty() && all.size() > 7) {
        all.resize(7);
        sheet(all, pictures + L"\\wave-colours.png");
    }
}

void controls() {
    Watched w;
    // with no session they do nothing
    w.spotify->toggle(), w.spotify->next(), w.spotify->previous();
    Player p;
    p.song("Buttons", "Album One", "-");
    p.time(10, 200);
    p.status("playing");
    w.until([](const Track& t) { return t.title == L"Buttons" && t.music == Music::Playing; }, 3000);
    check(w.now().title == L"Buttons", "the made-up player is the one followed");
    if (w.now().title != L"Buttons") return;   // never press a button on anything else

    double slowest = 0;
    const auto press = [&](void (Spotify::*button)(), const char* wanted) {
        p.pressed.clear();
        const double from = seconds();
        (w.spotify.get()->*button)();
        slowest = std::max(slowest, seconds() - from);
        for (const double end = seconds() + 2; p.pressed.empty() && seconds() < end; Sleep(10)) p.say("ping");
        Sleep(50);
        p.say("ping");
        check(p.pressed == std::vector<std::string>{ wanted },
              std::string("arrives at the player as ") + wanted + (p.pressed.empty() ? " (nothing came)" : ""));
    };
    press(&Spotify::toggle, "pause");
    p.status("paused");
    w.until([](const Track& t) { return t.music == Music::Paused; }, 1000);
    press(&Spotify::toggle, "play");
    press(&Spotify::next, "next");
    press(&Spotify::previous, "previous");
    check(slowest < .005, "each call returns at once: slowest " + num(slowest * 1000, 3) + " ms");
    check(w.now().music == Music::Paused, "and changes nothing by itself: only the player's events do");
}

void modes() {
    Watched w(kModes);
    w.spotify->shuffle(true), w.spotify->loop(Repeat::All);   // with no session they do nothing
    Player p(kModes);
    p.song("Modes", "Album One", "-");
    p.time(10, 200);
    p.status("playing");
    const auto is = [](bool canShuffle, bool shuffle, bool canLoop, Repeat loop) {
        return [=](const Track& t) { return t.canShuffle == canShuffle && t.shuffle == shuffle && t.canLoop == canLoop && t.loop == loop; };
    };
    check(w.until([](const Track& t) { return t.title == L"Modes" && t.music == Music::Playing; }, 3000) && is(false, false, false, Repeat::Off)(w.now()),
          "a player that takes neither: shuffle and repeat off and not allowed");
    p.say("takes|shuffle");
    check(w.until(is(true, false, false, Repeat::Off), 2000), "it takes shuffle: that is allowed, repeat still not");
    p.say("takes|repeat"), p.say("shuffle|on"), p.say("repeat|all");
    check(w.until(is(true, true, true, Repeat::All), 2000), "shuffle on and repeat all, as the player says");
    p.say("repeat|one");
    check(w.until(is(true, true, true, Repeat::One), 2000), "repeat one");
    p.say("shuffle|off"), p.say("repeat|off");
    check(w.until(is(true, false, true, Repeat::Off), 2000), "both off again");
    if (w.now().title != L"Modes") return;   // never ask anything of anything else

    const auto asked = [&](auto ask, const char* wanted) {
        p.pressed.clear();
        ask();
        for (const double end = seconds() + 2; p.pressed.empty() && seconds() < end; Sleep(10)) p.say("ping");
        check(p.pressed == std::vector<std::string>{ wanted }, std::string("arrives at the player as ") + wanted + (p.pressed.empty() ? " (nothing came)" : ""));
    };
    asked([&] { w.spotify->shuffle(true); }, "shuffle on");
    asked([&] { w.spotify->loop(Repeat::All); }, "repeat all");
    asked([&] { w.spotify->loop(Repeat::One); }, "repeat one");
    check(is(true, false, true, Repeat::Off)(w.now()), "and asking changes nothing by itself: only the player's word does");
    p.say("shuffle|on"), p.say("repeat|all");   // Windows passes on no request for what already is so
    w.until(is(true, true, true, Repeat::All), 2000);
    asked([&] { w.spotify->shuffle(false); }, "shuffle off");
    asked([&] { w.spotify->loop(Repeat::Off); }, "repeat off");
}

// a jump: the place arrives counted from where the timeline starts, and only a player that takes it allows one
void seeking() {
    Watched w(kModes);
    w.spotify->seek(10);   // with no session it does nothing
    Player p(kModes);
    p.song("Seeking", "Album One", "-");
    p.time(10, 200, 5);
    p.status("playing");
    check(w.until([](const Track& t) { return t.title == L"Seeking" && t.music == Music::Playing && t.dur == 200; }, 3000) && !w.now().canSeek,
          "a player that takes no jumps: not allowed");
    p.say("takes|seek");
    check(w.until([](const Track& t) { return t.canSeek; }, 2000), "it takes them: allowed");
    if (w.now().title != L"Seeking") return;   // never ask anything of anything else
    w.spotify->seek(61.5);
    for (const double end = seconds() + 2; p.pressed.empty() && seconds() < end; Sleep(10)) p.say("ping");
    check(p.pressed == std::vector<std::string>{ "seek 66.500000" },
          "the jump to 61.5 arrives at the player as 66.5, its timeline starting at 5" + (p.pressed.empty() ? std::string(" (nothing came)") : ": " + p.pressed[0]));
}

double megabytes() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return m.PrivateUsage / 1048576.0;
}
// Processor time of this process in ms, counted in cycles: GetProcessTimes charges a whole 15.6 ms tick to whoever is
// running when it strikes. The first call spins for 50 ms to learn how many cycles a ms has.
double processorMs() {
    static const double perMs = [] {
        ULONG64 from = 0, to = 0;
        QueryThreadCycleTime(GetCurrentThread(), &from);
        for (const double end = seconds() + .05; seconds() < end;) {}
        QueryThreadCycleTime(GetCurrentThread(), &to);
        return (to - from) / 50.0;
    }();
    ULONG64 cycles = 0;
    QueryProcessCycleTime(GetCurrentProcess(), &cycles);
    return cycles / perMs;
}
DWORD handles() {
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
}

void limits() {
    Player p;
    p.song("Weight", "Album One", "c86414");
    p.time(10, 200);
    p.status("playing");
    const double without = megabytes();
    Watched w;
    w.record = false;   // the record would hold every cover
    const auto with = [](const std::wstring& title) { return [title](const Track& t) { return t.title == title && t.cover != nullptr; }; };
    check(w.until(with(L"Weight"), 3000), "playing, with a 300 x 300 cover");
    Sleep(1500);
    const double more = megabytes() - without;
    check(more <= 3, "private memory: " + num(more) + " MB more than without (limit 3)");

    w.changes = 0;
    processorMs();
    double cpu = processorMs();
    Sleep(5000);
    cpu = processorMs() - cpu;
    check(cpu < 5 && w.changes == 0, "5 s of playing with nothing changing: " + num(cpu, 1) + " ms of processor time, changed " + std::to_string(w.changes));
    cpu = processorMs();
    for (int i = 0; i < 30; ++i) {   // had they read title and cover again, that would cost far more
        p.time(running(w.now()), 200);
        Sleep(100);
    }
    cpu = processorMs() - cpu;
    check(w.changes == 0 && cpu < 25, "30 reports of where it is anyway: changed " + std::to_string(w.changes) + ", " + num(cpu, 1) + " ms of processor time");

    int n = 0;
    const auto change = [&](int count) {
        for (int i = 0; i < count; ++i, ++n) {
            char colour[8];   // no two the same: a picture seen just before is not believed for 3 s
            snprintf(colour, sizeof colour, "%02x64%02x", 40 + n % 200, 240 - n % 200);
            p.song("Run " + std::to_string(n), "Run " + std::to_string(n), colour);
        }
        w.until(with(L"Run " + std::to_wstring(n - 1)), 5000);
        Sleep(1500);
    };
    change(100);   // the pool's threads and caches are there now
    const double memory = megabytes();
    const DWORD open = handles();
    const double began = seconds();
    change(200);
    check(w.until(with(L"Run 299"), 100), "200 quick changes, " + num(seconds() - began) + " s: ends on the last, with its cover");
    const double grew = megabytes() - memory;
    const int held = static_cast<int>(handles()) - static_cast<int>(open);
    check(grew < 2 && held < 30, "and no leak: " + num(grew) + " MB and " + std::to_string(held) + " handles more");

    p.song("Huge", "Huge Album", "808080:4096x4096");   // takes a good while to read
    w.until([](const Track& t) { return t.title == L"Huge"; }, 5000);
    const bool reading = w.now().title == L"Huge" && !w.now().cover;
    double from = seconds();
    w.spotify.reset();
    const double took = seconds() - from;
    const int after = w.changes;
    p.song("Later", "Album One", "-");
    Sleep(1500);
    check(reading && took < .2 && w.changes == after,
          "destroyed while a cover was being read: back after " + num(took * 1000, 1) + " ms, changed not called again");

    for (int i = 0; i < 20; ++i) Watched{};   // gone before Windows has answered
    Sleep(500);
    Watched again;
    check(again.until([](const Track& t) { return t.title == L"Later"; }, 3000), "20 made and destroyed at once, and the next one works");
}

void store() {
    onlyPlayers = true;
    winrt_activation_handler = activate;
    Watched spotify(L"Spotify.exe");   // the default; no button is ever pressed here
    Player other(kOther);
    other.song("Not this one", "Elsewhere", "-");
    other.status("playing");
    Sleep(800);
    check(spotify.now().music == Music::None, "following Spotify.exe: another app's player is not taken");
    Player shop(kShop);
    shop.song("From the Store", "Shelf", "-");
    shop.status("playing");
    check(spotify.until([](const Track& t) { return t.title == L"From the Store" && t.music == Music::Playing; }, 3000),
          "the Store's Spotify, SpotifyAB.SpotifyMusic_..., is");
    Watched else_;   // follows our made-up app, which is not running here
    Sleep(800);
    check(else_.now().music == Music::None, "and it counts as Spotify only, not as whatever app is followed");
}

// Reads of title and cover that outlast their 5 s. What was wanted meanwhile is read then, with no event from Windows to
// bring it there, and the late end of a read given up on starts nothing. Four players and followers side by side.
void hung() {
    neverSet = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    onlyPlayers = true;
    winrt_activation_handler = activate;
    const auto play = [](Player& p, const char* title) { p.song(title, title, "-"), p.time(10, 200), p.status("playing"); };
    const auto shows = [](const wchar_t* title) { return [title](const Track& t) { return t.music == Music::Playing && t.title == title; }; };
    Player stays, slow(kShop);
    auto closes = std::make_unique<Player>(kOther), leaves = std::make_unique<Player>(kGone);
    play(stays, "Before"), play(slow, "Before"), play(*closes, "Before"), play(*leaves, "Before");
    Watched first, second(kOther), third(kShop), fourth(kGone);
    check(first.until(shows(L"Before"), 3000) && second.until(shows(L"Before"), 3000) && third.until(shows(L"Before"), 3000) &&
          fourth.until(shows(L"Before"), 3000), "four players, each followed");
    Sleep(800);   // past the second look at a session that has just appeared

    const double began = seconds();
    stays.song("Never", "Two", "-");
    closes->song("Never", "Two", "-");
    slow.song("Slow", "Two", "-");
    leaves->song("Never", "Two", "-");
    Sleep(1000);
    slow.song("Slow", "Three", "-");   // another read is wanted while the slow one is under way
    leaves->song("Never", "Three", "-");
    Sleep(1000);
    stays.song("Next", "Three", "1450c8");
    stays.time(0, 180);
    closes.reset();
    leaves.reset();   // for good, with a read still waiting
    Player back(kOther);
    play(back, "Back");

    const bool next = first.until([](const Track& t) { return t.title == L"Next" && t.dur == 180 && has(t, 0x1450c8); }, 4500);
    double took = seconds() - began;
    check(next && took > 4.5 && took < 6, "a read that never ends: the next song all the same, its length and cover, after " + num(took) + " s");
    const bool again = second.until(shows(L"Back"), 1000);
    took = seconds() - began;
    check(again && took > 4.5 && took < 6.5, "the player closed and opened again within those 5 s: playing again after " + num(took) + " s");
    while (seconds() - began < 6) Sleep(10);
    check(slowReads == 2, "a read of 5.5 s: one more at 5 s, and its late end starts no third: " + std::to_string(slowReads) + " reads");
    const double cpu = processorMs();
    Sleep(500);
    const double spent = processorMs() - cpu;
    check(spent < 100, "a player that left with a read waiting: " + num(spent, 1) + " ms of processor time in 0.5 s after its 5 s");
}

// Windows replaces status and timeline inside the session object on a thread of its own, with no lock: a read beside its
// handlers can take a freed object, and the heap dies of it (0xc0000374, seen once in several hundred runs). That is too
// rare to wait for, so the rule that prevents it is what is checked: a player that has spoken is read in its handlers only.
void handlers() {
    onlyPlayers = true;
    winrt_activation_handler = activate;
    Player p;
    p.song("Quiet", "Album One", "-");
    p.time(10, 200);
    p.status("paused");
    Watched w;
    check(w.until([](const Track& t) { return t.title == L"Quiet" && t.music == Music::Paused && t.dur == 200; }, 3000),
          "a player that brings nothing by itself, quiet since before the island: asked, and shown");
    Sleep(800);   // past the second look at a session that has just appeared
    const auto says = [&](int n) { p.status(n & 1 ? "playing" : "paused"), p.time(20 + n, 200); };
    says(0);
    Sleep(200);
    const int inside = readInside, beside = readBeside;
    for (int n = 1; n <= 40; ++n) {
        says(n);
        if (n % 10 == 0) p.song("Title " + std::to_string(n), "Album One", "-");
        w.spotify->seek(n);
        Sleep(20);
    }
    check(w.until([](const Track& t) { return t.title == L"Title 40" && t.music == Music::Paused && std::abs(t.pos - 60) < .5; }, 2000),
          "it talks: status, position and titles all arrive");
    Sleep(300);
    check(readInside > inside && readBeside == beside,
          "read in its handlers only: " + std::to_string(readInside - inside) + " reads there, " + std::to_string(readBeside - beside) + " beside them");
}

struct Group { const char* name; void (*run)(); };
constexpr Group kGroups[] = { { "start", start }, { "position", position }, { "status", status }, { "covers", covers }, { "changes", changes }, { "request", request }, { "hung", hung }, { "colours", colours }, { "controls", controls }, { "modes", modes }, { "seeking", seeking }, { "handlers", handlers }, { "limits", limits }, { "store", store } };

int inOwnProcess(const std::string& arguments) {
    std::wstring command = L"\"" + here(L"spotify_test.exe") + L"\" " + std::wstring(arguments.begin(), arguments.end());
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return 1;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 90000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// ====================================================================== the Spotify that is running: looked at, never touched

// No button is pressed and open() is not called. Of the song only the lengths of its texts are printed.
int owner() {
    winrt::init_apartment();
    std::atomic<int> changes = 0;
    Spotify spotify([] { return seconds(); }, [&] { ++changes; });
    for (const double end = seconds() + 5; spotify.now().music == Music::None && seconds() < end;) Sleep(20);
    if (spotify.now().music == Music::None) return printf("Spotify is not running, or has nothing in it: not verified\n"), 0;
    Sleep(1500);
    const Track t = spotify.now();
    printf("%s; title %zu, artist %zu, album %zu characters; length %s s\n", t.music == Music::Playing ? "playing" : "paused",
           t.title.size(), t.artist.size(), t.album.size(), num(t.dur, 1).c_str());
    if (t.cover)
        printf("cover %d x %d, wave colours %s 4.5:1 on black\n", t.cover->width, t.cover->height,
               contrast(t.cover->waveTop) >= 4.5 && contrast(t.cover->waveFoot) >= 4.5 ? "both at least" : "NOT both");
    else printf("no cover\n");

    // the same session read here, to hold the island's position against
    using namespace winrt::Windows::Media::Control;
    GlobalSystemMediaTransportControlsSession session{ nullptr };
    for (const auto& one : GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get().GetSessions()) {
        const std::wstring id(one.SourceAppUserModelId());
        if (id == L"Spotify.exe" || id.rfind(L"SpotifyAB.SpotifyMusic_", 0) == 0) session = one;
    }
    if (!session) return printf("the session went away\n"), 1;
    const auto windows = [&] {
        const auto line = session.GetTimelineProperties();
        double p = std::chrono::duration<double>(line.Position() - line.StartTime()).count();
        if (session.GetPlaybackInfo().PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
            p += std::chrono::duration<double>(winrt::clock::now() - line.LastUpdatedTime()).count();
        return p;
    };
    changes = 0;
    const Track first = spotify.now();
    const double from = seconds(), ours = running(first), theirs = windows();
    Sleep(10000);
    const Track last = spotify.now();
    const double took = seconds() - from, oursNow = running(last), theirsNow = windows();
    if (first.song != last.song || first.music != last.music) printf("the song or the status changed meanwhile: the times below mean little\n");
    printf("over %s s the island's position moved %s s: %s ms off real speed\n", num(took, 3).c_str(), num(oursNow - ours, 3).c_str(),
           num((oursNow - ours - (last.music == Music::Playing ? took : 0)) * 1000, 0).c_str());
    printf("against Windows' own figures it was %s ms off at the start and %s ms at the end\n", num((ours - theirs) * 1000, 0).c_str(),
           num((oursNow - theirsNow) * 1000, 0).c_str());
    printf("changed was called %d times in those 10 s\n", changes.load());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (!a.empty() && a[0] == "--player") return player();
    if (!a.empty() && a[0] == "--owner") return owner();
    if (a.size() >= 2 && a[0] == "--group") {
        if (a.size() > 2) pictures.assign(a[2].begin(), a[2].end());
        for (const Group& g : kGroups)
            if (a[1] == g.name) g.run();
        return failures ? 1 : 0;
    }
    std::vector<std::string> only = a;
    std::string folder;
    if (const auto at = std::find(only.begin(), only.end(), "--pictures"); at != only.end() && at + 1 != only.end()) {
        folder = " \"" + at[1] + "\"";
        only.erase(at, at + 2);
    }
    const std::wstring self = here(L"spotify_test.exe");
    for (const wchar_t* copy : { kOurs, kOther, kShop, kGone, kModes })
        if (!CopyFileW(self.c_str(), here(copy).c_str(), FALSE)) return printf("could not copy the made-up player\n"), 1;
    const double began = seconds();
    int failed = 0;
    for (const Group& g : kGroups) {
        if (!only.empty() && std::find(only.begin(), only.end(), g.name) == only.end()) continue;
        printf("-- %s\n", g.name);
        fflush(stdout);
        failed += inOwnProcess(std::string("--group ") + g.name + folder) != 0;
    }
    printf("%s in %s s\n", failed ? "FAILED" : "all checks ok", num(seconds() - began, 1).c_str());
    return failed != 0;
}
