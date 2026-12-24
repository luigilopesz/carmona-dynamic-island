// The bench: the island in four fixed states, and what it costs in each. Run it with
// test\build_bench.cmd; bench.ps1 takes the lock, builds, waits to be left alone, closes the owner's island and starts it
// again. Built twice from this one file:
//  - as bench.exe, the driver: a process of its own, so that nothing of it is counted. Copied to BenchPl.exe and run
//    with --player it is the made-up player, and it serves the made-up lyrics on 127.0.0.1.
//  - with BENCH_ISLAND, in place of src\main.cpp: the measured island. Every other source and flag is build.cmd's.
// The states: rest (nothing on), song (slim pill, wave), used (lyrics, card, two sessions, menu, notes, a second song,
// then the song goes on), rest again (all of it over). Each is measured over its second half.
// With BENCH_MORE set the driver does something else: "states" (lyrics, Claude working), "hour" (30 rounds of use, or -Runs rounds, 6 to 70).
#ifndef BENCH_ISLAND
#include <winsock2.h>
#endif
#include <windows.h>
#include <windowsx.h>

namespace {
constexpr wchar_t kTold[] = L"CarmonaIslandBench";   // the class of the measured island's message-only window
constexpr UINT kTell = WM_APP + 7;
// what the driver asks of the island (wParam); lParam: MAKELPARAM(x from the island's left edge, y) or a number
enum class Tell : WPARAM { FirstDrawn, Wakes, Shows, Point, Away, RightClick, Lyrics, Chat, Timer, Meeting, Note, Device, Shot, Quit, Heaps };
}

#ifdef BENCH_ACCOUNT
namespace account { int write(int state); }   // account.cpp
#endif

#ifdef BENCH_ISLAND
// ====================================================================== the measured island
#include "app.h"
#include <cstdlib>

namespace {

App* app = nullptr;
Frame last;
LONGLONG firstDrawn = 0;   // QueryPerformanceCounter at the first frame

LRESULT CALLBACK told(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m != kTell || !app) return DefWindowProcW(h, m, w, l);
    const double now = seconds();
    const float x = last.left + GET_X_LPARAM(l), y = static_cast<float>(GET_Y_LPARAM(l));
    switch (static_cast<Tell>(w)) {
    case Tell::FirstDrawn: return static_cast<LRESULT>(firstDrawn);
    case Tell::Wakes: return static_cast<LRESULT>(static_cast<ULONGLONG>(app->sound ? app->sound->wakes() : 0) << 32 | app->wakes);
    case Tell::Shows:
        return static_cast<int>(last.look) | static_cast<int>(last.front) << 4 | static_cast<int>(last.music) << 8 |
               static_cast<int>(last.lyrics) << 12;
    // the logic is told directly and `pointing` stays off: the real pointer is never read, moved or waited for
    case Tell::Point: app->logic.pointer(x, y, now); break;
    case Tell::Away: app->logic.pointer(0, 380, now); break;
    case Tell::RightClick: app->logic.rightClick(x, y, false, now); break;
    case Tell::Lyrics: app->logic.mode(app->lyrics = l != 0); break;
    case Tell::Chat: app->logic.chat(1, l != 0, now); break;
#if __has_include("signals.h")   // the notes: batch 6 and later
    case Tell::Timer: app->logic.timer(static_cast<double>(l), now); break;
    case Tell::Meeting:
        if (l) app->content.meeting = L"Made-up meeting", app->content.meetingTime = L"10:00 - 10:30", ++app->content.version;
        app->logic.meeting(l ? "bench" : "", now + 60, now + 1860, now);
        break;
    case Tell::Note:   // 1: the charger's, else the headphones'
        if (l == 1) app->content.power.percent = 80, app->content.power.plugged = true;
        else app->content.device = L"Made-up Headphones", app->content.devicePercent = 80;
        ++app->content.version;
        app->logic.notice(l == 1 ? NoteKind::Power : NoteKind::Headphones, l == 1 ? 4 : 5, now);
        break;
    case Tell::Device: app->logic.device((l & 1) != 0, (l & 2) != 0, now); break;
    case Tell::Shot: return static_cast<LRESULT>(app->content.shot);
#else
    case Tell::Shot: return -1;   // no screenshots in this program
#endif
    case Tell::Quit: PostQuitMessage(0); break;
#ifdef BENCH_ACCOUNT
    case Tell::Heaps: return account::write(static_cast<int>(l));
#endif
    default: return 0;
    }
    app->dirty = true;
    return 1;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG { return EXCEPTION_EXECUTE_HANDLER; });
    // in place of claimIsland(): a mutex of the bench's own
    if (!CreateMutexW(nullptr, FALSE, L"Local\\CarmonaIslandBench") || GetLastError() == ERROR_ALREADY_EXISTS) return 3;
    try {
        wchar_t home[MAX_PATH] = L"";
        GetEnvironmentVariableW(L"BENCH_HOME", home, MAX_PATH);
        if (!home[0]) return 2;   // never the owner's folder
        App program(L"BenchPl.exe", std::filesystem::path(home) / L".dynamic-island");
        app = &program;
        program.drawn = [](const Frame& f) {
            if (!firstDrawn) {
                LARGE_INTEGER t;
                QueryPerformanceCounter(&t);
                firstDrawn = t.QuadPart;
            }
            last = f;
        };
        WNDCLASSW wc{};
        wc.lpfnWndProc = told;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kTold;
        RegisterClassW(&wc);
        CreateWindowExW(0, kTold, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
        while (program.turn()) {}
        app = nullptr;
    } catch (...) {
        return 1;
    }
    return 0;
}

