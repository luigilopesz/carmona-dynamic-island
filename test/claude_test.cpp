// The reader of the add-on's files, as tests. The files are written here, into build\claude\sessions.
// One line per check, exit code 1 on any failure. Nothing is opened, focused or brought to the front: open() is never
// called, way() says what it would do.
#include "../src/claude.h"
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

#pragma comment(lib, "user32.lib")

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    failures += !ok;
    fflush(stdout);
}
std::string num(double v, int places = 1) {
    char text[32];
    snprintf(text, sizeof text, "%.*f", places, v);
    return text;
}

double origin = 1000;   // an island's clock: any origin
double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart + origin;
}
long long wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
void pause(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Points this program's imports of a function somewhere else and returns where they pointed before. All of them: the
// umbrella library brings some functions in a second time, from another DLL.
void* redirect(const char* function, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    void* first = nullptr;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++) {
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ||
                strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, function)) continue;
            void* const before = reinterpret_cast<void*>(slot->u1.Function);
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            if (!first) first = before;
        }
    }
    if (!first) check(false, std::string("the reader does not ask Windows: ") + function);
    return first;
}

const fs::path folder = fs::absolute(L"build\\claude\\sessions");

// ---------------------------------------------------------------- what the add-on writes

struct File {
    std::string id = "s1", status = "busy", ask, waitingFor, entry = "cli", host, project = "lantern-shop";
    bool finished = false, resting = false;
    int asks = 0;
    DWORD pid = 0;
    double ago = 0;            // seconds since this status began
    long long since = 0, at = 0;   // milliseconds since 1970; 0: from `ago` and now
    std::string answer, limits;    // limits: a JSON object
};

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        char code[8];
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (static_cast<unsigned char>(c) < 0x20) snprintf(code, sizeof code, "\\u%04x", c), out += code;
        else out += c;
    }
    return out + '"';
}

std::string json(const File& f) {
    const long long at = f.at ? f.at : wallMs();
    std::string out = "{\"v\":1,\"session\":" + quoted(f.id) + ",\"project\":" + quoted(f.project) + ",\"entry\":" + quoted(f.entry) +
                      ",\"status\":" + quoted(f.status) + ",\"finished\":" + (f.finished ? "true" : "false") +
                      ",\"since\":" + std::to_string(f.since ? f.since : at - static_cast<long long>(f.ago * 1000)) +
                      ",\"at\":" + std::to_string(at);
    if (!f.host.empty()) out += ",\"host\":" + quoted(f.host);
    if (f.resting) out += ",\"resting\":true";
    if (f.pid) out += ",\"pid\":" + std::to_string(f.pid);
    if (!f.waitingFor.empty()) out += ",\"waitingFor\":" + quoted(f.waitingFor);
    if (!f.ask.empty()) out += ",\"ask\":" + quoted(f.ask);
    if (f.asks) out += ",\"asks\":" + std::to_string(f.asks);
    if (!f.answer.empty()) out += ",\"answer\":" + quoted(f.answer);
    if (!f.limits.empty()) out += ",\"limits\":" + f.limits;
    return out + "}";
}

fs::path path(const std::string& id) { return folder / (id + ".json"); }

// in place, as a writer with no rename would
void raw(const fs::path& to, const std::string& bytes) {
    const HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    if (h == INVALID_HANDLE_VALUE) return check(false, "the test could not write " + to.filename().string());
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr);
    CloseHandle(h);
}

// Beside it, then renamed over it, as the add-on does. Windows may refuse a rename over a file that is being read just
// then, so it is tried again, and the refusals are counted.
int refused = 0;
void put(const File& f) {
    const fs::path to = path(f.id), beside = folder / (f.id + ".tmp");
    raw(beside, json(f));
    for (int i = 0; !MoveFileExW(beside.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING); ++i) {
        if (i == 0) ++refused;
        if (i == 200) return check(false, "Windows refused a rename 200 times");
        pause(1);
    }
}

// ---------------------------------------------------------------- programs to be a session's

// this test again, asleep; the job ends every one of them with the test
struct Program {
    PROCESS_INFORMATION p{};
    Program() {
        static const HANDLE job = [] {
            const HANDLE j = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
            limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(j, JobObjectExtendedLimitInformation, &limit, sizeof limit);
            return j;
        }();
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring line = L"\"" + std::wstring(exe) + L"\" --sleep";
        STARTUPINFOW s{ .cb = sizeof s };
        if (!CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p)) check(false, "the test could not start a program");
        AssignProcessToJobObject(job, p.hProcess);
    }
    ~Program() { end(); CloseHandle(p.hThread); CloseHandle(p.hProcess); }
    DWORD pid() const { return p.dwProcessId; }
    void end() {
        TerminateProcess(p.hProcess, 0);
        WaitForSingleObject(p.hProcess, 5000);
    }
};

// ---------------------------------------------------------------- an island that reads them

