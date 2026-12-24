#include "spotify.h"
#include <windows.h>
#include <combaseapi.h>
#include <shcore.h>
#include <shellapi.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <tuple>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "shell32.lib")

namespace {

using namespace winrt::Windows::Media::Control;
using winrt::Windows::Foundation::AsyncStatus;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using Source = GlobalSystemMediaTransportControlsSession;   // "Session" is frame.h's name for a Claude one
using Status = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
using Mode = winrt::Windows::Media::MediaPlaybackAutoRepeatMode;   // its Track is our One, its List our All

using steady = std::chrono::steady_clock;   // for our own waiting; the clock given to us only dates positions
using namespace std::chrono_literals;
constexpr auto never = steady::time_point::max();

double secs(winrt::Windows::Foundation::TimeSpan t) { return std::chrono::duration<double>(t).count(); }

// The position as Windows has it, and when the player took it.
struct Report {
    winrt::Windows::Foundation::TimeSpan position{}, length{};
    winrt::Windows::Foundation::DateTime stamp{};
    bool operator==(const Report&) const = default;
};

// Status, buttons and timeline, as a session had them when it was asked.
struct Heard {
    Status status{};
    bool canShuffle = false, canLoop = false, canSeek = false, shuffle = false;
    Repeat loop = Repeat::Off;
    winrt::Windows::Foundation::TimeSpan start{};   // where the player's timeline starts
    Report report;
};

// Windows keeps both inside the session object and replaces them there at every update from the player, on a thread of its
// own and with no lock: a Get... beside that takes hold of a freed object, and the heap dies of it (0xc0000374). The
// updates of one session object run one after another, their handlers with them. So this is called in a handler of that
// object's, and from anywhere else only when the object has had nothing to say for a while (follow).
std::optional<Heard> listen(const Source& session) {
    const auto info = session.GetPlaybackInfo();
    const auto line = session.GetTimelineProperties();
    if (!info || !line) return {};
    const auto can = info.Controls();
    const auto shuffling = info.IsShuffleActive();   // both are absent for a player that has not said
    const auto repeating = info.AutoRepeatMode();
    const Mode mode = repeating ? repeating.Value() : Mode::None;
    return Heard{ info.PlaybackStatus(),
                  can && can.IsShuffleEnabled(), can && can.IsRepeatEnabled(), can && can.IsPlaybackPositionEnabled(),
                  shuffling && shuffling.Value(),
                  mode == Mode::List ? Repeat::All : mode == Mode::Track ? Repeat::One : Repeat::Off,
                  line.StartTime(),
                  { line.Position() - line.StartTime(), line.EndTime() - line.StartTime(), line.LastUpdatedTime() } };
}

struct Rgb {
    double r = 0, g = 0, b = 0;   // 0..255
};

double luminance(Rgb c) {   // as WCAG has it: black is 0, and (l + .05) / .05 is the contrast to black
    const auto lin = [](double v) { v /= 255; return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * lin(c.r) + .7152 * lin(c.g) + .0722 * lin(c.b);
}

Rgb mix(Rgb a, Rgb b, double t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }

constexpr Rgb kWhite{ 255, 255, 255 };

// The bars are 2 to 3 px wide on black, so dark and dull colours are lifted to 4.5 : 1 or more: brightness first, which
// keeps the hue, then white for as long as that is not enough (a pure blue).
Rgb lifted(Rgb c) {
    if (const double high = std::max({ c.r, c.g, c.b }); high > 0 && high < 210) c = { c.r * 210 / high, c.g * 210 / high, c.b * 210 / high };
    while (luminance(c) < .18) c = mix(c, kWhite, .05);
    return c;
}

// The two most telling colours of the cover, the lighter one on top. Telling: much of it, and strong.
void waveColours(Cover& cover) {
    constexpr int kHues = 24;   // of 15 degrees
    struct Bin { double weight = 0, r = 0, g = 0, b = 0; } bins[kHues];
    int sampled = 0, coloured = 0;
    const int step = std::max(1, std::max(cover.width, cover.height) / 96);
    for (int y = 0; y < cover.height; y += step)
        for (int x = 0; x < cover.width; x += step) {
            const uint32_t p = cover.pixels[size_t(y) * cover.width + x];
            const double a = p >> 24;
            if (a < 128) continue;
            const Rgb c{ (p >> 16 & 255) * 255 / a, (p >> 8 & 255) * 255 / a, (p & 255) * 255 / a };
            ++sampled;
            const double high = std::max({ c.r, c.g, c.b }), chroma = high - std::min({ c.r, c.g, c.b });
            if (chroma < 24 || high < 48) continue;   // grey, or as good as black
            double hue = high == c.r ? (c.g - c.b) / chroma : high == c.g ? (c.b - c.r) / chroma + 2 : (c.r - c.g) / chroma + 4;
            Bin& bin = bins[static_cast<int>((hue < 0 ? hue + 6 : hue) * (kHues / 6)) % kHues];
            const double weight = chroma * chroma;
            bin.weight += weight, bin.r += c.r * weight, bin.g += c.g * weight, bin.b += c.b * weight;
            ++coloured;
        }

    const auto around = [&](int i) {   // a hue with its two neighbours
        Bin all;
        for (int k = kHues - 1; k <= kHues + 1; ++k) {
            const Bin& one = bins[(i + k) % kHues];
            all.weight += one.weight, all.r += one.r, all.g += one.g, all.b += one.b;
        }
        return all;
    };
    // without colour, or next to none: greys, never a hue made up from noise
    Rgb top{ 214, 214, 214 }, foot{ 140, 140, 140 };
    if (coloured * 200 > sampled) {
        int first = 0, second = -1;
        for (int i = 1; i < kHues; ++i)
            if (around(i).weight > around(first).weight) first = i;
        double most = around(first).weight * .05;   // less than this beside the first is not a second colour
        for (int i = 0; i < kHues; ++i)
            if (const int apart = std::abs(i - first); std::min(apart, kHues - apart) >= 3 && around(i).weight > most) second = i, most = around(i).weight;
        const auto colour = [&](int i) {
            const Bin b = around(i);
            return lifted({ b.r / b.weight, b.g / b.weight, b.b / b.weight });
        };
        foot = colour(first);
        top = second < 0 ? mix(foot, kWhite, .5) : colour(second);
    }
    if (luminance(top) < luminance(foot)) std::swap(top, foot);
    const auto packed = [](Rgb c) { return static_cast<uint32_t>(std::lround(c.r)) << 16 | static_cast<uint32_t>(std::lround(c.g)) << 8 | static_cast<uint32_t>(std::lround(c.b)); };
    cover.waveTop = packed(top), cover.waveFoot = packed(foot);
}

// The picture in the cover's stream, or null. Spotify covers come as 300 x 300 with a top row and a left column that are
// half transparent: those are cut off. Another program made these bytes, so their size is not taken on trust.
std::shared_ptr<const Cover> pictureIn(IStream* stream) {
    const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    winrt::com_ptr<IWICFormatConverter> bgra;
    winrt::check_hresult(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()));
    winrt::check_hresult(decoder->GetFrame(0, frame.put()));
    UINT w = 0, h = 0;
    winrt::check_hresult(frame->GetSize(&w, &h));
    if (!w || !h || w > 8192 || h > 8192) return nullptr;
    winrt::com_ptr<IWICBitmapSource> source = frame;
    if (const UINT side = std::max(w, h); side > 600) {   // shown at 200 px at most
        w = std::max(1u, w * 300 / side), h = std::max(1u, h * 300 / side);
        winrt::com_ptr<IWICBitmapScaler> smaller;
        winrt::check_hresult(wic->CreateBitmapScaler(smaller.put()));
        winrt::check_hresult(smaller->Initialize(source.get(), w, h, WICBitmapInterpolationModeFant));
        source = smaller;
    }
    winrt::check_hresult(wic->CreateFormatConverter(bgra.put()));
    winrt::check_hresult(bgra->Initialize(source.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    auto c = std::make_shared<Cover>();
    c->pixels.resize(size_t(w) * h);
    winrt::check_hresult(bgra->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(c->pixels.data())));

    const auto alpha = [&](UINT x, UINT y) { return c->pixels[size_t(y) * w + x] >> 24; };
    UINT top = h > 1, left = w > 1;
    for (UINT x = 0; x < w; ++x) top &= alpha(x, 0) < 255;
    for (UINT y = 0; y < h; ++y) left &= alpha(0, y) < 255;
    c->width = w - left, c->height = h - top;
    for (int y = 0; y < c->height; ++y)   // moved up in place: a row is never written before it is read
        std::memmove(&c->pixels[size_t(y) * c->width], &c->pixels[size_t(y + top) * w + left], size_t(c->width) * 4);
    c->pixels.resize(size_t(c->width) * c->height);
    waveColours(*c);
    return c;
}

auto visible(const Track& t) {
    return std::tie(t.music, t.title, t.artist, t.album, t.pos, t.at, t.dur, t.song, t.cover, t.shuffle, t.canShuffle, t.canLoop, t.loop, t.canSeek);
}

}  // namespace

// One worker thread owns everything below but the first block. Windows' events and answers, which come on threads of
// its pool, only put a job in the inbox.
struct Spotify::Impl : std::enable_shared_from_this<Impl> {
    using Job = std::function<void(Impl&)>;