#else
// ====================================================================== the driver
#include "player.h"
#include <mmsystem.h>
#include <psapi.h>
#include <shellapi.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace {

namespace fs = std::filesystem;

[[noreturn]] void stop(const std::string& why) { throw std::runtime_error(why); }
int failures = 0;
void expect(bool ok, const char* what) {
    if (ok) return;
    printf("  FAIL the island does not show %s\n", what);
    ++failures;
}
double frequency() {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return static_cast<double>(f.QuadPart);
}
LONGLONG counter() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
double now() { return counter() / frequency(); }

// ---------- left alone ----------
DWORD lastInput() {
    LASTINPUTINFO l{ sizeof l };
    GetLastInputInfo(&l);
    return l.dwTime;
}
bool calm() {   // not locked, nothing in full screen
    QUERY_USER_NOTIFICATION_STATE q{};
    return SUCCEEDED(SHQueryUserNotificationState(&q)) && (q == QUNS_ACCEPTS_NOTIFICATIONS || q == QUNS_QUIET_TIME);
}
int display = -1;   // of the console: 0 off, 1 on, 2 dimmed
LRESULT CALLBACK power(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_POWERBROADCAST && w == PBT_POWERSETTINGCHANGE) display = *reinterpret_cast<const POWERBROADCAST_SETTING*>(l)->Data;
    return DefWindowProcW(h, m, w, l);
}
bool displayOn() {
    constexpr GUID console{ 0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 } };
    WNDCLASSW wc{};
    wc.lpfnWndProc = power;
    wc.lpszClassName = L"BenchPower";
    RegisterClassW(&wc);
    const HWND h = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);   // never shown
    const HPOWERNOTIFY asked = RegisterPowerSettingNotification(h, &console, DEVICE_NOTIFY_WINDOW_HANDLE);
    for (const double until = now() + .5; display < 0 && now() < until; Sleep(10))
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
    if (asked) UnregisterPowerSettingNotification(asked);
    DestroyWindow(h);
    return display == 1;
}

// ---------- the made-up player, a process of its own (madeup::player() ends after 60 s: a state is longer) ----------
int beThePlayer() {
    winrt::init_apartment();
    std::thread([] { Sleep(15 * 60000); ExitProcess(2); }).detach();   // never outlives a stuck bench
    // A noise of 2 of 32767, which nobody hears: so the island's wave has a sound to split, as with Spotify.
    static short noise[48000];
    unsigned r = 1;
    for (short& s : noise) r = r * 1103515245 + 12345, s = static_cast<short>(static_cast<int>(r >> 16 & 0x7fff) % 5 - 2);
    HWAVEOUT speaker = nullptr;
    const WAVEFORMATEX format{ WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    static WAVEHDR block{};
    block.lpData = reinterpret_cast<LPSTR>(noise), block.dwBufferLength = sizeof noise;
    if (waveOutOpen(&speaker, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR &&
        waveOutPrepareHeader(speaker, &block, sizeof block) == MMSYSERR_NOERROR) {
        block.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
        block.dwLoops = 0xffffffff;
        waveOutWrite(speaker, &block, sizeof block);
    }
    namespace media = winrt::Windows::Media;
    media::Playback::MediaPlayer host;
    host.CommandManager().IsEnabled(false);
    const auto smtc = host.SystemMediaTransportControls();
    smtc.IsEnabled(true);
    smtc.IsPlayEnabled(true), smtc.IsPauseEnabled(true), smtc.IsNextEnabled(true), smtc.IsPreviousEnabled(true);
    for (std::string line; std::getline(std::cin, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> a(1);
        for (const char c : line)
            if (c == '|') a.emplace_back();
            else a.back() += c;
        if (a[0] == "song") {   // title, artist, album, album artist, cover
            const auto shown = smtc.DisplayUpdater();
            shown.Type(media::MediaPlaybackType::Music);
            const auto music = shown.MusicProperties();
            music.Title(winrt::to_hstring(a[1])), music.Artist(winrt::to_hstring(a[2]));
            music.AlbumTitle(winrt::to_hstring(a[3])), music.AlbumArtist(winrt::to_hstring(a[4]));
            shown.Thumbnail(madeup::picture(a[5]));
            shown.Update();
        } else if (a[0] == "time") {   // position, length
            const auto span = [](double s) { return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(s)); };
            media::SystemMediaTransportControlsTimelineProperties t;
            t.StartTime(span(0)), t.MinSeekTime(span(0));
            t.EndTime(span(std::stod(a[2]))), t.MaxSeekTime(span(std::stod(a[2])));
            t.Position(span(std::stod(a[1])));
            smtc.UpdateTimelineProperties(t);
        } else if (a[0] == "status") {
            smtc.PlaybackStatus(a[1] == "playing" ? media::MediaPlaybackStatus::Playing : media::MediaPlaybackStatus::Paused);
        } else if (a[0] == "quit") {
            break;
        }
        puts("ok");
        fflush(stdout);
    }
    return 0;
}

// ---------- the lyrics service's stand-in, on the port bench.ps1 writes into the measured lyrics.h ----------
struct Lrclib {   // a title with "Sung" in it has lyrics, any other has none
    SOCKET listener = INVALID_SOCKET;
    std::thread worker;
    Lrclib() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(48917);
        if (bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(listener, 8)) stop("port 48917 is taken");
        worker = std::thread([this] {
            std::string body = "{\"syncedLyrics\":\"";
            for (int s = 0; s < 600; s += 4) {
                char line[64];
                snprintf(line, sizeof line, "[%02d:%02d.00] an invented line number %d\\n", s / 60, s % 60, s / 4);
                body += line;
            }
            body += "\"}";
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                std::string in;
                char buffer[4096];
                for (int k; in.find("\r\n\r\n") == std::string::npos && (k = recv(s, buffer, sizeof buffer, 0)) > 0;) in.append(buffer, k);
                const std::string sent = in.find("Sung") != std::string::npos ? body : "";
                const std::string out = std::string("HTTP/1.1 ") + (sent.empty() ? "404 X" : "200 OK") + "\r\nContent-Length: " +
                                        std::to_string(sent.size()) + "\r\nConnection: close\r\n\r\n" + sent;
                send(s, out.data(), static_cast<int>(out.size()), 0);
                shutdown(s, SD_SEND);
                closesocket(s);
            }
        });
    }
    ~Lrclib() {
        closesocket(listener);
        if (worker.joinable()) worker.join();
        WSACleanup();
    }
};