struct Island {
    std::mutex mutex;
    std::condition_variable woken;
    int calls = 0;
    std::vector<std::vector<Session>> seen;   // what now() said at each call of changed, in order
    std::atomic<ClaudeSessions*> self{ nullptr };
    std::unique_ptr<ClaudeSessions> claude;

    Island() {
        claude = std::make_unique<ClaudeSessions>(seconds, [this] {
            std::vector<Session> s;
            if (const auto c = self.load()) s = c->now();
            std::lock_guard lock(mutex);
            ++calls;
            seen.push_back(std::move(s));
            woken.notify_all();
        }, folder);
        self = claude.get();
    }
    int count() {
        std::lock_guard lock(mutex);
        return calls;
    }
    std::vector<Session> now() { return claude->now(); }
    // waits, woken by changed(), until `what` holds for now()
    template <class F> bool until(F what, int ms = 1000) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            if (what(now())) return true;
            if (std::chrono::steady_clock::now() >= end) return false;
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
            std::unique_lock lock(mutex);
            woken.wait_for(lock, std::chrono::milliseconds(5));
        }
    }
};

const Session* find(const std::vector<Session>& all, const std::string& id) {
    for (const Session& s : all)
        if (s.id == id) return &s;
    return nullptr;
}
// `what` for Island::until
auto shows(std::string id, ClaudeState state) {
    return [=](const std::vector<Session>& all) {
        const Session* s = find(all, id);
        return s && s->state == state;
    };
}
auto gone(std::string id) {
    return [=](const std::vector<Session>& all) { return !find(all, id); };
}

void empty() {
    std::error_code ec;
    fs::remove_all(folder, ec);
    fs::create_directories(folder, ec);
}

// ---------------------------------------------------------------- the checks

void states() {
    std::error_code ec;
    fs::remove_all(folder, ec);
    Island island;
    const auto made = [&] {
        for (int i = 0; i < 100 && !fs::is_directory(folder); ++i) pause(5);
        return fs::is_directory(folder);
    };
    check(made(), "the folder is made if it is not there");

    put({ .ago = 30 });
    check(island.until(shows("s1", ClaudeState::Working)), "busy is Working");
    auto all = island.now();
    const Session* s = find(all, "s1");
    check(s && s->project == L"lantern-shop" && s->ask.empty(), "with its project, and no question");
    check(s && std::abs(seconds() - s->since - 30) < .2, "since is in the island's clock: 30 s ago");

    put({ .status = "waiting", .ask = "npm run build", .waitingFor = "permission prompt" });
    check(island.until(shows("s1", ClaudeState::Needs)), "waiting is Needs");
    all = island.now();
    s = find(all, "s1");
    check(s && s->ask == L"npm run build", "with what it asks");

    put({ .status = "idle" });
    check(island.until(gone("s1")), "idle and not finished is not shown");

    put({});
    put({ .id = "s2", .status = "waiting", .ask = "Red or blue?", .project = "harbor-api" });
    check(island.until([](const auto& v) { return v.size() == 2 && find(v, "s1") && find(v, "s2"); }), "two sessions, both shown");
    all = island.now();
    s = find(all, "s2");
    check(s && s->project == L"harbor-api" && s->state == ClaudeState::Needs, "each with its own");

    DeleteFileW(path("s2").c_str());
    check(island.until(gone("s2")), "a file that goes takes its session");

    pause(50);
    const int before = island.count();
    put({});   // the same, only written later
    pause(100);
    check(island.count() == before, "writing the same again calls nobody");

    double worst = 0;
    bool all20 = true;
    for (int i = 0; i < 20; ++i) {
        pause(5);
        const ClaudeState want = i % 2 ? ClaudeState::Working : ClaudeState::Needs;
        const int calls = island.count();
        put({ .status = i % 2 ? "busy" : "waiting" });
        const double from = seconds();   // from when the file is there
        std::unique_lock lock(island.mutex);
        all20 &= island.woken.wait_for(lock, std::chrono::seconds(1), [&] { return island.calls > calls; });
        worst = std::max(worst, seconds() - from);
        lock.unlock();
        all20 &= island.until(shows("s1", want), 100);
    }
    check(all20 && worst < .05, "a change arrives in under 50 ms: the slowest of 20 took " + num(worst * 1000) + " ms");
}

void started_late() {
    empty();
    put({ .status = "waiting", .ask = "echo late", .ago = 5 });
    Island island;
    check(island.until(shows("s1", ClaudeState::Needs)), "an island started after the session finds it");
    check(island.count() == 1, "and says so once");
}