    std::mutex m;                       // guards inbox, stop and shown
    std::condition_variable wake;
    std::vector<Job> inbox;
    bool stop = false;
    Track shown;

    std::function<double()> clock;
    std::function<void()> changed;
    std::wstring app;
    std::thread worker;

    winrt::Windows::Foundation::IAsyncOperation<Manager> asking{ nullptr };
    steady::time_point askAt = never;   // ask Windows for its manager, again, then
    Manager manager{ nullptr };
    Manager::SessionsChanged_revoker sessionsChanged;
    Source session{ nullptr };
    Source::MediaPropertiesChanged_revoker mediaChanged;
    Source::PlaybackInfoChanged_revoker playbackChanged;
    Source::TimelinePropertiesChanged_revoker timelineChanged;

    // What the session has said. All of it goes when the session goes.
    struct State {
        Music music = Music::None;
        std::wstring title, artist, album, albumArtist;
        double pos = 0, at = 0, dur = 0;
        std::optional<Report> seen;                  // none: even a report of zeros is news
        std::optional<Heard> heard;                  // the last brought by the session's handlers, or asked for
        steady::time_point quietAt = never;          // a session just taken is asked then, if it has brought nothing
        std::shared_ptr<const Cover> cover, before;  // before: the last picture believed, to know it when it lingers
        steady::time_point doubtUntil{};             // until then a picture equal to `before` is the previous song's, still there
        steady::time_point coverAt = never;          // when to look at such a picture once more
        steady::time_point holdUntil = never;        // a length that does not fit the title is taken then
        bool shuffle = false, canShuffle = false, canLoop = false, canSeek = false;
        Repeat loop = Repeat::Off;
    } s;
    unsigned song = 0, reading = 0, fetched = 0;   // reading: how often title and cover were wanted; fetched: at the last read made
    unsigned taken = 0;                            // session objects taken hold of
    steady::time_point busyUntil{};   // one read at a time, unless one takes until then

