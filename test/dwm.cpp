// What Windows' screen process, dwm.exe, holds because of the island, step by step. A driver in
// the bench's place, with the bench's island, player, lock and rules:
//   test\build_bench.cmd -Driver dwm.cpp -Name <variant> [-Exe <bench_island.exe>] -Runs 1 -Seconds 12
// Every 100 ms: dwm.exe's private bytes, private working set and graphics memory (the "GPU Process Memory" counters, no
// administrator needed), and the island's own beside them. A step's value is the median of its last second. A variant
// whose name starts with "control" runs the same times with the made-up player and no island. -Seconds 60 adds the long
// tail: 60 s after the end and 30 s after the island is gone.
#define wmain bench_wmain
#include "bench.cpp"
#undef wmain
#include <pdh.h>
#include <pdhmsg.h>
#include <dwmapi.h>
#include <atomic>
#include <functional>
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {

enum Col { DwmPrivate, DwmWs, DwmGpu, DwmShared, OwnPrivate, OwnGpu, Cols };
constexpr const char* kCols[Cols] = { "dwm_private", "dwm_private_ws", "dwm_gpu_committed", "dwm_gpu_shared", "island_private",
                                      "island_gpu_committed" };
struct Sample { double at; std::array<double, Cols> v; };

struct Sampler {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER committed = nullptr, shared = nullptr;
    std::atomic<DWORD> own{ 0 };
    std::atomic<bool> on{ true };
    std::vector<Sample> got;   // the thread's until it has ended
    // once a second: which windows came and went (program and class, never a title): what else moves dwm
    std::vector<std::pair<double, std::string>> windows;
    std::vector<std::string> seen;
    std::thread thread;

    Sampler() {
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS ||
            PdhAddEnglishCounterW(query, L"\\GPU Process Memory(*)\\Total Committed", 0, &committed) != ERROR_SUCCESS ||
            PdhAddEnglishCounterW(query, L"\\GPU Process Memory(*)\\Shared Usage", 0, &shared) != ERROR_SUCCESS)
            stop("the graphics memory counters cannot be read");
        thread = std::thread([this] {
            for (double next = now(); on; next += .1) {
                one();
                Sleep(static_cast<DWORD>(std::clamp((next + .1 - now()) * 1000, 0.0, 100.0)));
            }
        });
    }
    ~Sampler() { end(); PdhCloseQuery(query); }
    void end() {
        on = false;
        if (thread.joinable()) thread.join();
    }
    void add(PDH_HCOUNTER counter, DWORD dwm, double* ofDwm, double* ofOwn) {
        DWORD bytes = 0, n = 0;
        PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &n, nullptr);
        std::vector<BYTE> room(bytes);
        const auto items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(room.data());
        if (!bytes || PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &n, items) != ERROR_SUCCESS) return;
        for (DWORD i = 0; i < n; ++i) {
            unsigned pid = 0;
            if (swscanf_s(items[i].szName, L"pid_%u_", &pid) != 1) continue;
            if (pid == dwm && ofDwm) *ofDwm += static_cast<double>(items[i].FmtValue.largeValue);
            if (pid == own && ofOwn) *ofOwn += static_cast<double>(items[i].FmtValue.largeValue);
        }
    }
    void one() {
        DWORD session = 0, dwm = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        Sample s{ now(), {} };
        each(snapshot(), [&](const Proc& p, const Thread*) {
            const auto pid = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p.id));
            if (p.session == session && named(p, L"dwm.exe"))
                dwm = pid, s.v[DwmPrivate] = static_cast<double>(p.privateBytes), s.v[DwmWs] = static_cast<double>(p.privateWorkingSet.QuadPart);
            if (pid && pid == own) s.v[OwnPrivate] = static_cast<double>(p.privateBytes);
        });
        PdhCollectQueryData(query);
        add(committed, dwm, &s.v[DwmGpu], &s.v[OwnGpu]);
        add(shared, dwm, &s.v[DwmShared], nullptr);
        got.push_back(s);
        if (got.size() % 10 == 1) look(s.at);
    }
    void look(double at) {
        std::vector<std::string> now_;
        EnumWindows([](HWND h, LPARAM out) -> BOOL {
            DWORD cloaked = 0, pid = 0, n = MAX_PATH;
            RECT r{};
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            if (!IsWindowVisible(h) || cloaked || !GetWindowRect(h, &r) || r.right - r.left < 2 || r.bottom - r.top < 2) return TRUE;
            wchar_t cls[80] = L"", path[MAX_PATH] = L"?";
            GetClassNameW(h, cls, 80);
            GetWindowThreadProcessId(h, &pid);
            if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))
                QueryFullProcessImageNameW(p, 0, path, &n), CloseHandle(p);
            reinterpret_cast<std::vector<std::string>*>(out)->push_back(winrt::to_string(
                fs::path(path).filename().wstring() + L":" + cls + L" " + std::to_wstring(r.right - r.left) + L"x" + std::to_wstring(r.bottom - r.top)));
            return TRUE;
        }, reinterpret_cast<LPARAM>(&now_));
        std::sort(now_.begin(), now_.end());
        const auto key = [](const std::string& w) { return w.substr(0, w.rfind(' ')); };   // a size alone changes nothing
        const auto note = [&](const std::vector<std::string>& a, const std::vector<std::string>& b, const char* sign) {
            for (const std::string& w : a)
                if (std::none_of(b.begin(), b.end(), [&](const std::string& x) { return key(x) == key(w); })) windows.emplace_back(at, sign + w);
        };
        if (!seen.empty()) note(now_, seen, "+ "), note(seen, now_, "- ");
        seen = std::move(now_);
    }
};