// ---------- the measured island ----------
HANDLE jobWith(DWORD flags, SIZE_T limit) {
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{};
    l.BasicLimitInformation.LimitFlags = flags;
    l.JobMemoryLimit = limit;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l)) stop("no job object");
    return job;
}

struct Island {
    HANDLE process = nullptr;
    HANDLE job = jobWith(JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE, 0);   // it and whatever it starts: all of that is counted
    HWND told = nullptr;
    double firstPicture = 0;   // ms from the start of the process

    Island(const fs::path& exe, const fs::path& home) {
        SetEnvironmentVariableW(L"BENCH_HOME", home.c_str());
        std::wstring command = L"\"" + exe.wstring() + L"\"";
        STARTUPINFOW si{ sizeof si };
        PROCESS_INFORMATION pi{};
        const LONGLONG started = counter();
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
            stop("the island does not start");
        process = pi.hProcess;
        const bool held = AssignProcessToJobObject(job, process) != 0;
        if (held) ResumeThread(pi.hThread);
        else TerminateProcess(process, 1);
        CloseHandle(pi.hThread);
        if (!held) stop("the island cannot be put in its job");
        const double until = now() + 20;
        const auto patience = [&] {
            if (now() > until || WaitForSingleObject(process, 5) == WAIT_OBJECT_0) stop("the island drew nothing within 20 s, or ended");
        };
        while (!told) {
            patience();
            for (HWND h = nullptr; (h = FindWindowExW(HWND_MESSAGE, h, kTold, nullptr)) != nullptr;) {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (pid == pi.dwProcessId) told = h;
            }
        }
        LONGLONG drawn = 0;
        while (!(drawn = tell(Tell::FirstDrawn))) patience();
        firstPicture = (drawn - started) * 1000 / frequency();
    }
    Island(const Island&) = delete;
    ~Island() {
        if (told) PostMessageW(told, kTell, static_cast<WPARAM>(Tell::Quit), 0);
        DWORD code = 1;
        if (WaitForSingleObject(process, 5000) != WAIT_OBJECT_0 || !GetExitCodeProcess(process, &code) || code)
            printf("  FAIL the island did not end as it should\n"), ++failures;
        CloseHandle(job);   // what is left of it goes now
        CloseHandle(process);
    }
    LONGLONG tell(Tell what, LPARAM l = 0) const {
        DWORD_PTR r = 0;
        if (!SendMessageTimeoutW(told, kTell, static_cast<WPARAM>(what), l, SMTO_ABORTIFHUNG, 10000, &r)) stop("the island does not answer");
        return static_cast<LONGLONG>(r);
    }
    std::vector<DWORD> pids() const {
        struct { JOBOBJECT_BASIC_PROCESS_ID_LIST list; ULONG_PTR more[31]; } l{};
        if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, &l, sizeof l, nullptr)) stop("the job's processes cannot be listed");
        std::vector<DWORD> out;
        for (DWORD i = 0; i < l.list.NumberOfProcessIdsInList; ++i) out.push_back(static_cast<DWORD>(l.list.ProcessIdList[i]));
        return out;
    }
};

// ---------- what Windows says of every process (NtQuerySystemInformation 5), for any user ----------
struct Thread {
    LARGE_INTEGER kernel, user, created;
    ULONG waited;
    void* start;
    HANDLE process, id;
    LONG priority, basePriority;
    ULONG switches, state, reason;
};
struct Proc {
    ULONG next, threads;
    LARGE_INTEGER privateWorkingSet;
    ULONG hardFaults, threadsHigh;
    ULONGLONG cycles;
    LARGE_INTEGER created, user, kernel;
    USHORT nameBytes, nameRoom;
    const wchar_t* name;
    LONG basePriority;
    HANDLE id, parent;
    ULONG handles, session;
    ULONG_PTR key;
    SIZE_T peakVirtual, virtualSize;
    ULONG faults;
    SIZE_T peakWorkingSet, workingSet, peakPaged, paged, peakNonPaged, nonPaged, pagefile, peakPagefile, privateBytes;
    LARGE_INTEGER io[6];
};
static_assert(sizeof(Proc) == 256 && sizeof(Thread) == 80);

