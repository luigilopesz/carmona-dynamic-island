#include "claude.h"
#include "files.h"
#include <ntsecapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace {

namespace json = winrt::Windows::Data::Json;

struct Reading {               // Claude's limits, as one session heard them: percent used, and when each window ends
    long long at = 0;          // milliseconds since 1970, as the ends are; 0: none
    double hours = -1, week = -1;
    long long hoursEnd = 0, weekEnd = 0;
};

struct File {                  // what one of them says
    std::wstring status, project, ask, host, answer;   // answer: the start of a finished turn's last words
    Reading limits;
    bool finished = false, desktop = false;
    int asks = 0;              // how many questions wait at once
    DWORD pid = 0;             // the program that writes it; 0: not said
    long long since = 0, at = 0;   // milliseconds since 1970
};

constexpr double Never = std::numeric_limits<double>::infinity();

// Windows' times, in 100 ns since 1601, as milliseconds since 1970
long long ms1970(long long ticks) { return (ticks - 116444736000000000) / 10000; }
long long ms1970(FILETIME t) { return ms1970(static_cast<long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime); }
long long wallMs() {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return ms1970(t);
}

// When this user signed in: what was written before then is from before the last start of Windows. The tick count would
// not do: it runs on through a "fast" shutdown, which signs the user out all the same.
long long signedInAt() {
    long long at = 0;
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return at;
    TOKEN_STATISTICS who;
    DWORD n = 0;
    SECURITY_LOGON_SESSION_DATA* data = nullptr;
    if (GetTokenInformation(token, TokenStatistics, &who, sizeof who, &n) && LsaGetLogonSessionData(&who.AuthenticationId, &data) == 0) {
        at = ms1970(data->LogonTime.QuadPart);
        LsaFreeReturnBuffer(data);
    }
    CloseHandle(token);
    return at;
}

// when the file was last written; 0: it cannot be said
long long writtenAt(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) ? ms1970(a.ftLastWriteTime) : 0;
}

// Text from a file is data: its first paragraph on one line, without control characters, at most `most` long. A mark
// says that something was cut.
std::wstring clean(std::wstring_view in, size_t most) {
    std::wstring out;
    bool space = false, cut = false;
    int lines = 0;             // line ends since the last thing kept
    for (size_t i = 0; i < in.size() && !cut; ++i) {
        const wchar_t c = in[i];
        lines += c == L'\n' ? 1 : c == 0x2029 ? 2 : 0;
        if (c == L' ' || (c >= L'\t' && c <= L'\r') || c == 0x85 || c == 0x2028 || c == 0x2029) { space = true; continue; }
        // control characters, and those that make text read in another order than it runs
        if (c < 0x20 || (c >= 0x7f && c < 0xa0) || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) continue;
        const bool pair = IS_HIGH_SURROGATE(c) && i + 1 < in.size() && IS_LOW_SURROGATE(in[i + 1]);
        if (!pair && (IS_HIGH_SURROGATE(c) || IS_LOW_SURROGATE(c))) continue;
        if (lines > 1 && !out.empty()) { cut = true; continue; }
        if (space && !out.empty()) out += L' ';
        space = false, lines = 0;
        out += c;
        if (pair) out += in[++i];
        cut = out.size() > most;
    }
    if (!cut) return out;
    if (out.size() >= most) out.resize(most - 1);
    if (!out.empty() && (IS_HIGH_SURROGATE(out.back()) || out.back() == L' ')) out.pop_back();
    return out + L'\u2026';
}

