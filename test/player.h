// A made-up player: the test's own program, copied under another name (so that it has an app id of its own) and run with
// --player. spotify_test and live_test use it. It plays no sound. While it exists Windows may send it the media keys, so
// each lives for seconds.
#pragma once
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.Streams.h>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowsapp.lib")

namespace madeup {

namespace media = winrt::Windows::Media;
namespace imaging = winrt::Windows::Graphics::Imaging;
namespace streams = winrt::Windows::Storage::Streams;

const wchar_t* const kOurs = L"island_madeup.exe";      // the player's name, unless a test gives its own

std::wstring here(const wchar_t* file) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring s = path;
    return s.substr(0, s.rfind(L'\\') + 1) + file;
}

// ====================================================================== the made-up player (a process of its own)

// BGRA with straight alpha. A plain "rrggbb" is 300 x 300 with the half transparent top row and left column of Spotify's.
std::vector<uint8_t> drawing(const std::string& spec, uint32_t& w, uint32_t& h) {
    w = h = 300;
    bool edge = true;
    uint32_t flat = 0;
    if (spec.size() > 7 && spec[6] == ':') {            // "rrggbb:64x48": that size, no edge
        sscanf_s(spec.c_str() + 7, "%ux%u", &w, &h);
        edge = false;
    }
    if (isxdigit(static_cast<unsigned char>(spec[0])) && spec.size() >= 6) flat = strtoul(spec.substr(0, 6).c_str(), nullptr, 16);
    std::vector<uint8_t> out(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t c = flat;
            const int dx = static_cast<int>(x) - 200, dy = static_cast<int>(y) - 100, spot = dx * dx + dy * dy;
            if (spec == "darkblue") c = spot < 70 * 70 ? 0x1b2f7a : (0x05 + y / 30) << 16 | (0x0a + y / 20) << 8 | (0x1e + y / 4);
            if (spec == "redspot") c = spot < 24 * 24 ? 0xc81414 : 0x070707;
            if (spec == "pastel") c = spot < 80 * 80 ? 0xcfe8ff : 0xffd1dc;
            if (spec == "grey") {
                const uint32_t v = 40 + (x + y) / 4 + (spot < 60 * 60 ? 50 : 0), n = (x * 7 + y * 13) % 5;   // a little noise
                c = (v + n) << 16 | v << 8 | (v + 4 - n);
            }
            if (spec == "white") c = spot > 60 * 60 && spot < 64 * 64 ? 0x000000 : 0xffffff;
            if (spec == "two") c = x < 170 ? 0xff8a00 : 0x0050ff;
            uint8_t* p = &out[(size_t(y) * w + x) * 4];
            p[0] = uint8_t(c), p[1] = uint8_t(c >> 8), p[2] = uint8_t(c >> 16);
            p[3] = edge && (x == 0 || y == 0) ? 128 : 255;
        }
    return out;
}

streams::RandomAccessStreamReference picture(const std::string& spec) {
    uint32_t w = 0, h = 0;
    const std::vector<uint8_t> pixels = drawing(spec, w, h);
    streams::InMemoryRandomAccessStream stream;
    const auto encoder = imaging::BitmapEncoder::CreateAsync(imaging::BitmapEncoder::PngEncoderId(), stream).get();
    encoder.SetPixelData(imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Straight, w, h, 96, 96, pixels);
    encoder.FlushAsync().get();
    return streams::RandomAccessStreamReference::CreateFromStream(stream);
}