    // from any thread
    static void post(const std::weak_ptr<Impl>& weak, Job job) {
        const auto d = weak.lock();
        if (!d) return;
        std::lock_guard lock(d->m);
        if (d->stop) return;
        d->inbox.push_back(std::move(job));
        d->wake.notify_one();
    }

    // a job that loses its session half way (it can go at any moment) is dropped; the next event brings the rest
    template <class F> void attempt(F f) {
        try { f(); } catch (const winrt::hresult_error&) {}
    }

    void run() {
        CO_MTA_USAGE_COOKIE mta{};
        CoIncrementMTAUsage(&mta);   // never given back: C++/WinRT keeps factories, and they die with the last apartment
        attempt([this] { ask(); });
        for (;;) {
            std::vector<Job> jobs;
            {
                std::unique_lock lock(m);
                const auto due = std::min({ askAt, s.holdUntil, s.coverAt, s.quietAt, readAt() });
                const auto woken = [this] { return stop || !inbox.empty(); };
                if (due == never) wake.wait(lock, woken);
                else wake.wait_until(lock, due, woken);
                if (stop) break;
                jobs.swap(inbox);
            }
            for (const Job& job : jobs) attempt([&] { job(*this); });
            timers();
            publish();
        }
        sessionsChanged.revoke(), mediaChanged.revoke(), playbackChanged.revoke(), timelineChanged.revoke();
        if (asking) asking.Cancel();
        asking = nullptr, session = nullptr, manager = nullptr;
    }