// Nothing for a file that is not, or not yet, a whole account of session `id`.
std::optional<File> read(const std::filesystem::path& path, const std::wstring& id) {
    const auto bytes = slurp(path, 64 * 1024);
    if (!bytes) return {};
    json::JsonObject o{ nullptr };
    try {   // for a number too large, or a nest too deep, it throws instead of saying no
        if (!json::JsonObject::TryParse(winrt::to_hstring(*bytes), o)) return {};
    } catch (const winrt::hresult_error&) {
        return {};
    }
    // a value of another kind counts as none
    const auto text = [&](const wchar_t* name) {
        const auto v = o.TryLookup(name);
        return v && v.ValueType() == json::JsonValueType::String ? std::wstring(v.GetString()) : std::wstring();
    };
    const auto number = [&](const wchar_t* name) {
        const auto v = o.TryLookup(name);
        return v && v.ValueType() == json::JsonValueType::Number ? v.GetNumber() : 0;
    };
    // another format, a stray copy, somebody else's file
    if (number(L"v") != 1 || text(L"session") != id) return {};
    File f;
    f.status = text(L"status");
    // a menu the owner opened is no wait: what the session was doing before, it still is
    if (f.status == L"waiting" && text(L"waitingFor") == L"dialog open") return {};
    f.desktop = text(L"entry") == L"claude-desktop";
    f.host = text(L"host");
    // it goes into a link: nothing but what a session's name is made of
    if (f.host.size() > 100 || f.host.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::wstring::npos)
        f.host.clear();
    f.project = clean(text(L"project"), 100);
    f.ask = clean(text(L"ask"), 400);
    f.answer = clean(text(L"answer"), 300);
    const double asks = number(L"asks");
    f.asks = asks >= 2 && asks <= 999 ? static_cast<int>(asks) : 1;
    const auto yes = [&](const wchar_t* name) {
        const auto v = o.TryLookup(name);
        return v && v.ValueType() == json::JsonValueType::Boolean && v.GetBoolean();
    };
    f.finished = yes(L"finished");
    // answered, and only its background work goes on: for the island that is a finish
    if (f.finished && f.status == L"busy" && yes(L"resting")) f.status = L"idle";
    // between a year ago and a minute from now: anything else is no time of ours (one in seconds, say)
    const double since = number(L"since"), wall = static_cast<double>(wallMs());
    if (!(since > wall - 366 * 864e5 && since < wall + 60e3)) return {};
    f.since = static_cast<long long>(since);
    const double at = number(L"at"), pid = number(L"pid");
    f.at = at > since && at < wall + 60e3 ? static_cast<long long>(at) : f.since;
    f.pid = pid >= 1 && pid <= MAXDWORD ? static_cast<DWORD>(pid) : 0;
    try {   // no limits, or a value of another kind among them, throws: none are taken
        const auto l = o.GetNamedObject(L"limits");
        const auto percent = [&](const wchar_t* name) {
            const double v = l.GetNamedNumber(name, -1);
            return v >= 0 ? std::min(v, 100.0) : -1;
        };
        // no window Claude has is more than a week long
        const auto end = [&](const wchar_t* name) {
            const double v = l.GetNamedNumber(name, 0);
            return v > 0 && v < wall + 8 * 864e5 ? static_cast<long long>(v) : 0;
        };
        const double read = l.GetNamedNumber(L"at", 0);
        if (read > 0 && read < wall + 60e3)
            f.limits = { static_cast<long long>(read), percent(L"hours"), percent(L"week"), end(L"hoursEnd"), end(L"weekEnd") };
    } catch (const winrt::hresult_error&) {
    }
    return f;
}

// Whether the folder's news is about one of the files. A writer's copy beside one is not: reading then would be reading
// just as it renames that copy over the file, and Windows may refuse a rename over a file that is open.
bool ours(const char* notes, DWORD bytes) {
    if (!bytes) return true;   // too much to list
    for (;;) {
        const auto* n = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(notes);
        if (std::wstring_view(n->FileName, n->FileNameLength / sizeof(wchar_t)).ends_with(L".json")) return true;
        if (!n->NextEntryOffset) return false;
        notes += n->NextEntryOffset;
    }
}

// The program `pid` and those that started it, up to the shell: the window that holds a session is one of theirs, and
// the shell's own windows are the desktop's.
std::vector<DWORD> lineage(DWORD pid) {
    std::map<DWORD, DWORD> parent;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{ sizeof e };
    for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e)) parent[e.th32ProcessID] = e.th32ParentProcessID;
    CloseHandle(all);
    DWORD shell = 0;
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    std::vector<DWORD> up;
    for (long long childBorn = std::numeric_limits<long long>::max(); pid && pid != shell && up.size() < 32; pid = parent[pid]) {
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h) break;
        FILETIME born{}, ended, kernel, user;
        GetProcessTimes(h, &born, &ended, &kernel, &user);
        CloseHandle(h);
        // a parent is older than its child: a younger one only has the number of a parent that has gone
        if (ms1970(born) > childBorn) break;
        childBorn = ms1970(born);
        up.push_back(pid);
    }
    return up;
}