// Takes one command a line, answers each with "ok", and says "button X" when one of its buttons is pressed. Ends with
// its input, so it cannot outlive the test. Shuffle and repeat are asked of it only after "takes|shuffle|repeat".
int player() {
    winrt::init_apartment();
    std::thread([] { Sleep(60000); ExitProcess(2); }).detach();
    media::Playback::MediaPlayer host;
    host.CommandManager().IsEnabled(false);
    const auto smtc = host.SystemMediaTransportControls();
    smtc.IsEnabled(true);
    smtc.IsPlayEnabled(true), smtc.IsPauseEnabled(true), smtc.IsNextEnabled(true), smtc.IsPreviousEnabled(true);
    std::mutex out;
    const auto say = [&](const std::string& s) {
        std::lock_guard lock(out);
        printf("%s\n", s.c_str());
        fflush(stdout);
    };
    smtc.ButtonPressed([&](auto&&, media::SystemMediaTransportControlsButtonPressedEventArgs const& args) {
        using B = media::SystemMediaTransportControlsButton;
        const B b = args.Button();
        say(std::string("button ") + (b == B::Play ? "play" : b == B::Pause ? "pause" : b == B::Next ? "next" : b == B::Previous ? "previous" : "other"));
    });
    for (std::string line; std::getline(std::cin, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> a(1);
        for (char c : line)
            if (c == '|') a.emplace_back();
            else a.back() += c;
        if (a[0] == "song") {                             // title, artist, album, album artist, cover
            const auto shown = smtc.DisplayUpdater();
            shown.Type(media::MediaPlaybackType::Music);
            const auto music = shown.MusicProperties();
            music.Title(winrt::to_hstring(a[1])), music.Artist(winrt::to_hstring(a[2]));
            music.AlbumTitle(winrt::to_hstring(a[3])), music.AlbumArtist(winrt::to_hstring(a[4]));
            if (a[5] == "-") shown.Thumbnail(nullptr);
            else if (a[5] != "keep") shown.Thumbnail(picture(a[5]));
            shown.Update();
        } else if (a[0] == "time") {                      // position, length, where the timeline starts
            const auto span = [](double s) { return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(s)); };
            media::SystemMediaTransportControlsTimelineProperties t;
            const double from = a.size() > 3 ? std::stod(a[3]) : 0;
            t.StartTime(span(from)), t.MinSeekTime(span(from));
            t.EndTime(span(from + std::stod(a[2]))), t.MaxSeekTime(span(from + std::stod(a[2])));
            t.Position(span(from + std::stod(a[1])));
            smtc.UpdateTimelineProperties(t);
        } else if (a[0] == "status") {
            using S = media::MediaPlaybackStatus;
            smtc.PlaybackStatus(a[1] == "playing" ? S::Playing : a[1] == "paused" ? S::Paused : a[1] == "stopped" ? S::Stopped
                                : a[1] == "changing" ? S::Changing : S::Closed);
        } else if (a[0] == "shuffle") {                   // on, off: what it says it is doing
            smtc.ShuffleEnabled(a[1] == "on");
        } else if (a[0] == "repeat") {                    // off, all, one
            using R = media::MediaPlaybackAutoRepeatMode;
            smtc.AutoRepeatMode(a[1] == "all" ? R::List : a[1] == "one" ? R::Track : R::None);
        } else if (a[0] == "takes") {                     // from now on it can be asked to change that one
            if (a[1] == "seek")
                smtc.PlaybackPositionChangeRequested([&](auto&&, media::PlaybackPositionChangeRequestedEventArgs const& args) {
                    say("button seek " + std::to_string(std::chrono::duration<double>(args.RequestedPlaybackPosition()).count()));
                });
            else if (a[1] == "shuffle")
                smtc.ShuffleEnabledChangeRequested([&](auto&&, media::ShuffleEnabledChangeRequestedEventArgs const& args) {
                    say(std::string("button shuffle ") + (args.RequestedShuffleEnabled() ? "on" : "off"));
                });
            else
                smtc.AutoRepeatModeChangeRequested([&](auto&&, media::AutoRepeatModeChangeRequestedEventArgs const& args) {
                    using R = media::MediaPlaybackAutoRepeatMode;
                    const R r = args.RequestedAutoRepeatMode();
                    say(std::string("button repeat ") + (r == R::List ? "all" : r == R::Track ? "one" : "off"));
                });
        } else if (a[0] == "quit") {
            break;
        }
        say("ok");
    }
    return 0;
}

// ====================================================================== the test's side of a player

struct Player {
    HANDLE process = nullptr, to = nullptr, from = nullptr;
    std::vector<std::string> pressed;

    explicit Player(const wchar_t* exe = kOurs) {
        SECURITY_ATTRIBUTES inherit{ sizeof inherit, nullptr, TRUE };
        HANDLE in = nullptr, out = nullptr;
        CreatePipe(&in, &to, &inherit, 0);
        CreatePipe(&from, &out, &inherit, 1 << 16);
        SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{ sizeof si };
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in, si.hStdOutput = out, si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        std::wstring command = L"\"" + here(exe) + L"\" --player";
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
            printf("FAIL could not start the made-up player (%lu)\n", GetLastError());
            ExitProcess(1);
        }
        CloseHandle(pi.hThread);
        CloseHandle(in), CloseHandle(out);
        process = pi.hProcess;
        say("ping");   // up and listening, however long the virus scanner took over a new exe
    }
    Player(const Player&) = delete;
    ~Player() {
        say("quit");
        if (WaitForSingleObject(process, 3000) != WAIT_OBJECT_0) TerminateProcess(process, 1);
        CloseHandle(to), CloseHandle(from), CloseHandle(process);
    }
    void kill() {   // only ever a player this test started
        TerminateProcess(process, 1);
        WaitForSingleObject(process, 3000);
    }
    void say(const std::string& command) {
        const std::string line = command + "\n";
        DWORD n = 0;
        if (!WriteFile(to, line.data(), static_cast<DWORD>(line.size()), &n, nullptr) || command == "quit") return;
        std::string answer;
        for (char c; ReadFile(from, &c, 1, &n, nullptr) && n == 1;) {
            if (c == '\r') continue;
            if (c != '\n') { answer += c; continue; }
            if (answer == "ok") return;
            if (answer.rfind("button ", 0) == 0) pressed.push_back(answer.substr(7));
            answer.clear();
        }
    }
    void song(const std::string& title, const std::string& album, const std::string& cover, const std::string& artist = "Made Up",
              const std::string& albumArtist = "Made Up") {
        say("song|" + title + "|" + artist + "|" + album + "|" + albumArtist + "|" + cover);
    }
    void time(double pos, double dur, double start = 0) { say("time|" + std::to_string(pos) + "|" + std::to_string(dur) + "|" + std::to_string(start)); }
    void status(const char* s) { say(std::string("status|") + s); }
};

}  // namespace madeup