std::vector<BYTE> snapshot() {
    using Query = LONG(NTAPI*)(ULONG, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
    std::vector<BYTE> out(1 << 20);
    ULONG need = 0;
    LONG status;
    while ((status = query(5, out.data(), static_cast<ULONG>(out.size()), &need)) == static_cast<LONG>(0xC0000004)) out.resize(need + (1 << 16));
    if (status < 0) stop("Windows does not list the processes");
    return out;
}
template <class F> void each(const std::vector<BYTE>& all, F f) {
    for (const BYTE* at = all.data();;) {
        const auto* p = reinterpret_cast<const Proc*>(at);
        f(*p, reinterpret_cast<const Thread*>(p + 1));
        if (!p->next) return;
        at += p->next;
    }
}
bool named(const Proc& p, const wchar_t* name) { return p.name && !_wcsnicmp(p.name, name, p.nameBytes / 2) && wcslen(name) == p.nameBytes / 2u; }
double dwmBytes(const std::vector<BYTE>& all) {   // of this session's compositor: what it holds for the island is in there
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    double out = 0;
    each(all, [&](const Proc& p, const Thread*) { if (p.session == session && named(p, L"dwm.exe")) out += static_cast<double>(p.privateBytes); });
    return out;
}

// ---------- the numbers ----------
enum Number { PrivateBytes, PrivateWs, PeakBytes, Threads, Handles, Gdi, User, Modules, Processes, CpuMs, Mcycles, LoopWakes,
              Switches, SoundWakes, Dwm, FreeBytes, Compilers, Numbers };
struct Row { const char* id; const char* label; double unit; int places; };
constexpr double MB = 1048576;
constexpr Row kRows[Numbers] = {
    { "private_bytes", "private bytes, MB", MB, 2 },
    { "private_working_set", "private working set, MB", MB, 2 },
    { "peak_private_bytes", "peak private bytes so far, MB", MB, 2 },
    { "threads", "threads", 1, 0 },
    { "handles", "handles", 1, 0 },
    { "gdi_objects", "GDI objects", 1, 0 },
    { "user_objects", "USER objects", 1, 0 },
    { "modules", "loaded modules", 1, 0 },
    { "processes", "processes (it and what it started)", 1, 0 },
    { "cpu_ms_per_s", "processor, ms per second", 1, 2 },
    { "mcycles_per_s", "processor, million cycles per second", 1, 2 },
    { "loop_wakes_per_s", "wakes of the loop per second", 1, 2 },
    { "context_switches_per_s", "context switches per second", 1, 1 },
    { "sound_wakes_per_s", "wakes of the sound thread per second", 1, 2 },
    { "dwm_private_change", "dwm.exe private bytes, change, MB", MB, 2 },
    { "free_physical", "(the PC's free memory, MB)", MB, 0 },
    { "compilers", "(compilers running)", 1, 0 },
};
using Values = std::array<double, Numbers>;
constexpr const char* kStates[4] = { "rest", "song", "used", "rest again" };
struct Run { std::array<Values, 4> state{}; double firstPicture = 0; };

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return (v[(v.size() - 1) / 2] + v[v.size() / 2]) / 2;
}

DWORD inputAtStart = 0;
void wait(double length, const Island& island) {
    const double until = now() + length;
    do {
        Sleep(static_cast<DWORD>(std::clamp((until - now()) * 1000, 0.0, 200.0)));
        if (lastInput() != inputAtStart) stop("somebody is using the PC");
        if (!calm()) stop("something is in full screen, or the PC is locked");
        if (WaitForSingleObject(island.process, 0) == WAIT_OBJECT_0) stop("the island ended");
    } while (now() < until);
}

// what only adds up: read at both ends of a window
struct Counters { double at = 0, cpu = 0, cycles = 0, loop = 0, sound = 0; std::map<HANDLE, ULONG> switches; };
Counters counters(const Island& island) {
    Counters c;
    const auto wakes = static_cast<ULONGLONG>(island.tell(Tell::Wakes));
    c.loop = static_cast<double>(wakes & 0xffffffff), c.sound = static_cast<double>(wakes >> 32);
    c.at = now();
    const std::vector<DWORD> pids = island.pids();
    for (const DWORD pid : pids) {
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        FILETIME born, ended, kernel{}, user{};
        ULONG64 cycles = 0;
        if (!h || !GetProcessTimes(h, &born, &ended, &kernel, &user) || !QueryProcessCycleTime(h, &cycles)) stop("a process cannot be read");
        CloseHandle(h);
        const auto ms = [](const FILETIME& t) { return (static_cast<ULONGLONG>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e4; };
        c.cpu += ms(kernel) + ms(user);
        c.cycles += static_cast<double>(cycles);
    }
    each(snapshot(), [&](const Proc& p, const Thread* t) {
        if (std::count(pids.begin(), pids.end(), static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p.id))))
            for (ULONG i = 0; i < p.threads; ++i) c.switches[t[i].id] = t[i].switches;
    });
    return c;
}