DWORD programOf(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return pid;
}

// Whether a window is the Claude desktop app's: the kind Electron makes, of a claude.exe. A terminal's claude.exe can
// have a window too, its console's. Not by the package's name: what the app starts can carry that as well.
bool claudeApp(HWND h) {
    wchar_t kind[32], exe[MAX_PATH];
    if (!GetClassNameW(h, kind, 32) || wcscmp(kind, L"Chrome_WidgetWin_1")) return false;
    const HANDLE program = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, programOf(h));
    if (!program) return false;
    DWORD n = MAX_PATH;
    const wchar_t* name = QueryFullProcessImageNameW(program, 0, exe, &n) ? wcsrchr(exe, L'\\') : nullptr;
    CloseHandle(program);
    return name && !_wcsicmp(name, L"\\claude.exe");
}

// the window the owner would take for what is `wanted`: the topmost such one that is no tool and belongs to no other
HWND topWindow(const std::function<bool(HWND)>& wanted) {
    struct Look { const std::function<bool(HWND)>& wanted; HWND found; } look{ wanted, nullptr };
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& look = *reinterpret_cast<Look*>(l);
        if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW || !look.wanted(h)) return TRUE;
        look.found = h;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&look));
    return look.found;
}

bool same(const std::vector<Session>& a, const std::vector<Session>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Session& x, const Session& y) {
        return x.id == y.id && x.project == y.project && x.ask == y.ask && x.state == y.state && x.since == y.since &&
               x.request == y.request && x.canAllow == y.canAllow;
    });
}

}  // namespace

std::wstring timeOfDay(long long ms) {
    const long long ticks = ms * 10000 + 116444736000000000;
    const FILETIME t{ static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32) };
    SYSTEMTIME utc{}, local{};
    FileTimeToSystemTime(&t, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
    wchar_t text[32]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, text, static_cast<int>(std::size(text)));
    return text;
}

struct ClaudeSessions::Impl {
    struct Known {             // a session whose file is there
        File file;             // as last read whole
        Session session;
        long long from = 0;    // the file's since that session.since was made from
        bool shown = false;
    };

    struct Program {           // held open, so that its number is not given to another while we wait on it
        HANDLE handle;
        long long born;
        std::vector<DWORD> line;   // itself and those that started it
    };
    struct Place {             // where a session can be opened
        bool desktop = false;
        std::wstring host;
        std::vector<DWORD> line;
    };

    const std::function<double()> clock;
    const std::function<void()> changed;
    const std::filesystem::path folder;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    std::map<std::wstring, Known> known;   // the worker's alone, as are the next two
    std::map<DWORD, Program> programs;     // by number
    const long long signedIn = signedInAt();
    mutable std::mutex mutex;              // over what follows; never held while the disk is used
    std::vector<Session> sessions;
    std::map<std::string, Place> places;
    Limits limits;
    Reading heard;                         // the newest reading of any session; the worker's alone

    std::thread worker;

    Impl(std::function<double()> c, std::function<void()> ch, std::filesystem::path f)
        : clock(std::move(c)), changed(std::move(ch)), folder(std::move(f)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
    }