struct Timeline {
    std::vector<std::pair<double, std::string>> marks;
    void step(const char* name, double length, const std::function<void()>& act = {}) {
        marks.emplace_back(now(), name);
        if (act) act();
        for (const double until = now() + length; now() < until;) {
            Sleep(50);
            if (lastInput() != inputAtStart) stop("somebody is using the PC");
            if (!calm()) stop("something is in full screen, or the PC is locked");
        }
    }
};

// DWM_BRIEF=1: the large things only, to try one switch after another
void walk(Timeline& t, Sampler& sampler, const fs::path& exe, const fs::path& home, bool control, bool tail) {
    const bool brief = GetEnvironmentVariableW(L"DWM_BRIEF", nullptr, 0) != 0;
    const fs::path data = home / L".dynamic-island", sessions = data / L"claude";
    std::unique_ptr<Island> island;
    std::unique_ptr<madeup::Player> player;
    const auto tell = [&](Tell what, LPARAM l = 0) { if (island) island->tell(what, l); };
    const auto open = [&] { tell(Tell::Point, MAKELPARAM(20, 29)); };
    const auto away = [&] { tell(Tell::Away); };
    const auto song = [&](const char* title, const char* album, const char* cover) {
        player->time(0, 600);
        player->song(title, album, cover);
    };

    if (brief) {
        t.step("before the island", 4);
        t.step("line", 4, [&] {
            if (control) return;
            island = std::make_unique<Island>(exe, home);
            sampler.own = GetProcessId(island->process);
        });
        t.step("song slim", 7, [&] {
            player = std::make_unique<madeup::Player>(L"BenchPl.exe");
            song("A Sung Song", "Album Two", "darkblue");
            player->status("playing");
        });
        t.step("large player", 3, open);
        t.step("slim again", 2, away);
        t.step("lyrics slim", 3, [&] { tell(Tell::Lyrics, 1); });
        t.step("lyrics large", 3, open);
        t.step("lyrics slim again", 2, away);
        t.step("card", 3, [&] { session(sessions, "one", "waiting", ",\"ask\":\"May the bench run its made-up command?\""); });
        t.step("card opened", 3, open);
        t.step("card closed", 2, away);
        t.step("menu", 3, [&] { session(sessions, "one", "busy"), tell(Tell::RightClick, MAKELPARAM(20, 29)); });
        t.step("menu closed", 2, [&] { tell(Tell::RightClick, MAKELPARAM(30, 36)), away(); });
        t.step("song goes on", 14);
        t.step("island gone", 7, [&] { fs::remove(sessions / "one.json"), player.reset(), island.reset(); });
        return;
    }
    t.step("before the island", 6);
    t.step("line", 6, [&] {
        if (control) return;
        island = std::make_unique<Island>(exe, home);
        sampler.own = GetProcessId(island->process);
    });
    t.step("song slim", 8, [&] {
        player = std::make_unique<madeup::Player>(L"BenchPl.exe");
        song("A Plain Song", "Album One", "two");
        player->status("playing");
    });
    t.step("large player", 4, open);
    t.step("slim again", 4, away);
    t.step("sung song", 4, [&] { song("A Sung Song", "Album Two", "darkblue"); });
    t.step("lyrics slim", 5, [&] { tell(Tell::Lyrics, 1); });
    t.step("lyrics large", 4, open);
    t.step("lyrics slim again", 3, away);
    t.step("lyrics off", 3, [&] { tell(Tell::Lyrics, 0); });
    t.step("two sessions", 4, [&] { session(sessions, "one", "busy"), session(sessions, "two", "busy"); });
    t.step("question (spark)", 4, [&] { session(sessions, "one", "waiting", ",\"ask\":\"May the bench run its made-up command once more?\""); });
    t.step("card", 4, open);
    t.step("card closed", 3, away);
    t.step("answer", 4, [&] { session(sessions, "one", "idle", ",\"finished\":true,\"answer\":\"A made-up answer. It has a few lines to show.\""); });
    t.step("menu", 3, [&] { session(sessions, "one", "busy"), tell(Tell::RightClick, MAKELPARAM(20, 29)); });
    t.step("menu closed", 3, [&] { tell(Tell::RightClick, MAKELPARAM(30, 36)), away(); });
    t.step("timer note", 3, [&] { tell(Tell::Timer, 300); });
    t.step("meeting note", 3, [&] { tell(Tell::Timer, 0), tell(Tell::Meeting, 1); });
    t.step("power note", 5, [&] { tell(Tell::Meeting, 0), tell(Tell::Note, 1); });
    t.step("headphones note", 6, [&] { tell(Tell::Note, 2); });
    t.step("chat message", 3, [&] { tell(Tell::Chat, 1); });
    t.step("microphone dot", 3, [&] { tell(Tell::Chat, 0), tell(Tell::Device, 1); });
    t.step("screenshot", 4, [&] {
        tell(Tell::Device, 0);
        if (island) screenshot(data / L"shots" / L"bench.png");
    });
    t.step("second cover", 6, [&] {
        fs::remove(data / L"shots" / L"bench.png");
        song("Another Sung Song", "Album Three", "pastel");
    });
    // the large things once more: what adds nothing the second time is kept for reuse, not taken anew
    t.step("large again", 4, open);
    t.step("away", 3, away);
    t.step("card again", 4, [&] { session(sessions, "one", "waiting", ",\"ask\":\"And once more?\""); });
    t.step("card opened again", 4, open);
    t.step("away", 3, away);
    t.step("menu again", 3, [&] { tell(Tell::RightClick, MAKELPARAM(20, 29)); });
    t.step("menu closed again", 3, [&] { tell(Tell::RightClick, MAKELPARAM(30, 36)), away(); });
    t.step("song goes on", 6);
    t.step("end + 10 s", 10, [&] {
        for (const char* id : { "one", "two" }) fs::remove(sessions / (std::string(id) + ".json"));
        player.reset();
        away();
    });
    if (tail) t.step("end + 60 s", 50);
    t.step("island gone", 5, [&] { island.reset(); });
    if (tail) t.step("gone + 30 s", 26);
}