// what is held at this moment
Values held(const Island& island, double dwmBefore) {
    Values v{};
    const std::vector<BYTE> all = snapshot();
    const std::vector<DWORD> pids = island.pids();
    for (const DWORD pid : pids) {
        const HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        PROCESS_MEMORY_COUNTERS_EX2 m{};
        m.cb = sizeof m;
        DWORD handles = 0, modules = 0;
        HMODULE list[1024];
        if (!h || !GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m) || !GetProcessHandleCount(h, &handles) ||
            !EnumProcessModules(h, list, sizeof list, &modules) || !m.PrivateWorkingSetSize)
            stop("a process cannot be read");
        v[PrivateBytes] += static_cast<double>(m.PrivateUsage);
        v[PrivateWs] += static_cast<double>(m.PrivateWorkingSetSize);
        v[PeakBytes] += static_cast<double>(m.PeakPagefileUsage);
        v[Handles] += handles;
        v[Gdi] += GetGuiResources(h, GR_GDIOBJECTS);
        v[User] += GetGuiResources(h, GR_USEROBJECTS);
        v[Modules] += modules / sizeof(HMODULE);
        v[Processes] += 1;
        CloseHandle(h);
    }
    each(all, [&](const Proc& p, const Thread*) {
        if (std::count(pids.begin(), pids.end(), static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p.id)))) v[Threads] += p.threads;
        if (named(p, L"cl.exe") || named(p, L"link.exe")) v[Compilers] += 1;
    });
    v[Dwm] = dwmBytes(all) - dwmBefore;
    MEMORYSTATUSEX free{ sizeof free };
    GlobalMemoryStatusEx(&free);
    v[FreeBytes] = static_cast<double>(free.ullAvailPhys);
    return v;
}

// The state the island is in, for `length` seconds: the second half is measured. What is held: the median of 5 looks.
Values measure(const Island& island, double length, double dwmBefore) {
    wait(length / 2, island);
    const Counters a = counters(island);
    std::vector<Values> looks;
    for (int i = 0; i < 5; ++i) {
        wait(length / 10, island);
        looks.push_back(held(island, dwmBefore));
    }
    const Counters b = counters(island);
    Values v{};
    for (int n = 0; n < Numbers; ++n) {
        std::vector<double> of;
        for (const Values& l : looks) of.push_back(l[n]);
        v[n] = median(of);
    }
    const double took = b.at - a.at;
    v[CpuMs] = (b.cpu - a.cpu) / took;
    v[Mcycles] = (b.cycles - a.cycles) / took / 1e6;
    v[LoopWakes] = std::max(0.0, b.loop - a.loop - 1) / took;   // one is for the first question
    v[SoundWakes] = (b.sound - a.sound) / took;
    double switches = 0;
    for (const auto& [id, n] : b.switches) {
        const auto was = a.switches.find(id);
        switches += n - (was == a.switches.end() ? 0 : was->second);
    }
    v[Switches] = switches / took;
    return v;
}

// ---------- what the states are made of ----------
struct Shows { int look, front, music; bool lyrics; };   // as frame.h numbers them
enum { Strip, Slim, Large };
enum { None, Music, Claude, Menu };
Shows shows(const Island& i) {
    const int v = static_cast<int>(i.tell(Tell::Shows));
    return { v & 15, v >> 4 & 15, v >> 8 & 15, (v >> 12 & 1) != 0 };
}

// as the add-on writes them, with this program as theirs
void session(const fs::path& folder, const char* id, const char* status, const std::string& more = "") {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    const long long at = ((static_cast<long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) - 116444736000000000) / 10000;
    std::ofstream(folder / (std::string(id) + ".json"), std::ios::binary)
        << "{\"v\":1,\"session\":\"" << id << "\",\"project\":\"bench-project-" << id << "\",\"entry\":\"cli\",\"pid\":" << GetCurrentProcessId()
        << ",\"status\":\"" << status << "\",\"since\":" << at << ",\"at\":" << at << ",\"limits\":{\"at\":" << at
        << ",\"hours\":42,\"week\":17,\"hoursEnd\":" << at + 3600000 << ",\"weekEnd\":" << at + 86400000 << "}" << more << "}";
}

void screenshot(const fs::path& to) {   // of a screen's size
    constexpr UINT w = 1920, h = 1080;
    std::vector<uint32_t> px(w * h);
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x) px[y * w + x] = 0xff000080 | x * 255 / w << 16 | y * 255 / h << 8;
    const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
    winrt::com_ptr<IWICStream> stream;
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    winrt::check_hresult(wic->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(to.c_str(), GENERIC_WRITE));
    winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->SetSize(w, h));
    winrt::check_hresult(frame->SetPixelFormat(&format));
    winrt::check_hresult(frame->WritePixels(h, w * 4, w * h * 4, reinterpret_cast<BYTE*>(px.data())));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}