    void run() {
        const HANDLE change = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE dir = INVALID_HANDLE_VALUE;   // the watched folder; none while it cannot be had
        OVERLAPPED io{};
        io.hEvent = change;
        alignas(DWORD) char notes[4096];
        const auto arm = [&] {
            return ReadDirectoryChangesW(dir, notes, sizeof notes, FALSE,
                                         FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                                         nullptr, &io, nullptr) != 0;
        };
        const auto drop = [&] {
            CloseHandle(dir);
            dir = INVALID_HANDLE_VALUE;
            ResetEvent(change);
        };
        const auto watch = [&] {
            std::error_code ec;
            std::filesystem::create_directories(folder, ec);
            dir = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY, kShare, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
            if (dir != INVALID_HANDLE_VALUE && !arm()) drop();
            return dir != INVALID_HANDLE_VALUE;
        };
        watch();
        bool first = true;
        for (double due = -Never;;) {   // when to read the folder next
            if (clock() >= due) due = scan(first), first = false;
            HANDLE waits[MAXIMUM_WAIT_OBJECTS] = { stop, change };
            DWORD count = 2;
            // ponytail: past 62 programs at once, the end of one is only noticed at the next news of the folder
            for (const auto& [pid, p] : programs)
                if (count < MAXIMUM_WAIT_OBJECTS) waits[count++] = p.handle;
            DWORD ms = due == Never ? INFINITE : static_cast<DWORD>(std::max(0.0, std::ceil((due - clock()) * 1000)) + 1);
            // the one time anything is polled: the folder is gone and cannot be made, so nothing can tell us when it can
            if (dir == INVALID_HANDLE_VALUE) ms = std::min<DWORD>(ms, 1000);
            const DWORD woke = WaitForMultipleObjects(count, waits, FALSE, ms);
            if (woke == WAIT_OBJECT_0) break;
            if (woke > WAIT_OBJECT_0 + 1 && woke < WAIT_OBJECT_0 + count) due = -Never;   // a program has ended
            if (dir == INVALID_HANDLE_VALUE) {
                if (watch()) due = -Never;
            } else if (woke == WAIT_OBJECT_0 + 1) {
                DWORD bytes = 0;
                const bool good = GetOverlappedResult(dir, &io, &bytes, FALSE);
                if (!good || ours(notes, bytes)) due = -Never;
                // before the folder is read, so nothing falls between. It fails when the folder has been deleted.
                if (!good || !arm()) drop(), watch(), due = -Never;
            }
        }
        if (dir != INVALID_HANDLE_VALUE) {   // the pending read writes into notes and io until it has ended
            DWORD bytes = 0;
            CancelIo(dir);
            GetOverlappedResult(dir, &io, &bytes, TRUE);
            drop();
        }
        CloseHandle(change);
        for (const auto& [pid, p] : programs) CloseHandle(p.handle);
    }

    // Whether the program that wrote a file is still there.
    bool runs(const File& f) {
        auto it = programs.find(f.pid);
        if (it == programs.end()) {
            const HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, f.pid);
            // one that may not be looked at runs, but after a start of Windows the number will be another's
            if (!h) return GetLastError() != ERROR_INVALID_PARAMETER && f.at >= signedIn;
            FILETIME born{}, ended, kernel, user;
            GetProcessTimes(h, &born, &ended, &kernel, &user);
            it = programs.emplace(f.pid, Program{ h, ms1970(born), lineage(f.pid) }).first;
        }
        // one born after the file was written has only the writer's old number
        return WaitForSingleObject(it->second.handle, 0) == WAIT_TIMEOUT && it->second.born <= f.at + 1000;
    }

    // Reads the folder and publishes what it says. Returns when to look again without being told to.
    double scan(bool first) {
        double due = Never;
        std::map<std::wstring, Known> next;
        std::vector<Session> out;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            const auto& path = it->path();
            const bool whole = path.extension() == L".json";
            // at the start, what is left from before goes, a writer's copy (<id>.tmp) too
            const bool left = first && (whole || path.extension() == L".tmp") && writtenAt(path) < signedIn;
            const std::wstring id = path.stem().wstring();
            const auto old = known.find(id);
            Known k = old == known.end() ? Known{} : old->second;
            std::optional<File> f;
            if (whole && (f = read(path, id))) k.file = std::move(*f);
            const bool there = f || (whole && old != known.end());
            // a session goes with its program; one that names none stays as long as its file, until Windows is started again
            if (there && k.file.pid ? !runs(k.file) : left) {
                DeleteFileW(path.c_str());
                continue;
            }
            if (!there) continue;
            if (k.file.limits.at > heard.at) heard = k.file.limits;
            tell(id, k, due);
            if (k.shown) out.push_back(k.session);
            next.emplace(id, std::move(k));
        }
        known = std::move(next);
        std::erase_if(programs, [&](const auto& p) {
            const bool wanted = std::any_of(known.begin(), known.end(), [&](const auto& k) { return k.second.file.pid == p.first; });
            if (!wanted) CloseHandle(p.second.handle);
            return !wanted;
        });
        std::map<std::string, Place> where;
        for (const auto& [id, k] : known) {
            const auto p = programs.find(k.file.pid);
            where[winrt::to_string(id)] = { k.file.desktop, k.file.host, p == programs.end() ? std::vector<DWORD>() : p->second.line };
        }
        // a window whose end has passed says nothing any more; the folder is read again when one does
        const long long wall = wallMs();
        const auto current = [&](double percent, long long end) {
            if (percent < 0 || end <= wall) return -1.f;
            due = std::min(due, clock() + (end - wall) / 1000.0);
            return static_cast<float>(percent);
        };
        Limits used{ current(heard.hours, heard.hoursEnd), current(heard.week, heard.weekEnd), {} };
        if (used.hours >= 0) used.until = timeOfDay(heard.hoursEnd);
        {
            std::lock_guard lock(mutex);
            places = std::move(where);
            if (same(sessions, out) && used.hours == limits.hours && used.week == limits.week && used.until == limits.until) return due;
            sessions = std::move(out);
            limits = std::move(used);
        }
        changed();
        return due;
    }

    // What the island is to see of it. `due` comes closer for a finish that is not yet a second old.
    void tell(const std::wstring& id, Known& k, double& due) {
        const File& f = k.file;
        const double now = clock();
        const double began = now - std::max(0.0, (wallMs() - f.since) / 1000.0);
        bool shown = true;
        ClaudeState state = ClaudeState::Working;
        if (f.status == L"waiting") state = ClaudeState::Needs;
        else if (f.status == L"idle") {
            if (!f.finished) shown = false;
            else if (now >= began + 1) state = ClaudeState::Done;
            // Claude is idle for a few ms between two pieces of work: until the second is up, it is still working
            else shown = k.shown, due = std::min(due, began + 1);
        } else shown = f.status == L"busy";
        // since stays while the state does: work goes on through such a moment, but a new wait or finish has its own
        if (!(k.shown && k.session.state == state && (state == ClaudeState::Working || k.from == f.since)))
            k.session.since = began, k.from = f.since;
        k.shown = shown;
        k.session.id = winrt::to_string(id);
        k.session.state = state;
        k.session.project = f.project;
        k.session.ask.clear();
        if (state == ClaudeState::Done) k.session.ask = f.answer;
        if (state != ClaudeState::Needs) return;
        if (f.asks < 2) k.session.ask = f.ask;
        else k.session.ask = std::to_wstring(f.asks) + L" questions are waiting." + (f.ask.empty() ? L"" : L" First: " + f.ask);
    }
};