// idle and finished is Done, but only once it has held for a second
void done() {
    empty();
    Island island;
    put({ .ago = 100 });
    island.until(shows("s1", ClaudeState::Working));
    const double began = island.now().empty() ? 0 : island.now()[0].since;

    put({ .status = "idle", .finished = true });
    double from = seconds();
    pause(600);
    auto all = island.now();
    const Session* s = find(all, "s1");
    check(s && s->state == ClaudeState::Working && s->since == began, "finished 0.6 s ago is still Working, since when it was");
    const bool came = island.until(shows("s1", ClaudeState::Done), 1000);
    const double after = seconds() - from;
    check(came && after > .9 && after < 1.2, "and is Done after a second: " + num(after, 2) + " s");
    all = island.now();
    s = find(all, "s1");
    check(s && std::abs(s->since - from) < .1, "since when it finished, not when the second was up");

    // Claude is idle for a few ms between two pieces of work
    put({});
    island.until(shows("s1", ClaudeState::Working));
    const double second = island.now().empty() ? 0 : island.now()[0].since;
    { std::lock_guard lock(island.mutex); island.seen.clear(); }
    put({ .status = "idle", .finished = true });
    pause(30);
    put({});
    pause(1200);
    all = island.now();
    s = find(all, "s1");
    bool wasDone = false;
    {
        std::lock_guard lock(island.mutex);
        for (const auto& v : island.seen)
            if (const Session* x = find(v, "s1")) wasDone |= x->state == ClaudeState::Done;
    }
    check(!wasDone && s && s->state == ClaudeState::Working, "idle for a moment between two pieces of work is never Done");
    check(s && s->since == second, "and since does not move for it");

    // answered, while an agent of its still works: a finish, though the session says busy
    put({ .finished = true });
    pause(1200);
    all = island.now();
    s = find(all, "s1");
    const bool without = s && s->state == ClaudeState::Working;
    put({ .finished = true, .resting = true });
    from = seconds();
    const bool rests = island.until(shows("s1", ClaudeState::Done), 2000);
    check(without && rests && seconds() - from > .9, "busy and finished is Working; resting, it is Done after its second");

    // a wait that follows a wait is a new one; the same wait written again is not
    const long long asked = wallMs() - 20000;
    put({ .status = "waiting", .ask = "first", .since = asked });
    island.until(shows("s1", ClaudeState::Needs));
    const double first = island.now()[0].since;
    pause(50);
    put({ .status = "waiting", .ask = "first", .since = asked });
    pause(50);
    check(island.now()[0].since == first, "since does not move while the status does not");
    put({ .status = "waiting", .ask = "second", .since = asked + 15000 });
    island.until([](const auto& v) { return !v.empty() && v[0].ask == L"second"; });
    check(std::abs(island.now()[0].since - first - 15) < .1, "a new wait has its own since");
}

void restart() {
    empty();
    put({ .status = "waiting", .ago = 7200 });
    put({ .id = "s2", .status = "idle", .finished = true, .ago = 60 });
    double since = 0, finished = 0;
    {
        Island island;
        island.until(shows("s1", ClaudeState::Needs));
        const auto all = island.now();
        const Session *a = find(all, "s1"), *b = find(all, "s2");
        check(b && b->state == ClaudeState::Done, "finished long ago is Done at once");
        if (a && b) since = a->since - origin, finished = b->since - origin;
    }
    origin += 5000;   // another run of the island, another clock
    Island island;
    island.until(shows("s1", ClaudeState::Needs));
    const auto all = island.now();
    const Session *a = find(all, "s1"), *b = find(all, "s2");
    check(a && b && std::abs(a->since - origin - since) < .1 && std::abs(b->since - origin - finished) < .1,
          "since is the same moment after the island has started again");
    check(a && std::abs(seconds() - a->since - 7200) < .5, "two hours of waiting are two hours");
}

// the session's text once the file has been read; "?" if it never comes to wait
std::wstring asked(Island& island, const File& f) {
    put({});
    island.until(shows("s1", ClaudeState::Working));
    put(f);
    if (!island.until(shows("s1", ClaudeState::Needs))) return L"?";
    const auto all = island.now();
    const Session* s = find(all, "s1");
    return s ? s->ask : L"?";
}