// Lyrics, the card, two sessions, the menu, each note once and a second cover. It ends with the song playing.
void use(const Island& island, madeup::Player& player, const fs::path& data) {
    const auto tell = [&](Tell what, LPARAM l = 0) { island.tell(what, l); };
    const auto pause = [&](double s) { wait(s, island); };
    const auto open = [&] { tell(Tell::Point, MAKELPARAM(20, 29)), pause(2); };   // the mouse comes to rest on the cover or logo
    const auto away = [&] { tell(Tell::Away), pause(2); };
    const fs::path sessions = data / L"claude";

    player.time(0, 600);
    player.song("A Sung Song", "Album Two", "darkblue");
    pause(4);   // the lyrics are asked for after a second
    tell(Tell::Lyrics, 1);
    pause(3);
    expect(shows(island).lyrics, "the lyrics");
    open();
    expect(shows(island).look == Large && shows(island).front == Music, "the player's card");
    away();
    tell(Tell::Lyrics, 0);

    session(sessions, "one", "busy");
    session(sessions, "two", "busy");
    pause(2);
    session(sessions, "one", "waiting", ",\"ask\":\"May the bench run its made-up command once more?\"");
    pause(3);
    expect(shows(island).front == Claude, "Claude's question");
    open();
    expect(shows(island).look == Large && shows(island).front == Claude, "Claude's card");
    away();
    session(sessions, "one", "idle", ",\"finished\":true,\"answer\":\"A made-up answer. It has a few lines to show, as a real one has.\"");
    pause(3);
    session(sessions, "one", "busy");
    pause(2);

    tell(Tell::RightClick, MAKELPARAM(20, 29));
    pause(2);
    expect(shows(island).front == Menu, "the menu");
    tell(Tell::RightClick, MAKELPARAM(30, 36));
    pause(2);
    expect(shows(island).front != Menu, "the menu closed");
    away();

    // each note once; a program from before the notes leaves what it is told of them alone
    tell(Tell::Timer, 300), pause(2), tell(Tell::Timer, 0), pause(1);
    tell(Tell::Meeting, 1), pause(2), tell(Tell::Meeting, 0), pause(1);
    tell(Tell::Note, 1), pause(5);
    tell(Tell::Note, 2), pause(6);
    tell(Tell::Chat, 1), pause(3), tell(Tell::Chat, 0), pause(1);
    tell(Tell::Device, 1), pause(1), tell(Tell::Device, 2), pause(1), tell(Tell::Device, 0);
    if (island.tell(Tell::Shot) >= 0) {
        const fs::path shot = data / L"shots" / L"bench.png";
        screenshot(shot);
        pause(3);
        expect(island.tell(Tell::Shot) > 0, "the screenshot");
        fs::remove(shot);   // gone: it waits no longer
        pause(1);
    }

    player.time(0, 600);
    player.song("Another Sung Song", "Album Three", "pastel");
    pause(4);
}