ClaudeSessions::ClaudeSessions(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder)
    : d(std::make_unique<Impl>(std::move(clock), std::move(changed), std::move(folder))) {}
ClaudeSessions::~ClaudeSessions() = default;

std::vector<Session> ClaudeSessions::now() const {
    std::lock_guard lock(d->mutex);
    return d->sessions;
}

Limits ClaudeSessions::limits() const {
    std::lock_guard lock(d->mutex);
    return d->limits;
}

ClaudeSessions::Way ClaudeSessions::way(const std::string& id) const {
    Impl::Place place;
    {
        std::lock_guard lock(d->mutex);
        const auto it = d->places.find(id);
        if (it == d->places.end()) return {};
        place = it->second;
    }
    Way way;
    if (place.desktop && !place.host.empty()) way.link = L"claude://code/continue?session=" + place.host;
    for (const DWORD pid : place.line)
        if ((way.window = topWindow([pid](HWND h) { return programOf(h) == pid; }))) break;
    // the add-on may have no pid for a desktop session: the app's window is then the one
    if (!way.window && place.desktop) way.window = topWindow(claudeApp);
    return way;
}

void ClaudeSessions::open(const std::string& id) {
    // the shell can take long to answer, and the island draws on this thread
    std::thread([to = way(id)] {
        bool opened = false;
        if (!to.link.empty()) {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            SHELLEXECUTEINFOW go{ sizeof go };
            go.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;   // the thread ends at once; no error box, ever
            go.lpFile = to.link.c_str();
            go.nShow = SW_SHOWNORMAL;
            AllowSetForegroundWindow(ASFW_ANY);                   // the click was ours: pass that on to who answers
            opened = ShellExecuteExW(&go) != 0;
            if (SUCCEEDED(com)) CoUninitialize();
        }
        if (!opened && to.window) {
            if (IsIconic(to.window)) ShowWindowAsync(to.window, SW_RESTORE);
            SetForegroundWindow(to.window);
        }
    }).detach();
}