    void timers() {
        const auto t = steady::now();
        if (t >= askAt) attempt([this] { ask(); });
        if (t >= s.quietAt) {
            s.quietAt = never;
            attempt([this] { if (const auto heard = listen(session)) take(*heard); });
        }
        if (t >= s.holdUntil) {
            attempt([this] { refresh(); });
            if (s.holdUntil <= t) s.holdUntil = never;   // whatever Windows answered: not again
        }
        if (t >= s.coverAt) {
            s.coverAt = never;
            attempt([this] { read(); });
        }
        if (t >= readAt()) attempt([this] { read(); });
    }

    // Windows may never answer, or fail: then it is asked again after 5 s.
    void ask() {
        askAt = steady::now() + 5s;
        if (asking) asking.Cancel();
        asking = Manager::RequestAsync();
        asking.Completed([weak = weak_from_this()](const auto& op, AsyncStatus status) {
            if (status == AsyncStatus::Completed) post(weak, [op](Impl& d) { d.answered(op.GetResults()); });
        });
    }

    void answered(const Manager& found) {
        const bool first = !manager;
        askAt = never;
        manager = found;
        sessionsChanged = manager.SessionsChanged(winrt::auto_revoke, [weak = weak_from_this()](const auto&, const auto&) {
            post(weak, [](Impl& d) { if (d.follow()) d.lookAgain(); });
        });
        if (follow() && first) lookAgain();
    }

    // A session that has only just appeared can keep the playback state and position it had when first looked at, with
    // no event to correct them (seen about 1 time in 60). A new manager a moment later shows them as they are.
    void lookAgain() { askAt = steady::now() + 500ms; }

    // Never the "current" session: that is whichever player spoke last.
    bool ours(std::wstring_view id) const {
        return id == app || (app == L"Spotify.exe" && id.starts_with(L"SpotifyAB.SpotifyMusic_"));   // the Store's Spotify
    }

    // True if it has taken hold of a session object it did not have (Windows hands out a new one at every change of its list).
    bool follow() {
        Source found{ nullptr };
        for (const Source& one : manager.GetSessions())
            if (ours(one.SourceAppUserModelId())) {
                found = one;
                break;
            }
        if (found == session) return false;
        session = found;
        ++taken;   // what the object before still has on its way here is dropped
        if (!session) {
            s = {};
            return false;
        }
        const std::weak_ptr<Impl> weak = weak_from_this();
        mediaChanged = session.MediaPropertiesChanged(winrt::auto_revoke, [weak](const auto&, const auto&) { post(weak, [](Impl& d) { d.read(); }); });
        // Read on Windows' thread, inside the handler (listen): the worker only gets what was found there.
        const auto told = [weak, of = taken](const Source& from, const auto&) {
            if (const auto heard = listen(from)) post(weak, [of, heard = *heard](Impl& d) { if (of == d.taken) d.take(heard); });
        };
        playbackChanged = session.PlaybackInfoChanged(winrt::auto_revoke, told);
        timelineChanged = session.TimelinePropertiesChanged(winrt::auto_revoke, told);
        // A quiet player, a paused one, brings nothing by itself: it is asked after a moment without a word. One that is talking,
        // as one that has just appeared may be, is so never asked beside its own updates.
        s.quietAt = steady::now() + 100ms;
        read();
        return true;
    }