int steps(const fs::path& exe, const std::string& variant, int runs, bool tail) {
    if (!AssignProcessToJobObject(jobWith(JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY, 500 << 20), GetCurrentProcess()))
        stop("the probe cannot be put in its job");
    if (OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\CarmonaIsland")) stop("an island is running: start this with test\\build_bench.cmd");
    if (!calm()) stop("something is in full screen, or the PC is locked");
    if (!displayOn()) stop("the display is off: nothing would be composed");
    inputAtStart = lastInput();
    winrt::init_apartment();
    const fs::path work = exe.parent_path();
    fs::copy_file(madeup::here(L"bench.exe"), madeup::here(L"BenchPl.exe"), fs::copy_options::overwrite_existing);
    const Lrclib service;
    const bool control = variant.rfind("control", 0) == 0;
    // DWM_VARIANTS="base;noblur;...": one run each, its name in BENCH_OFF for a rough copy of the island that reads it
    std::vector<std::string> off;
    if (char list[1024] = ""; GetEnvironmentVariableA("DWM_VARIANTS", list, sizeof list))
        for (char *rest = nullptr, *one = strtok_s(list, ";", &rest); one; one = strtok_s(nullptr, ";", &rest)) off.push_back(one);
    if (!off.empty()) runs = static_cast<int>(off.size());
    for (int run = 1; run <= runs; ++run) {
        const std::string name = off.empty() ? variant : variant + "-" + off[run - 1];
        if (!off.empty()) SetEnvironmentVariableA("BENCH_OFF", off[run - 1].c_str());
        const fs::path home = work / (L"home-dwm-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(run));
        const fs::path data = home / L".dynamic-island";
        fs::create_directories(data / L"claude");
        fs::create_directories(data / L"shots");
        std::ofstream(data / L"spotify-client-id.txt") << "0123456789abcdef0123456789abcdef";
        Timeline t;
        Sampler sampler;
        walk(t, sampler, exe, home, control, tail);
        sampler.end();
        std::error_code ignored;
        fs::remove_all(home, ignored);

        SYSTEMTIME c;
        GetLocalTime(&c);
        char stamp[64];
        snprintf(stamp, sizeof stamp, "-%02d%02d%02d", c.wHour, c.wMinute, c.wSecond);
        std::ofstream raw(work / ("dwm-" + name + stamp + ".csv"));
        raw << "seconds,step";
        for (const char* col : kCols) raw << "," << col;
        raw << "\n";
        for (const auto& [at_, w] : sampler.windows) raw << "# " << at_ - t.marks[0].first << " " << w << "\n";
        for (const auto& [at_, w] : sampler.windows) printf("  window at %6.1f s %s\n", at_ - t.marks[0].first, w.c_str());
        std::ofstream sum(work / ("dwm-" + name + stamp + "-steps.csv"));
        sum << "step,dwm_private,dwm_private_peak,dwm_private_ws,dwm_gpu_committed,dwm_gpu_shared,island_private,island_gpu_committed\n";
        printf("\n%s, run %d: MB at the end of each step (change from the step before)\n%-20s %18s %6s %16s %16s %16s %9s %9s\n",
               name.c_str(), run, "step", "dwm private", "peak", "dwm priv. ws", "dwm gpu commit", "dwm gpu shared", "island", "isl. gpu");
        std::array<double, Cols> before{};
        size_t at = 0;
        for (size_t m = 0; m < t.marks.size(); ++m) {
            const double from = t.marks[m].first, to = m + 1 < t.marks.size() ? t.marks[m + 1].first : 1e300;
            std::vector<Sample> in;
            for (; at < sampler.got.size() && sampler.got[at].at < to; ++at)
                if (sampler.got[at].at >= from) in.push_back(sampler.got[at]);
            if (in.empty()) continue;
            std::array<double, Cols> v{};
            double peak = 0;
            for (const Sample& s : in) {
                peak = std::max(peak, s.v[DwmPrivate]);
                raw << s.at - t.marks[0].first << "," << t.marks[m].second;
                for (const double x : s.v) raw << "," << x / MB;
                raw << "\n";
            }
            for (int col = 0; col < Cols; ++col) {
                std::vector<double> last;
                for (size_t i = in.size() > 10 ? in.size() - 10 : 0; i < in.size(); ++i) last.push_back(in[i].v[col]);
                v[col] = median(last) / MB;
            }
            sum << t.marks[m].second << "," << v[DwmPrivate] << "," << peak / MB << "," << v[DwmWs] << "," << v[DwmGpu] << ","
                << v[DwmShared] << "," << v[OwnPrivate] << "," << v[OwnGpu] << "\n";
            const auto d = [&](int col) { return m ? v[col] - before[col] : 0; };
            printf("%-20s %8.1f (%+6.1f) %6.0f %8.1f (%+5.1f) %8.1f (%+5.1f) %8.1f (%+5.1f) %9.1f %9.1f\n", t.marks[m].second.c_str(),
                   v[DwmPrivate], d(DwmPrivate), peak / MB, v[DwmWs], d(DwmWs), v[DwmGpu], d(DwmGpu), v[DwmShared], d(DwmShared),
                   v[OwnPrivate], v[OwnGpu]);
            before = v;
        }
    }
    return 0;
}

}  // namespace

// the bench's own arguments, so that bench.ps1 starts this one unchanged
int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--player")) return beThePlayer();
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 8) return puts("start it with test\\build_bench.cmd -Driver dwm.cpp"), 2;
    try {
        return steps(fs::absolute(argv[1]), winrt::to_string(argv[3]), std::max(1, _wtoi(argv[6])), _wtoi(argv[7]) >= 60);
    } catch (const std::exception& e) {
        printf("STOPPED: %s\n", e.what());
    } catch (const winrt::hresult_error& e) {
        printf("STOPPED: %ls\n", e.message().c_str());
    }
    return 1;
}