Run oneRun(const fs::path& exe, const fs::path& work, int number, double length) {
    const fs::path home = work / (L"home-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(number));
    const fs::path data = home / L".dynamic-island", sessions = data / L"claude";
    fs::create_directories(sessions);
    fs::create_directories(data / L"shots");
    std::ofstream(data / L"spotify-client-id.txt") << "0123456789abcdef0123456789abcdef";   // the "+" is there, and never asks
    Run run;
    {
        const double dwm = dwmBytes(snapshot());
        const Island island(exe, home);
        run.firstPicture = island.firstPicture;
        const auto state = [&](int n) {
            run.state[n] = measure(island, length, dwm);
            const Values& v = run.state[n];
            printf("  run %d, %-10s private %.2f MB, working set %.2f MB, %.2f Mcycles/s, %.0f switches/s\n", number, kStates[n],
                   v[PrivateBytes] / MB, v[PrivateWs] / MB, v[Mcycles], v[Switches]);
            island.tell(Tell::Heaps, n);   // the account build writes its account here; any other answers nothing
        };

        state(0);
        expect(shows(island).look == Strip && shows(island).front == None, "the line alone");

        auto player = std::make_unique<madeup::Player>(L"BenchPl.exe");
        player->time(0, 600);
        player->song("A Plain Song", "Album One", "two");
        player->status("playing");
        state(1);
        Shows s = shows(island);
        expect(s.look == Slim && s.front == Music && s.music == 2 && !s.lyrics, "the slim pill with the wave");
        expect(run.state[1][SoundWakes] > 5, "a wave from the player's sound (no sound device?)");

        use(island, *player, data);
        state(2);
        s = shows(island);
        expect(s.look == Slim && s.front == Music && s.music == 2, "the song going on");

        for (const char* id : { "one", "two" }) fs::remove(sessions / (std::string(id) + ".json"));
        player.reset();
        island.tell(Tell::Away);
        state(3);
        expect(shows(island).look == Strip && shows(island).front == None, "the line alone again");
    }
    std::error_code ignored;
    fs::remove_all(home, ignored);
    return run;
}

// ---------- BENCH_MORE=states: two states the four do not have and that are used a lot, each in an island of its own ----------
constexpr const char* kMore[2] = { "lyrics", "claude working" };
Run moreRun(const fs::path& exe, const fs::path& work, double length) {
    Run run;
    for (int n = 0; n < 2; ++n) {
        const fs::path home = work / (L"home-more-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(n));
        const fs::path data = home / L".dynamic-island";
        fs::create_directories(data / L"claude");
        {
            const double dwm = dwmBytes(snapshot());
            const Island island(exe, home);
            if (!n) run.firstPicture = island.firstPicture;
            wait(5, island);
            std::unique_ptr<madeup::Player> player;
            if (!n) {
                player = std::make_unique<madeup::Player>(L"BenchPl.exe");
                player->time(0, 600);
                player->song("A Sung Song", "Album Two", "darkblue");
                player->status("playing");
                wait(4, island);
                island.tell(Tell::Lyrics, 1);
            } else {
                session(data / L"claude", "one", "busy");
            }
            wait(3, island);
            const Shows s = shows(island);
            expect(s.look == Slim && (n ? s.front == Claude : s.front == Music && s.lyrics), n ? "Claude at work" : "the lyric line");
            run.state[n] = measure(island, length, dwm);
            printf("  %-15s private %.2f MB, working set %.2f MB\n", kMore[n], run.state[n][PrivateBytes] / MB, run.state[n][PrivateWs] / MB);
        }
        std::error_code ignored;
        fs::remove_all(home, ignored);
    }
    return run;
}

// ---------- BENCH_MORE=hour: an hour of use in fast motion, then 60 s of quiet:
// does it come back to the figure of "song", does anything grow ----------
void hour(const fs::path& exe, const fs::path& work, double length, int rounds) {
    const fs::path home = work / (L"home-hour-" + std::to_wstring(GetCurrentProcessId())), data = home / L".dynamic-island";
    const fs::path sessions = data / L"claude";
    fs::create_directories(sessions);
    fs::create_directories(data / L"shots");
    std::ofstream(data / L"spotify-client-id.txt") << "0123456789abcdef0123456789abcdef";
    {
        const double dwm = dwmBytes(snapshot());
        const Island island(exe, home);
        const auto row = [](const std::string& what, const Values& v) {
            printf("hour,%s,%.2f,%.2f,%.0f,%.0f,%.0f,%.0f\n", what.c_str(), v[PrivateBytes] / MB, v[PrivateWs] / MB, v[Threads],
                   v[Handles], v[Gdi], v[User]);
        };
        const auto tell = [&](Tell what, LPARAM l = 0) { island.tell(what, l); };
        const auto pause = [&](double s) { wait(s, island); };
        puts("hour,when,private MB,working set MB,threads,handles,GDI,USER");
        wait(5, island);
        madeup::Player player(L"BenchPl.exe");
        const auto plain = [&] {
            player.time(0, 600);
            player.song("A Plain Song", "Album One", "two");
            player.status("playing");
        };
        plain();
        row("song", measure(island, length, dwm));
        tell(Tell::Heaps, 1);   // an account build writes who holds what, before and after; any other answers nothing
        use(island, player, data);
        row("used", held(island, dwm));
        constexpr const char* kCovers[6] = { "darkblue", "pastel", "grey", "redspot", "white", "two" };
        int cards = 0, asks = 0;
        tell(Tell::Lyrics, 1);
        for (int r = 1; r <= rounds; ++r) {
            const std::string number = std::to_string(r);
            player.time(0, 600);
            player.song(((r % 3 ? "Sung Song " : "Plain Song ") + number).c_str(), ("Album " + number).c_str(), kCovers[r % 6]);
            pause(2);
            tell(Tell::Point, MAKELPARAM(20, 29)), pause(2);
            cards += shows(island).look == Large;
            tell(Tell::Away), pause(1);
            session(sessions, "one", "waiting", ",\"ask\":\"May the bench run its made-up command once more?\"");
            pause(1.5);
            asks += shows(island).front == Claude;
            session(sessions, "one", "idle", ",\"finished\":true,\"answer\":\"A made-up answer of the bench.\"");
            pause(1);
            session(sessions, "one", "busy");
            tell(Tell::Chat, 1), pause(1), tell(Tell::Chat, 0);
            tell(Tell::Timer, 300), pause(1), tell(Tell::Timer, 0);
            row("round " + number, held(island, dwm));
        }
        printf("in %d rounds the card was open %d times and Claude's question was in front %d times\n", rounds, cards, asks);
        tell(Tell::Lyrics, 0);
        for (const char* id : { "one", "two" }) fs::remove(sessions / (std::string(id) + ".json"));
        plain();
        row("quiet", measure(island, 60, dwm));
        tell(Tell::Heaps, 3);
        const Shows s = shows(island);
        expect(s.look == Slim && s.front == Music && !s.lyrics, "the song alone again");
    }
    std::error_code ignored;
    fs::remove_all(home, ignored);
}

// ---------- the table ----------
void report(const std::vector<Run>& runs, const fs::path& shipped, const std::string& variant, const std::string& commit, const fs::path& csv,
            const char* const* names, int states) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char date[32];
    snprintf(date, sizeof date, "%04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    const bool fresh = !fs::exists(csv);
    fs::create_directories(csv.parent_path());
    std::ofstream out(csv, std::ios::binary | std::ios::app);
    if (fresh) out << "date,commit,variant,state,metric,median,min,max,runs\r\n";
    const auto line = [&](const char* state, const char* metric, const std::vector<double>& v) {
        char text[256];
        snprintf(text, sizeof text, "%s,%s,%s,%s,%s,%.10g,%.10g,%.10g,%zu\r\n", date, commit.c_str(), variant.c_str(), state, metric, median(v),
                 *std::min_element(v.begin(), v.end()), *std::max_element(v.begin(), v.end()), v.size());
        out << text;
    };
    const auto spread = [](const std::vector<double>& v) { return *std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()); };

    const double size = static_cast<double>(fs::file_size(shipped));
    std::vector<double> first;
    for (const Run& r : runs) first.push_back(r.firstPicture);
    line("file", "bytes", { size });
    line("start", "first_picture_ms", first);
    printf("\n%s at %s, %s: %.0f bytes, %zu runs; each cell is the median (max - min)\n", variant.c_str(), commit.c_str(),
           shipped.filename().string().c_str(), size, runs.size());
    printf("time from start to the first picture: %.0f (%.0f) ms\n\n%-38s", median(first), spread(first), "");
    for (int s = 0; s < states; ++s) printf("%18s", names[s]);
    printf("\n");
    for (int n = 0; n < Numbers; ++n) {
        printf("%-38s", kRows[n].label);
        for (int s = 0; s < states; ++s) {
            std::vector<double> v;
            for (const Run& r : runs) v.push_back(r.state[s][n]);
            line(names[s], kRows[n].id, v);
            char cell[48];
            snprintf(cell, sizeof cell, "%.*f (%.*f)", kRows[n].places, median(v) / kRows[n].unit, kRows[n].places, spread(v) / kRows[n].unit);
            printf("%18s", cell);
        }
        printf("\n");
    }
    printf("\nappended to %ls\n", csv.c_str());
}

int bench(const fs::path& exe, const fs::path& shipped, const std::string& variant, const std::string& commit, const fs::path& csv,
          int count, double length) {
    // the whole bench in one job: 500 MB at most, and nothing of it outlives this program
    if (!AssignProcessToJobObject(jobWith(JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY, 500 << 20), GetCurrentProcess()))
        stop("the bench cannot be put in its job");
    if (OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\CarmonaIsland")) stop("an island is running: start the bench with test\\build_bench.cmd");
    if (!calm()) stop("something is in full screen, or the PC is locked");
    if (!displayOn()) stop("the display is off: nothing would be composed");
    POINT p{};
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    if (GetCursorPos(&p) && std::abs(p.x - middle) < 400 && p.y < 500) stop("the mouse lies where the island opens");
    inputAtStart = lastInput();
    winrt::init_apartment();
    const fs::path work = exe.parent_path();
    fs::copy_file(madeup::here(L"bench.exe"), madeup::here(L"BenchPl.exe"), fs::copy_options::overwrite_existing);
    const Lrclib service;

    // once, not counted: Windows looks a new program file through at its first start
    {
        const fs::path home = work / L"home-warm";
        fs::create_directories(home);
        {
            const Island island(exe, home);
            wait(3, island);
        }
        std::error_code ignored;
        fs::remove_all(home, ignored);
    }
    wchar_t more[8] = L"";
    GetEnvironmentVariableW(L"BENCH_MORE", more, 8);
    if (!wcscmp(more, L"hour")) {
        hour(exe, work, length, count > 5 ? std::min(count, 70) : 30);   // the made-up player ends itself after 15 min
        return failures ? 1 : 0;
    }
    const bool two = !wcscmp(more, L"states");
    const char* const* names = two ? kMore : kStates;
    const int states = two ? 2 : 4;
    std::vector<Run> runs;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf_s(name, L"runs-%02d%02d-%02d%02d%02d.csv", t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::ofstream raw(work / name);
    raw << "run,state,metric,value\n";
    for (int i = 1; i <= count; ++i) {
        runs.push_back(two ? moreRun(exe, work, length) : oneRun(exe, work, i, length));
        raw << i << ",start,first_picture_ms," << runs.back().firstPicture << "\n";
        for (int s = 0; s < states; ++s)
            for (int n = 0; n < Numbers; ++n) raw << i << "," << names[s] << "," << kRows[n].id << "," << std::to_string(runs.back().state[s][n]) << "\n";
        raw.flush();
        printf("run %d of %d done, first picture after %.0f ms\n", i, count, runs.back().firstPicture);
    }
    if (failures) {
        printf("FAILED: %d state(s) were not what they should be: nothing is added to numbers.csv\n", failures);
        return 1;
    }
    report(runs, shipped, variant, commit, csv, names, states);
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--player")) return beThePlayer();
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 8) {
        puts("bench.exe <bench_island.exe> <island.exe for the size> <variant> <commit> <numbers.csv> <runs> <seconds a state>\n"
             "Run it through test\\build_bench.cmd, which closes the owner's island first.");
        return 2;
    }
    try {
        return bench(fs::absolute(argv[1]), fs::absolute(argv[2]), winrt::to_string(argv[3]), winrt::to_string(argv[4]), fs::absolute(argv[5]),
                     std::max(1, _wtoi(argv[6])), std::max(10, _wtoi(argv[7])));
    } catch (const std::exception& e) {
        printf("BENCH STOPPED: %s\n", e.what());
    } catch (const winrt::hresult_error& e) {
        printf("BENCH STOPPED: %ls\n", e.message().c_str());
    }
    return 1;
}
#endif