    void take(const Heard& heard) {
        s.heard = heard;
        s.quietAt = never;
        refresh();
    }

    // Status and position: cheap, and brought at every playback and timeline event. Title and cover are not.
    void refresh() {
        if (!s.heard) return;
        const Status status = s.heard->status;
        const Music to = status == Status::Playing ? Music::Playing
                       : status == Status::Paused ? Music::Paused
                       : status == Status::Changing ? s.music   // as before
                       : Music::None;   // stopped, closed, and opened: what Windows reports for a player that says closed
        if (to != s.music) {   // Spotify may report no position at play or pause: go on from where it is running
            const double t = clock();
            s.pos = running(t), s.at = t;
            s.music = to;
        }
        s.canShuffle = s.heard->canShuffle, s.canLoop = s.heard->canLoop, s.canSeek = s.heard->canSeek;
        s.shuffle = s.heard->shuffle, s.loop = s.heard->loop;
        report(s.heard->report);
    }

    double running(double t) const {
        const double p = s.pos + (s.music == Music::Playing ? t - s.at : 0);
        return s.dur > 0 ? std::min(p, s.dur) : p;
    }

    void report(const Report& r) {
        if (r == s.seen) {   // nothing new, and our own running position is the better one
            s.holdUntil = never;
            return;
        }
        const double length = secs(r.length);
        // A new song's length and position come before its title: a length that does not fit the title waits for it.
        if (s.dur > 0 && length != s.dur && !s.title.empty()) {
            if (s.holdUntil == never) s.holdUntil = steady::now() + 1s;
            if (steady::now() < s.holdUntil) return;
        }
        s.holdUntil = never;
        s.seen = r;
        double p = secs(r.position);
        if (s.music == Music::Playing) {   // a position is from when it was taken
            const double age = secs(winrt::clock::now() - r.stamp);
            if (age > 0 && age < 86400) p += age;   // otherwise the time is missing or nonsense (1601, the future): "now"
        }
        p = std::max(p, 0.0);
        if (length > 0) p = std::min(p, length);
        const double t = clock();
        if (length == s.dur && std::abs(p - running(t)) <= .25) return;
        s.pos = p, s.at = t, s.dur = length;
    }

    // One read at a time: a burst of events would otherwise pile reads up in Windows' thread pool, which then keeps
    // its threads. What was wanted meanwhile is read when this one ends, or when its time is up.
    void read() {
        ++reading;
        if (!session || steady::now() < busyUntil) return;
        busyUntil = steady::now() + 5s;
        fetch(weak_from_this(), session, fetched = reading);
    }

    // When a read that is waiting for another one is made, if that one has not ended by then.
    steady::time_point readAt() const { return session && reading != fetched ? busyUntil : never; }

    void done(unsigned serial) {
        if (serial != fetched) return;   // given up on, and another made since: that one's end counts
        busyUntil = {};
        if (serial != reading) read();
    }

    // On the pool's threads: Windows may take its time over these, and the worker must not wait.
    static winrt::fire_and_forget fetch(std::weak_ptr<Impl> weak, Source session, unsigned serial) {
        struct Ended {
            const std::weak_ptr<Impl>& weak;
            unsigned serial;
            ~Ended() { post(weak, [serial = serial](Impl& d) { d.done(serial); }); }
        } const ended{ weak, serial };
        try {
            co_await winrt::resume_background();
            const auto p = co_await session.TryGetMediaPropertiesAsync();
            if (!p) co_return;
            post(weak, [serial, title = std::wstring(p.Title()), artist = std::wstring(p.Artist()), album = std::wstring(p.AlbumTitle()),
                        albumArtist = std::wstring(p.AlbumArtist())](Impl& d) { d.named(serial, title, artist, album, albumArtist); });

            const auto picture = p.Thumbnail();
            if (!picture) co_return;
            const auto data = co_await picture.OpenReadAsync();
            winrt::com_ptr<IStream> stream;
            winrt::check_hresult(CreateStreamOverRandomAccessStream(winrt::get_unknown(data), IID_PPV_ARGS(stream.put())));
            if (auto cover = pictureIn(stream.get())) post(weak, [serial, cover](Impl& d) { d.pictured(serial, cover); });
        } catch (...) {}   // whatever a picture does (a huge one runs out of memory), it only stays unread
    }