void texts() {
    empty();
    Island island;
    const auto waiting = [&](std::string ask, int asks = 0) { return asked(island, { .status = "waiting", .ask = std::move(ask), .asks = asks }); };
    check(waiting("Red or blue?", 1) == L"Red or blue?", "one question is just itself");
    check(waiting("Red or blue?", 2) == L"2 questions are waiting. First: Red or blue?", "with two waiting it says how many, and the first");

    const std::wstring clean = waiting("  \r\n\r\nrm -rf build\r\n\tnpm ci\x07\x7f \u202Egnp.exe 😀 👩‍💻 日本語 العربية עברית\r\n  \r\nSecond paragraph");
    check(clean == L"rm -rf build npm ci gnp.exe 😀 👩‍💻 日本語 العربية עברית…",
          "one paragraph on one line, no control characters or overrides, every language and emoji kept, and a mark where it was cut");
    check(waiting("echo one\n\n  ") == L"echo one", "nothing cut, no mark");

    const std::wstring longest = waiting(std::string(500, 'a'));
    check(longest == std::wstring(399, L'a') + L"…", "cut at 400 characters");
    check(waiting(std::string(398, 'a') + "😀bbbb") == std::wstring(398, L'a') + L"…", "and never through the middle of one");

    put({});
    island.until(shows("s1", ClaudeState::Working));
    raw(path("s1"), "{\"v\":1,\"session\":\"s1\",\"status\":\"waiting\",\"since\":" + std::to_string(wallMs()) + ",\"ask\":\"a\\ud800b\\udc00c\"}");
    island.until(shows("s1", ClaudeState::Needs));
    check(island.now().size() == 1 && island.now()[0].ask == L"abc", "half a character is dropped");

    put({ .ask = "left over", .project = "my\n shop\x01" });
    island.until(shows("s1", ClaudeState::Working));
    const auto all = island.now();
    const Session* s = find(all, "s1");
    check(s && s->project == L"my shop" && s->ask.empty(), "the project is cleaned too, and only a wait has a question");

    // the owner opened /model: not a wait
    put({ .status = "waiting", .waitingFor = "dialog open" });
    pause(80);
    s = nullptr;
    const auto during = island.now();
    s = find(during, "s1");
    check(s && s->state == ClaudeState::Working, "a menu the owner opened does not need them");
}

// what a finished session's card says
void answers() {
    empty();
    Island island;
    const auto finished = [&](std::string answer) {
        put({});
        island.until(shows("s1", ClaudeState::Working));
        put({ .status = "idle", .finished = true, .ago = 5, .answer = std::move(answer) });
        island.until(shows("s1", ClaudeState::Done));
        const auto all = island.now();
        return all.size() == 1 ? all[0].ask : L"?";
    };
    check(finished("Fixed the cart total.\nTwo tests added.\x07 \u202E") == L"Fixed the cart total. Two tests added.",
          "a finished session carries the start of its answer, cleaned");
    check(finished(std::string(500, 'a')) == std::wstring(299, L'a') + L"…", "cut at 300 characters");
    check(finished("") == L"", "no answer, no words");
    put({ .answer = "left over" });
    island.until(shows("s1", ClaudeState::Working));
    check(island.now().size() == 1 && island.now()[0].ask.empty(), "and only a finished one has them");
}

std::string reading(long long at, double hours, long long hoursEnd, double week, long long weekEnd) {
    return "{\"at\":" + std::to_string(at) + ",\"hours\":" + num(hours) + ",\"hoursEnd\":" + std::to_string(hoursEnd) +
           ",\"week\":" + num(week) + ",\"weekEnd\":" + std::to_string(weekEnd) + "}";
}