    void named(unsigned serial, const std::wstring& title, const std::wstring& artist, const std::wstring& album, const std::wstring& albumArtist) {
        if (serial != reading || (title.empty() && artist.empty())) return;   // nothing said: between two songs
        if (title == s.title && artist == s.artist && album == s.album) return;
        if (album.empty() || album != s.album || albumArtist != s.albumArtist) s.cover = nullptr;   // same album, same cover
        s.doubtUntil = s.cover ? steady::time_point{} : steady::now() + 3s;
        s.coverAt = never;
        s.title = title, s.artist = artist, s.album = album, s.albumArtist = albumArtist;
        ++song;
        s.holdUntil = steady::now();   // what the timeline says now belongs to this title: no waiting
        refresh();
    }

    void pictured(unsigned serial, std::shared_ptr<const Cover> c) {
        if (serial != reading) return;
        if (!s.before || s.before->pixels != c->pixels) {
            s.before = std::move(c);
        } else if (steady::now() < s.doubtUntil) {   // Windows may still have the previous song's picture
            s.coverAt = s.doubtUntil;
            return;
        }
        s.cover = s.before;
        s.doubtUntil = {};
        s.coverAt = never;
    }

    void publish() {
        Track t;
        if (session && s.music != Music::None && !(s.title.empty() && s.artist.empty()))
            t = { s.music, s.title, s.artist, s.album, s.pos, s.at, s.dur, song, s.cover, s.shuffle, s.canShuffle, s.canLoop, s.loop, s.canSeek };
        {
            std::lock_guard lock(m);
            if (visible(t) == visible(shown)) return;
            shown = std::move(t);
        }
        changed();
    }
};

Spotify::Spotify(std::function<double()> clock, std::function<void()> changed, std::wstring app) : d(std::make_shared<Impl>()) {
    d->clock = std::move(clock);
    d->changed = std::move(changed);
    d->app = std::move(app);
    d->worker = std::thread([p = d.get()] { p->run(); });
}

Spotify::~Spotify() {
    {
        std::lock_guard lock(d->m);
        d->stop = true;
    }
    d->wake.notify_one();
    d->worker.join();
}

Track Spotify::now() const {
    std::lock_guard lock(d->m);
    return d->shown;
}

// The Try... calls say true even when nothing happens, so their answers are not waited for: what the island shows
// follows Spotify's events only.
void Spotify::toggle() {
    Impl::post(d, [](Impl& i) { if (i.session) i.session.TryTogglePlayPauseAsync(); });
}

void Spotify::next() {
    Impl::post(d, [](Impl& i) { if (i.session) i.session.TrySkipNextAsync(); });
}

void Spotify::previous() {
    Impl::post(d, [](Impl& i) { if (i.session) i.session.TrySkipPreviousAsync(); });
}

void Spotify::shuffle(bool on) {
    Impl::post(d, [on](Impl& i) { if (i.session) i.session.TryChangeShuffleActiveAsync(on); });
}

void Spotify::loop(Repeat to) {
    const Mode mode = to == Repeat::All ? Mode::List : to == Repeat::One ? Mode::Track : Mode::None;
    Impl::post(d, [mode](Impl& i) { if (i.session) i.session.TryChangeAutoRepeatModeAsync(mode); });
}

// Windows counts in units of 100 ns, from where the player's timeline starts.
void Spotify::seek(double seconds) {
    Impl::post(d, [seconds](Impl& i) {
        if (!i.s.heard) return;   // none without a session
        const auto along = std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(seconds));
        i.session.TryChangePlaybackPositionAsync((i.s.heard->start + along).count());
    });
}

void Spotify::open() {
    std::thread([] {   // the shell may take its time
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW start{ sizeof start };
        start.fMask = SEE_MASK_NOASYNC;   // this thread ends right after
        start.lpFile = L"spotify:";
        start.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&start);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}