void limits() {
    empty();
    Island island;
    const auto says = [&](float hours, float week, int ms = 1000) {
        return island.until([&](const auto&) {
            const Limits l = island.claude->limits();
            return std::abs(l.hours - hours) < .01f && std::abs(l.week - week) < .01f;
        }, ms);
    };
    check(says(-1, -1), "limits that nobody told of are not known");

    const long long now = wallMs(), end = now + 3'600'000, later = now + 86'400'000;
    put({});
    island.until(shows("s1", ClaudeState::Working));
    int before = island.count();
    put({ .limits = reading(now, 23.5, end, 41.2, later) });
    check(says(23.5f, 41.2f), "a session's reading is taken");
    check(island.count() > before, "and news of it alone is told");
    const time_t t = end / 1000;
    tm local{};
    localtime_s(&local, &t);
    wchar_t want[8];
    wcsftime(want, 8, L"%H:%M", &local);
    check(island.claude->limits().until == want, "with the time of day the five hours end");

    put({ .id = "s2", .limits = reading(now - 60'000, 90, end, 90, later) });
    island.until(shows("s2", ClaudeState::Working));
    check(says(23.5f, 41.2f), "an older reading of another session changes nothing");
    put({ .id = "s2", .limits = reading(now + 1000, 55, end, 60, later) });
    check(says(55, 60), "a newer one is taken");
    DeleteFileW(path("s2").c_str());
    island.until(gone("s2"));
    check(says(55, 60), "and kept when its session is gone");

    before = island.count();
    put({ .limits = reading(now + 2000, 70, wallMs() + 600, 61, later) });
    check(says(70, 61), "a window that ends soon");
    check(says(-1, 61, 2000) && island.claude->limits().until.empty(), "is dropped when its end has passed, with no news of any file");

    put({ .limits = reading(now + 3000, 12, now - 1000, 13, now + 40 * 86'400'000ll) });
    check(says(-1, -1), "a window that has ended, or ends in more than 8 days, says nothing");
    put({ .limits = "{\"at\":\"now\",\"hours\":[],\"week\":1e999}" });
    pause(100);
    check(says(-1, -1), "rubbish is nothing");
    put({ .limits = reading(now + 4000, 150, end, 0, later) });
    check(says(100, 0), "past 100 is 100, and 0 is a number");
}

// files that are half written, broken or not ours, beside a good one
void bad_files() {
    empty();
    Island island;
    put({ .id = "good" });
    island.until(shows("good", ClaudeState::Working));

    // each of these would be a session but for the one thing wrong with it
    const std::string now = std::to_string(wallMs());
    const auto with = [&](const std::string& id, const std::string& from, const std::string& to) {
        std::string s = json({ .id = id });
        const size_t at = s.find(from);
        if (at == std::string::npos) check(false, "the test found no " + from);
        else s.replace(at, from.size(), to);
        raw(path(id), s);
    };
    with("other-format", "\"v\":1", "\"v\":2");
    with("copy-of-good", "copy-of-good", "good");
    with("no-status", "\"status\":\"busy\"", "\"status\":\"sleeping\"");
    with("no-since", "\"since\":", "\"sinse\":");
    with("since-in-seconds", "\"since\":", "\"since\":" + std::to_string(wallMs() / 1000) + ",\"x\":");
    with("since-to-come", "\"since\":", "\"since\":1e300,\"x\":");
    with("huge", "\"v\":1", "\"v\":1,\"x\":\"" + std::string(5'000'000, 'x') + "\"");
    with("deep", "\"v\":1", "\"v\":1,\"x\":" + std::string(20000, '[') + std::string(20000, ']'));   // the parser throws
    raw(folder / L"foreign.txt", json({ .id = "foreign" }));
    raw(folder / L"beside.tmp", json({ .id = "beside" }));
    const char* junk[] = { "", "{", "null", "[]", "\"text\"", "not json at all", "\xff\xfe\x00\x01\x80",
                           "{\"v\":\"1\",\"session\":5,\"status\":[],\"since\":\"soon\",\"pid\":-1,\"asks\":1e400}" };
    int n = 0;
    for (const char* bytes : junk) raw(path("junk" + std::to_string(n++)), bytes);
    raw(folder / L"\u65e5\u672c \U0001F600.json", "{ not ours");
    fs::create_directory(folder / L"folder.json");
    put({ .id = "last", .status = "waiting" });
    check(island.until(shows("last", ClaudeState::Needs), 3000), "a good file that comes after all of these is read");
    auto all = island.now();
    std::string others;
    for (const Session& s : all)
        if (s.id != "good" && s.id != "last") others += " " + s.id;
    check(all.size() == 2 && find(all, "good"), "nothing half, broken, huge or foreign is shown:" + others);

    // written in place, and read in the middle of it
    const std::string whole = json({ .id = "good", .status = "waiting", .ask = "rm -rf build" });
    HANDLE h = CreateFileW(path("good").c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wrote = 0;
    WriteFile(h, whole.data(), static_cast<DWORD>(whole.size() / 2), &wrote, nullptr);
    FlushFileBuffers(h);
    put({ .id = "last" });   // news of another, so the folder is read now
    island.until(shows("last", ClaudeState::Working));
    all = island.now();
    const Session* s = find(all, "good");
    check(s && s->state == ClaudeState::Working, "half a file leaves the session as it was");
    WriteFile(h, whole.data() + whole.size() / 2, static_cast<DWORD>(whole.size() - whole.size() / 2), &wrote, nullptr);
    CloseHandle(h);
    check(island.until(shows("good", ClaudeState::Needs)), "and the rest of it is read when it comes");

    // held by someone who shares it with nobody
    h = CreateFileW(path("good").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    const double from = seconds();
    put({ .id = "last", .status = "waiting" });
    check(h != INVALID_HANDLE_VALUE && island.until(shows("last", ClaudeState::Needs)) && seconds() - from < .5 &&
              shows("good", ClaudeState::Needs)(island.now()),
          "a file nobody else may open blocks nothing and leaves its session");
    CloseHandle(h);
}

// true once the file is no longer there
bool removed(const fs::path& file, int ms = 1000) {
    for (int i = 0; i < ms / 5 && fs::exists(file); ++i) pause(5);
    return !fs::exists(file);
}

// the file looks to have been written then (milliseconds since 1970)
void written(const fs::path& file, long long ms) {
    const long long ticks = ms * 10000 + 116444736000000000;
    const FILETIME t{ static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32) };
    const HANDLE h = CreateFileW(file.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (!SetFileTime(h, nullptr, nullptr, &t)) check(false, "the test could not date a file");
    CloseHandle(h);
}

void programs() {
    empty();
    Island island;
    {
        Program a;
        put({ .status = "waiting", .pid = a.pid() });
        check(island.until(shows("s1", ClaudeState::Needs)), "a session whose program runs is shown");
        const double from = seconds();
        a.end();
        check(island.until(gone("s1")), "and goes when the program is killed: " + num((seconds() - from) * 1000) + " ms");
        check(removed(path("s1")), "with its file");

        put({ .id = "dead", .pid = a.pid() });
        check(removed(path("dead")) && gone("dead")(island.now()), "a file naming a program that has ended is removed");
    }
    {
        Program old, now;
        put({ .status = "waiting", .pid = old.pid() });
        island.until(shows("s1", ClaudeState::Needs));
        put({ .status = "busy", .pid = now.pid() });
        island.until(shows("s1", ClaudeState::Working));
        old.end();
        pause(100);
        check(shows("s1", ClaudeState::Working)(island.now()) && fs::exists(path("s1")), "a session taken up by another program stays");

        const long long hour = 3600 * 1000;
        put({ .id = "reused", .pid = now.pid(), .since = wallMs() - hour, .at = wallMs() - hour });
        check(removed(path("reused")) && gone("reused")(island.now()), "a number given to a newer program is not the writer's: removed");
    }
    // System, number 4, is a program nobody may look at
    put({ .id = "closed", .pid = 4 });
    check(island.until(shows("closed", ClaudeState::Working)), "a program that may not be looked at counts as running");
    const long long month = 40ll * 86400 * 1000;
    put({ .id = "since-before", .pid = 4, .since = wallMs() - month, .at = wallMs() - month });
    check(removed(path("since-before")), "unless the file is from before Windows was last started");

    put({ .id = "nopid", .status = "waiting", .ago = 5 * 3600 });
    pause(150);
    check(shows("nopid", ClaudeState::Needs)(island.now()), "without a number, a session waiting for hours stays");
}

// files left over from before Windows was last started
void leftovers() {
    empty();
    Program running;
    const long long before = wallMs() - 40ll * 86400 * 1000;
    put({ .id = "old", .status = "waiting" });
    put({ .id = "old-but-running", .status = "waiting", .pid = running.pid() });
    put({ .id = "fresh", .status = "waiting" });
    raw(path("broken"), "{");
    raw(folder / L"old.tmp", "{");
    raw(folder / L"keep.txt", "not ours");
    for (const wchar_t* f : { L"old.json", L"old-but-running.json", L"broken.json", L"old.tmp", L"keep.txt" }) written(folder / f, before);
    Island island;
    check(island.until(shows("fresh", ClaudeState::Needs)), "a fresh file is kept at the start");
    pause(100);
    check(!fs::exists(path("old")) && !fs::exists(path("broken")) && !fs::exists(folder / L"old.tmp") && gone("old")(island.now()),
          "what was left from before Windows last started is removed");
    check(shows("old-but-running", ClaudeState::Needs)(island.now()), "but not a session whose program still runs");
    check(fs::exists(folder / L"keep.txt"), "nor a file that is not the add-on's");
}

void two_hundred() {
    empty();
    Island island;
    put({ .status = "waiting", .ask = "0" });
    put({ .id = "s2" });
    island.until([](const auto& v) { return v.size() == 2; });
    { std::lock_guard lock(island.mutex); island.seen.clear(); }
    const long long since = wallMs();
    for (int i = 1; i < 200; ++i) {
        const File f{ .status = "waiting", .ask = std::to_string(i), .since = since };
        if (i % 2) put(f);
        else raw(path("s1"), json(f));   // in place, so it may be read half written
        if (i % 10 == 0) put({ .id = "s2", .status = i % 20 ? "waiting" : "busy" }), pause(1);
    }
    const bool arrived = island.until([](const auto& v) { const Session* s = find(v, "s1"); return s && s->ask == L"199"; });
    check(arrived, "after 200 quick changes the last one is what is shown");
    std::lock_guard lock(island.mutex);
    int last = 0;
    bool forward = true, both = true;
    for (const auto& v : island.seen) {
        const Session* s = find(v, "s1");
        both &= s && find(v, "s2");
        if (!s) continue;
        const int n = _wtoi(s->ask.c_str());
        forward &= n >= last;
        last = n;
    }
    check(forward && both && !island.seen.empty(),
          "and on the way never an older one after a newer, nor a session missing (" + std::to_string(island.seen.size()) + " states seen)");
}

// ---------- a slow disk, and the waits of the reader counted ----------
std::atomic<int> slow{ 0 }, waits{ 0 };
decltype(&ReadFile) realRead;                   // a call by name would come back to the stub
decltype(&WaitForMultipleObjects) realWait;
std::atomic<int> reads{ 0 };
BOOL WINAPI readStub(HANDLE h, LPVOID to, DWORD n, LPDWORD got, LPOVERLAPPED o) {
    ++reads;
    Sleep(slow);
    return realRead(h, to, n, got, o);
}
DWORD WINAPI waitStub(DWORD n, const HANDLE* h, BOOL all, DWORD ms) {
    ++waits;
    return realWait(n, h, all, ms);
}

void never_waits() {
    empty();
    Island island;
    put({});
    island.until(shows("s1", ClaudeState::Working));
    realRead = reinterpret_cast<decltype(&ReadFile)>(redirect("ReadFile", reinterpret_cast<void*>(readStub)));
    slow = 300;
    put({ .status = "waiting" });
    pause(100);   // the reader is in the middle of it
    const double from = seconds();
    const size_t n = island.now().size();
    island.claude->way("s1");
    const double took = seconds() - from;
    check(reads == 1 && n == 1 && took < .05, "now and way do not wait for a slow disk: " + num(took * 1000) + " ms");
    slow = 0;
    island.until(shows("s1", ClaudeState::Needs));
    pause(100);
    const int before = reads;
    raw(folder / L"s1.tmp", json({ .status = "busy" }));   // a writer about to rename it over the file
    pause(100);
    check(reads == before, "nothing is read while a writer's copy lies beside a file");
    redirect("ReadFile", reinterpret_cast<void*>(realRead));
}

long long processorUs() {
    FILETIME a, b, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &kernel, &user);
    const auto us = [](FILETIME t) { return (static_cast<long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10; };
    return us(kernel) + us(user);
}

void at_rest() {
    empty();
    realWait = reinterpret_cast<decltype(&WaitForMultipleObjects)>(redirect("WaitForMultipleObjects", reinterpret_cast<void*>(waitStub)));
    {
        Program program;
        Island island;
        put({ .status = "waiting", .pid = program.pid() });
        put({ .id = "s2", .status = "idle", .finished = true, .ago = 60 });
        {
            Program ended;
            put({ .id = "s3", .pid = ended.pid() });
            island.until(shows("s3", ClaudeState::Working));
        }
        island.until([](const auto& v) { return v.size() == 2; });
        pause(300);
        // at rest the reader sits in one wait; anything that wakes it starts another
        const int started = waits;
        const long long used = processorUs();
        pause(2000);
        const long long cost = processorUs() - used;
        check(started > 0 && waits == started && cost < 20000,
              "at rest it never wakes: " + std::to_string(waits - started) + " wake-ups and " + num(cost / 1000.0) + " ms of processor in 2 s");

        island.claude.reset();
        const int calls = island.count();
        put({ .status = "busy" });
        program.end();
        pause(100);
        check(island.count() == calls, "once it is gone, changed is never called again");
    }
    redirect("WaitForMultipleObjects", reinterpret_cast<void*>(realWait));
}

size_t privateBytes() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return m.PrivateUsage;
}

// first of all, while nothing it needs has been loaded yet
void memory() {
    empty();
    put({ .status = "waiting", .ask = std::string(400, 'a') });
    put({ .id = "s2" });
    const size_t before = privateBytes();
    Island island;
    island.until([](const auto& v) { return v.size() == 2; });
    for (int i = 0; i < 50; ++i) put({ .status = i % 2 ? "busy" : "waiting" }), pause(2);
    pause(200);
    const double more = (static_cast<double>(privateBytes()) - before) / 1024;
    check(more < 1024, "it takes less than 1 MB of private memory: " + num(more, 0) + " KB");
}

void folder_deleted() {
    empty();
    Island island;
    put({ .status = "waiting" });
    island.until(shows("s1", ClaudeState::Needs));

    std::error_code ec;
    fs::remove_all(folder, ec);
    check(!ec && island.until(gone("s1")), "the folder can be deleted while the island runs, and its sessions go");
    bool made = false;
    for (int i = 0; i < 100 && !(made = fs::is_directory(folder)); ++i) pause(5);
    check(made, "and it is made again");
    pause(50);
    put({ .id = "after", .status = "waiting" });
    check(island.until(shows("after", ClaudeState::Needs)), "and watched again");

    // something else is where the folder should be: it cannot be made
    fs::remove_all(folder, ec);
    raw(folder, "in the way");
    island.until(gone("after"));
    pause(1200);
    DeleteFileW(folder.c_str());
    made = false;
    for (int i = 0; i < 400 && !(made = fs::is_directory(folder)); ++i) pause(5);
    pause(50);
    if (made) put({ .id = "later", .status = "waiting" });
    check(made && island.until(shows("later", ClaudeState::Needs)), "once it can be made again, it is, and watched");
}

// ---------- what Windows says is the desktop, answered from here ----------
HWND desktopNow;
HWND WINAPI shellStub() { return desktopNow; }

// a window of this program that nobody sees and that takes nothing: one pixel, far off the screen
HWND window(DWORD exStyle = 0, HWND owner = nullptr, const wchar_t* kind = L"STATIC") {
    const HWND h = CreateWindowExW(WS_EX_NOACTIVATE | exStyle, kind, L"claude_test", WS_POPUP, -32000, -32000, 1, 1, owner, nullptr, nullptr, nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    return h;
}

void ways() {
    empty();
    const HWND mine = window();
    // on top of it, windows that are not where a session is held
    const HWND tool = window(WS_EX_TOOLWINDOW), owned = window(0, mine);
    const HWND hidden = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"claude_test", WS_POPUP, -32000, -32000, 1, 1, nullptr, nullptr, nullptr, nullptr);
    const auto realShell = reinterpret_cast<decltype(&GetShellWindow)>(redirect("GetShellWindow", reinterpret_cast<void*>(shellStub)));
    desktopNow = realShell ? realShell() : nullptr;

    Island island;
    Program session;   // started by this test, with no window of its own
    const auto arrive = [&](File f) {
        put(f);
        return island.until([&](const auto& v) { return find(v, f.id) != nullptr; });
    };
    arrive({ .id = "terminal", .host = "local_1a2b", .pid = session.pid() });
    arrive({ .id = "desktop", .entry = "claude-desktop", .host = "local_3e6f-9c_A", .pid = session.pid() });
    arrive({ .id = "nohost", .entry = "claude-desktop", .pid = session.pid() });
    arrive({ .id = "hostile", .entry = "claude-desktop", .host = "a&b=\" c", .pid = session.pid() });

    auto w = island.claude->way("terminal");
    check(w.link.empty() && w.window == mine, "a terminal: the window of the nearest program up that has one, whatever host it says");
    w = island.claude->way("desktop");
    check(w.link == L"claude://code/continue?session=local_3e6f-9c_A" && w.window == mine, "the desktop app: the link, and its window if that fails");
    w = island.claude->way("nohost");
    check(w.link.empty() && w.window == mine, "the desktop app without a host: its window");
    w = island.claude->way("hostile");
    check(w.link.empty() && w.window == mine, "a host that is more than a name goes into no link");
    w = island.claude->way("nobody");
    check(w.link.empty() && !w.window, "a session that is not there: nothing");

    // were this program the shell, its windows would be the desktop's and the way up would end below it
    Program other;
    desktopNow = mine;
    empty();
    island.until([](const auto& v) { return v.empty(); });
    arrive({ .id = "from-desktop", .pid = other.pid() });
    check(!island.claude->way("from-desktop").window, "the shell's windows are never a session's");

    const HWND front = GetForegroundWindow();
    check(front != mine && front != tool && front != owned, "the test's windows never had the keyboard");
    redirect("GetShellWindow", reinterpret_cast<void*>(realShell));
    DestroyWindow(hidden), DestroyWindow(owned), DestroyWindow(tool), DestroyWindow(mine);
}

// ---------- which program Windows says a process is, answered from here ----------
DWORD appNow;   // the process that is the Claude desktop app; 0: it does not run
BOOL WINAPI imageStub(HANDLE p, DWORD, LPWSTR to, PDWORD n) {
    // no other program is it, so the owner's own Claude does not come into the test
    const wchar_t* exe = GetProcessId(p) == appNow
        ? L"C:\\Program Files\\WindowsApps\\Claude_1.0.0.0_x64__pzs8sxrjxfjjc\\app\\claude.exe"
        : L"C:\\Windows\\other.exe";
    wcscpy_s(to, *n, exe);
    *n = static_cast<DWORD>(wcslen(exe));
    return TRUE;
}

// The add-on has no pid for a session of the desktop app: the app's window stands for it.
void desktop_without_pid() {
    empty();
    const WNDCLASSW electron{ .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"Chrome_WidgetWin_1" };
    RegisterClassW(&electron);
    const HWND app = window(0, nullptr, L"Chrome_WidgetWin_1"), console = window();
    const auto realImage = redirect("QueryFullProcessImageNameW", reinterpret_cast<void*>(imageStub));
    appNow = GetCurrentProcessId();

    Island island;
    put({ .id = "terminal" });
    island.until(shows("terminal", ClaudeState::Working));
    put({ .id = "desktop", .entry = "claude-desktop", .host = "local_9f" });
    island.until(shows("desktop", ClaudeState::Working));
    auto w = island.claude->way("desktop");
    // the console's window, made after the app's, lies above it
    check(w.link == L"claude://code/continue?session=local_9f" && w.window == app, "the app's window is what open() falls back to, not a console's of a claude.exe");
    check(!island.claude->way("terminal").window, "which is no window for a terminal session");
    appNow = 0;
    check(!island.claude->way("desktop").window, "nor is the same kind of window of another program");

    const HWND front = GetForegroundWindow();
    check(front != app && front != console, "these windows never had the keyboard either");
    redirect("QueryFullProcessImageNameW", realImage);
    DestroyWindow(console), DestroyWindow(app);
}

}  // namespace

int wmain(int argc, wchar_t**) {
    if (argc > 1) {   // a program to be a session's
        Sleep(60000);
        return 0;
    }
    // a hang is a failure, not a wait
    std::thread([] {
        pause(60000);
        check(false, "the test hung");
        TerminateProcess(GetCurrentProcess(), 2);
    }).detach();
    const ULONGLONG started = GetTickCount64();
    memory();
    states();
    started_late();
    done();
    restart();
    texts();
    answers();
    limits();
    bad_files();
    programs();
    leftovers();
    folder_deleted();
    ways();
    desktop_without_pid();
    two_hundred();
    never_waits();
    at_rest();
    printf("     renames refused at the first try: %d\n", refused);
    printf("     all of it took %.1f s\n", (GetTickCount64() - started) / 1000.0);
    printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
