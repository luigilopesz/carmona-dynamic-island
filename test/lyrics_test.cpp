// The lyrics, as tests, against a small server of our own on 127.0.0.1. Every song, artist and line of text here is
// invented. One line per check, exit code 1 on any failure. The real service is never asked: WinHttpConnect refuses
// every other host.
#include "../src/lyrics.h"
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace fs = std::filesystem;

namespace {

// The groups of checks run side by side, each with its own server and folder: nearly all of their time is waiting.
std::atomic<int> failures{ 0 };
thread_local const char* group = "";
void check(bool ok, const std::string& what) {
    printf("%s %s: %s\n", ok ? "ok  " : "FAIL", group, what.c_str());
    fflush(stdout);
    failures += !ok;
}
double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
void pause(double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); }
template <class F> bool until(F&& true_, double most = 3) {
    for (const double end = seconds() + most; !true_(); pause(.002))
        if (seconds() > end) return false;
    return true;
}

// ---------------------------------------------------------------- the guard

// Points this program's imports of a function somewhere else and returns where they pointed before; nothing: it has none.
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
    return first;
}

std::atomic<int> strayHosts{ 0 };
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"127.0.0.1")) { ++strayHosts; return nullptr; }
    return realConnect(session, host, port, reserved);
}

// ---------------------------------------------------------------- a small server

struct Request {
    std::string kind, head, path, query;   // head: the request line and every header
    double at = 0;
};
struct Answer {
    int status = 200;
    std::string body, headers;   // headers: whole lines, each with its \r\n
    double wait = 0;             // seconds before it is sent
    int cut = 0;                 // 1: closed with nothing sent; 2: closed in the middle of the body
};

struct Server {
    std::function<Answer(const Request&)> handle;
    SOCKET listener = INVALID_SOCKET;
    unsigned short port = 0;
    std::mutex mutex;                    // over the next two
    std::vector<Request> log;
    double last = 0;                     // when something last came or went
    std::atomic<int> busy{ 0 }, tls{ 0 };
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread acceptor;

    explicit Server(std::function<Answer(const Request&)> h) : handle(std::move(h)) {
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 64);
        getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n);
        port = ntohs(a.sin_port);
        acceptor = std::thread([this] {
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                ++busy;
                std::thread([this, s] {
                    serve(s);
                    closesocket(s);
                    --busy;
                }).detach();
            }
        });
    }
    ~Server() {
        SetEvent(quit);
        closesocket(listener);
        acceptor.join();
        until([this] { return !busy; }, 10);
        CloseHandle(quit);
    }

    void serve(SOCKET s) {
        const DWORD patience = 3000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&patience), sizeof patience);
        std::string in;
        char buffer[4096];
        size_t end = std::string::npos;
        while ((end = in.find("\r\n\r\n")) == std::string::npos) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
            if (in[0] == 0x16) { ++tls; return; }   // the start of a TLS handshake: we speak none
        }
        Request r;
        r.head = in.substr(0, end + 2);
        const size_t space = r.head.find(' ');
        const std::string target = r.head.substr(space + 1, r.head.find(' ', space + 1) - space - 1);
        const size_t q = target.find('?');
        r.path = target.substr(0, q);
        r.query = q == std::string::npos ? "" : target.substr(q + 1);
        r.kind = r.path == "/api/search"                          ? (r.query.starts_with("q=") ? "words" : "search")
                 : r.path != "/api/get"                           ? "other"
                 : r.query.find("&album_name=") != std::string::npos ? "album"
                                                                     : "plain";
        r.at = seconds();
        { const std::lock_guard lock(mutex); log.push_back(r); last = r.at; }
        const Answer a = handle(r);
        if (a.wait > 0 && WaitForSingleObject(quit, static_cast<DWORD>(a.wait * 1000)) == WAIT_OBJECT_0) return;
        if (a.cut != 1) {
            std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\n" + a.headers + "Content-Length: " +
                              std::to_string(a.body.size()) + "\r\nConnection: close\r\n\r\n";
            out += a.cut == 2 ? a.body.substr(0, a.body.size() / 2) : a.body;
            for (size_t sent = 0; sent < out.size();) {
                const int n = send(s, out.data() + sent, static_cast<int>(out.size() - sent), 0);
                if (n <= 0) break;
                sent += n;
            }
            shutdown(s, SD_SEND);
        }
        const std::lock_guard lock(mutex);
        last = seconds();
    }

    std::vector<Request> all() {
        const std::lock_guard lock(mutex);
        return log;
    }
    // nothing has come or gone for this long, counted from now at the earliest
    bool rests(double window) {
        const double from = seconds();
        return until([&] {
            const std::lock_guard lock(mutex);
            return !busy && seconds() - std::max(last, from) >= window;
        }, 6);
    }
};

// ---------------------------------------------------------------- the made-up service

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out + "\"";
}

struct Record {
    std::string synced = "[00:01.00] a line";   // empty: null
    std::string artist = "The Tin Choir", title = "Paper Boats";
    double duration = 200;
    bool instrumental = false;
    std::string json() const {
        return "{\"id\":7,\"trackName\":" + quoted(title) + ",\"artistName\":" + quoted(artist) +
               ",\"albumName\":\"Kettle Songs\",\"duration\":" + std::to_string(duration) +
               ",\"instrumental\":" + (instrumental ? "true" : "false") +
               ",\"plainLyrics\":null,\"syncedLyrics\":" + (synced.empty() ? "null" : quoted(synced)) + "}";
    }
};
Answer found(const std::string& synced) { return { 200, Record{ synced }.json() }; }
Answer list(const std::vector<Record>& records) {
    std::string out = "[";
    for (const Record& r : records) out += (out.size() > 1 ? "," : "") + r.json();
    return { 200, out + "]" };
}
const Answer kNone{ 404, "{\"code\":404,\"name\":\"TrackNotFound\"}" };

std::string decoded(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '%' && i + 2 < s.size()) out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)), i += 2;
        else out += s[i];
    return out;
}
// the parameters of a query, decoded; one given twice is noted as such
std::map<std::string, std::string> parameters(const std::string& query) {
    std::map<std::string, std::string> out;
    for (size_t at = 0; at < query.size();) {
        const size_t end = std::min(query.find('&', at), query.size());
        const std::string one = query.substr(at, end - at);
        const size_t eq = one.find('=');
        const std::string name = one.substr(0, eq);
        out[out.count(name) ? name + " again" : name] = eq == std::string::npos ? "" : decoded(one.substr(eq + 1));
        at = end + 1;
    }
    return out;
}

// ---------------------------------------------------------------- a Lyrics and everything around it

struct Rig {
    std::mutex mutex;                    // over the answers
    Answer album = kNone, plain = kNone, search{ 200, "[]" }, words{ 200, "[]" };   // words: the search with q=
    std::map<std::string, std::deque<Answer>> next;   // answers to give first, one each
    Server server{ [this](const Request& r) {
        const std::lock_guard lock(mutex);
        if (auto& first = next[r.kind]; !first.empty()) {
            const Answer a = first.front();
            first.pop_front();
            return a;
        }
        return r.kind == "album"  ? album
               : r.kind == "plain"  ? plain
               : r.kind == "search" ? search
               : r.kind == "words"  ? words
                                    : Answer{ 400 };
    } };
    fs::path folder;
    std::atomic<int> changes{ 0 };
    LyricsSetup setup;
    std::unique_ptr<Lyrics> lib;

    explicit Rig(const std::string& name) : folder(fs::absolute(L"build\\lyrics") / name) {
        std::error_code ec;
        fs::remove_all(folder, ec);
        fs::create_directories(folder.parent_path(), ec);
        setup.address = L"http://127.0.0.1:" + std::to_wstring(server.port);
        setup.settle = .05;
        setup.retry = .2;
        setup.timeout = 1;
        setup.quiet = .3, setup.most = .5;
    }
    Rig& start() {
        lib = std::make_unique<Lyrics>(folder, [this] { ++changes; }, setup);
        return *this;
    }
    void song(unsigned id, const std::wstring& title = L"Paper Boats", const std::wstring& artist = L"The Tin Choir",
              const std::wstring& on = L"Kettle Songs", double dur = 200) {
        lib->song(id, title, artist, on, dur);
    }
    // the lyrics of that song once they are there; none after `most` seconds: none
    Lines lines(unsigned id, double most = 2) {
        until([&] { return lib->now(id) != nullptr; }, most);
        const auto got = lib->now(id);
        return got ? *got : Lines{};
    }
    int count(const std::string& kind) {
        const auto log = server.all();
        return static_cast<int>(std::count_if(log.begin(), log.end(), [&](const Request& r) { return r.kind == kind; }));
    }
    // requests of each kind, and nothing else
    bool asked(int withAlbum, int without, int searches, int byWords = 0) {
        const bool ok = count("album") == withAlbum && count("plain") == without && count("search") == searches && count("words") == byWords &&
                        count("other") == 0;
        if (!ok)
            printf("     asked: with album %d, without %d, search %d, by words %d, other %d\n", count("album"), count("plain"), count("search"),
                   count("words"), count("other"));
        return ok;
    }
    // that many requests in all have come, and then nothing more
    bool settled(size_t requests) {
        const bool came = until([&] { return server.all().size() >= requests; });
        return came && server.rests(.3) && server.all().size() == requests;
    }
    // no lyrics for that song, after just these requests
    bool none(unsigned id, int withAlbum, int without, int searches, int byWords = 0) {
        return settled(withAlbum + without + searches + byWords) && asked(withAlbum, without, searches, byWords) && !lib->now(id);
    }
};

bool says(const Lines& lines, const wchar_t* words) {
    return std::any_of(lines.begin(), lines.end(), [&](const Line& l) { return l.words == words; });
}

// ---------------------------------------------------------------- the line being sung

void line_at() {
    const Lines three{ { 1, L"a" }, { 3, L"b" }, { 6, L"c" } };
    check(lineAt(three, 0) == -1 && lineAt(three, .99) == -1, "before the first line: -1");
    check(lineAt(three, 1) == 0 && lineAt(three, 2) == 0 && lineAt(three, 3) == 1 && lineAt(three, 5.9) == 1, "on and between lines");
    check(lineAt(three, 6) == 2 && lineAt(three, 1000) == 2, "on and after the last");
    check(lineAt({}, 5) == -1, "no lines: -1");
}

// ---------------------------------------------------------------- the three steps

void three_steps() {
    Rig r("steps");
    r.album = found("[00:01.00] by the album");
    r.start().song(1, L"One");
    check(says(r.lines(1), L"by the album") && r.changes == 1 && r.server.rests(.2) && r.asked(1, 0, 0),
          "with the album: found, said once, and nothing more asked");
    r.album = kNone, r.plain = found("[00:01.00] without the album");
    r.song(2, L"Two");
    check(says(r.lines(2), L"without the album") && r.server.rests(.2) && r.asked(2, 1, 0), "not with it: found without the album");
    r.plain = kNone, r.search = list({ { "[00:01.00] by the search", "The Tin Choir", "Three" } });
    r.song(3, L"Three");
    check(says(r.lines(3), L"by the search") && r.server.rests(.2) && r.asked(3, 3, 1), "nor without: found by the search");
    r.album = { 200, Record{ "" }.json() }, r.plain = found("[00:01.00] the other record");
    r.song(4, L"Four");
    check(says(r.lines(4), L"the other record"), "a record without timed lyrics is not the end: the next step is taken");
    r.album = kNone, r.plain = kNone, r.search = { 200, "[]" };
    r.song(5, L"Five");
    check(r.none(5, 5, 6, 2, 1), "no step finds it: none, after all five");
    r.song(6, L"Six", L"The Tin Choir", L"");
    check(r.none(6, 5, 8, 3, 2), "without an album there are four steps");
    r.album = { 200, Record{ "[00:01.00] no words", "The Tin Choir", "Seven", 200, true }.json() }, r.plain = found("[00:01.00] the sung one");
    r.song(7, L"Seven");
    check(says(r.lines(7), L"the sung one"), "an answer said to be without words is not shown, and not the end: the next step is taken");
    r.plain = kNone, r.album = kNone, r.search = list({ { "[00:01.00] by another", "Ode Parlour", "Eight" } });
    r.words = list({ { "[00:01.00] by the words", "Mira Vell & The Tin Choir", "Eight" } });
    r.song(8, L"Eight - From the Film");
    check(says(r.lines(8), L"by the words") && r.server.rests(.2) && r.asked(7, 11, 4, 3),
          "a search that finds nothing is followed by one by the words of title and artist");
    r.next["plain"] = { kNone, found("[00:01.00] by the longer length") };
    r.song(9, L"Nine");
    check(says(r.lines(9), L"by the longer length") && r.server.rests(.2) && r.asked(8, 13, 4, 3) &&
              parameters(r.server.all().back().query)["duration"] == "203",
          "3 s short: found by the third request, which asks with 3 s more");
}

void matching() {
    Rig r("matching");
    const std::string t = "Paper Boats";
    const Record wrong[] = {
        { "[00:01.00] another artist", "Ode Parlour", t },
        { "[00:01.00] longer", "The Tin Choir", t, 211 },
        { "[00:01.00] shorter", "The Tin Choir", t, 189 },
        { "[00:01.00] another title", "The Tin Choir", "Paper Boats at Night" },
        { "", "The Tin Choir", t },
    };
    r.search = list({ wrong[0], wrong[1], wrong[2], wrong[3], wrong[4] });
    r.start().song(1);
    check(r.none(1, 1, 2, 1, 1), "another artist, length or title, or no timed lyrics: none");
    r.search = list({ wrong[0], wrong[1], wrong[3], wrong[4], { "[00:01.00] the right one", "the tin CHOIR", "paper BOATS", 209 } });
    r.song(2, L"Paper Boats", L"The Tin Choir", L"Kettle Songs", 200);
    r.song(3, L"Paper Boats", L"The Tin Choir", L"Other Album", 200);
    check(says(r.lines(3), L"the right one"), "the record that fits, in any letter case, 9 s off");
    r.search = list({ { "[00:01.00] under both names", "The Tin Choir, Mira Vell", t } });
    r.song(4, L"Paper Boats", L"The Tin Choir", L"Third Album", 200);
    check(says(r.lines(4), L"under both names"), "a record that names more artists fits by its first");

    unsigned id = 4;
    // whether a search's one record is taken for the song of this title and artist
    const auto fits = [&](const wchar_t* title, const wchar_t* artist, const Record& record) {
        { const std::lock_guard lock(r.mutex); r.search = list({ record }); }
        r.song(++id, title, artist, std::to_wstring(id));   // an album of its own: nothing comes from the folder
        until([&] { return !r.lib->coming(id); });
        return r.lib->now(id) != nullptr;
    };
    const std::string x = "[00:01.00] x", choir = "The Tin Choir";
    check(fits(L"Caf\u00e9 Rain, Don't Stop!", L"Mir\u00e1 Vell", { x, "mira vell.", "CAFE  RAIN dont stop \xe2\x99\xaa" }) &&
              fits(L"Salt Road - Live", L"The Tin Choir", { x, choir, "Salt Road [live]" }) &&
              fits(L"Salt Road (feat. Mira Vell)", L"The Tin Choir", { x, choir, "Salt Road (feat\xe2\x80\xa4 Mira Vell)" }),
          "the same words are the same name: case, accents, punctuation, symbols and spaces aside");
    const std::string road = "Salt Road";
    bool joined = true;
    for (const char* both : { "Ode Parlour, Mira Vell", "Ode Parlour;Mira Vell", "Ode Parlour/Mira Vell", "Ode Parlour & Mira Vell",
                              "Ode Parlour + Mira Vell", "Ode Parlour (feat. Mira Vell)", "Ode Parlour ft. Mira Vell", "Ode Parlour x Mira Vell",
                              "Ode Parlour and Mira Vell" })
        joined = joined && fits(L"Salt Road", L"Mira Vell", { x, both, road });
    check(joined && fits(L"Salt Road", L"Mira Vell, Ode Parlour", { x, "Ode Parlour", road }) &&
              fits(L"Salt Road", L"Tin Choir", { x, choir, road }) && fits(L"Salt Road", L"The Tin Choir", { x, "Tin Choir", road }) &&
              fits(L"Salt Road", L"Ro/Nu", { x, "RoNu", road }),
          "one of the record's artists is one of the song's, however they are joined, with or without \"The\"");
    check(!fits(L"Salt Road", L"Al", { x, "Alex Andover", road }) && !fits(L"Salt Road", L"Tin", { x, choir, road }) &&
              !fits(L"Salt Road", L"???", { x, "!!!", road }),
          "a part of a name is not the name, and one of symbols only is not every other one");
    const wchar_t* const tin = L"The Tin Choir";
    check(fits(L"Salt Road (with Mira Vell)", tin, { x, choir, road }) && fits(L"Salt Road - From the Film", tin, { x, choir, road }) &&
              fits(L"Salt Road - Single Version", tin, { x, choir, "Salt Road [Kettle Cut]" }) &&
              fits(L"Salt Road", tin, { x, choir, "Salt Road - Single Version" }) &&
              fits(L"Salt Road - Live", tin, { x, choir, "Salt Road (Live at the Kettle)" }),
          "a title is also taken without its brackets and what stands after \" - \", on either side");
    bool refused = true;
    for (const char* other : { "Live", "Ao Vivo", "Acoustic", "Ac\xc3\xbastico", "Remix", "Demo", "Sped Up", "Slowed", "Instrumental", "Karaoke" })
        refused = refused && !fits(L"Salt Road", tin, { x, choir, road + " - " + other });
    check(refused && !fits(L"Salt Road - Live", tin, { x, choir, road }) && !fits(L"Live and Let Go", tin, { x, choir, "Live and Let Go (live)" }) &&
              !fits(L"(Intro)", tin, { x, choir, "(Outro)" }),
          "another recording is not: live, remix and the like on both sides or on neither");
    check(!fits(L"Salt Road", tin, { x, choir, road, 211 }) && !fits(L"Salt Road", tin, { x, choir, road, 200, true }),
          "11 s off, or said to be without words: not taken from the search");
    r.search = list({ { "[00:01.00] by the bare title", choir, road },
                      { "[00:01.00] by the whole title", choir, "Salt Road (Single Version)", 201.5 } });
    ++id;
    r.song(id, L"Salt Road - Single Version", tin, std::to_wstring(id));
    check(says(r.lines(id), L"by the whole title"), "the same title comes before the bare one");
    r.search = list({ { "[00:01.00] the title, 9 s off", choir, road, 209 },
                      { "[00:01.00] the bare title, as long", choir, "Salt Road (Album Version)" } });
    ++id;
    r.song(id, L"Salt Road", tin, std::to_wstring(id));
    check(says(r.lines(id), L"the bare title, as long"), "but not when its length is far off");
    r.search = list({ { "[00:01.00] further", choir, road, 201.9 }, { "[00:01.00] the nearest", choir, road, 199.5 },
                      { "[00:01.00] further again", choir, road, 198.5 } });
    ++id;
    r.song(id, L"Salt Road", tin, std::to_wstring(id));
    check(says(r.lines(id), L"the nearest"), "of titles that are equally good, the nearest length");
}

// ---------------------------------------------------------------- the rows

void rows() {
    Rig r("rows");
    unsigned id = 0;
    // the lines made of this text; empty: none, and then all three steps have been tried
    const auto read = [&](const std::string& synced) {
        { const std::lock_guard lock(r.mutex); r.album = found(synced); }
        const int searches = r.count("search");
        ++id;
        r.song(id, std::to_wstring(id));
        until([&] { return r.lib->now(id) != nullptr || r.count("search") > searches; });
        r.server.rests(.05);
        const auto got = r.lib->now(id);
        return got ? *got : Lines{};
    };
    const auto are = [](const Lines& got, const Lines& want) {
        return std::equal(got.begin(), got.end(), want.begin(), want.end(),
                          [](const Line& a, const Line& b) { return std::abs(a.at - b.at) < .001 && a.words == b.words; });
    };
    const std::wstring rest = L"\u266A";
    r.start();
    check(are(read("[ar:Nobody]\r\n[ti:Nothing]\r\n[offset:+500]\r\n[00:12.00][00:30.50] sung twice\r\n"
                   "[00:20.00]<00:20.10> word <00:20.60>by  <00:21.00>word<00:21.40> <3 >\r\n[00:25.000]\r\n[00:05.5] early\r\n"
                   "words with no time\r\n[01:02] [softly] no fraction\r\n"),
              { { 0, rest }, { 5, L"early" }, { 11.5, L"sung twice" }, { 19.5, L"word by word <3 >" }, { 24.5, rest },
                { 30, L"sung twice" }, { 61.5, L"[softly] no fraction" } }),
          "several times, tags, word times, CRLF, out of order, breaks and an offset");
    check(are(read("[offset:-1500]\n[00:01.00] later\n"), { { 0, rest }, { 2.5, L"later" } }), "a negative offset: later");
    check(are(read("[00:00.20] at once\n[offset:900]"), { { 0, L"at once" } }), "no time before the start, and no break before a line there");
    check(are(read("[00:0x] bad\n[00:02.00] good"), { { 0, rest }, { 2, L"good" } }), "a row with a broken time is left out");
    check(read("[00:99.00] a\n[aa:bb.cc] b\n[99999999999999999999:00] c\n[00:01.00 d\n[-1:05] e\n[00:nan] f\n[] g\n[\n").empty(),
          "broken times only: none");
    check(read("[00:01.00]\n[00:02.00]   \n").empty(), "breaks only: none");
    check(read("plain words\nand more\n").empty(), "no times at all: none");

    std::string many;
    for (int i = 0; i < 2500; ++i) many += "[0" + std::to_string(i / 600) + ":" + std::to_string(i / 10 % 60) + ".00] w\n";
    check(read(many).size() == 2000, "2000 lines at most");
    std::string times;
    for (int i = 0; i < 3000; ++i) times += "[00:01.00]";
    check(read(times + " x").size() == 2000, "also from one row");
    Lines got = read("[00:00.00] " + std::string(400, 'a'));
    check(got.size() == 1 && got[0].words.size() == 300, "300 characters a line at most");
    got = read("[00:00.00] " + std::string(299, 'a') + "\xf0\x9f\x8e\xb5");
    check(got.size() == 1 && got[0].words == std::wstring(299, L'a'), "and no half of a character at the end");
    const double from = seconds();
    got = read("[00:00.00] " + std::string(400000, '<') + ">\n[00:01.00]" + std::string(400000, '[') + "]");
    check(got.size() == 2 && seconds() - from < 1.5, "a row made to be slow to read is read quickly");
}

// ---------------------------------------------------------------- the folder

std::vector<fs::path> files(const fs::path& in) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& one : fs::directory_iterator(in, ec)) out.push_back(one.path());
    return out;
}
void age(const fs::path& folder, int days) {
    for (const auto& one : files(folder)) fs::last_write_time(one, fs::last_write_time(one) - std::chrono::hours(24 * days));
}

void kept() {
    Rig r("folder");
    r.album = found("[00:01.00] kept line");
    r.start().song(1, L"Kept Song");
    check(says(r.lines(1), L"kept line"), "     (asked and found)");
    const auto names = files(r.folder);
    check(names.size() == 1 && names[0].filename().wstring().size() == 32 &&
              names[0].filename().wstring().find_first_not_of(L"0123456789abcdef") == std::wstring::npos,
          "one file for the song, named by a hash, and no temporary one left");

    const auto again = [&](const wchar_t* title, double settle) {
        r.lib.reset();
        r.setup.settle = settle;
        r.start().song(1, title);
    };
    double from = seconds();
    again(L"Kept Song", 30);
    check(says(r.lines(1), L"kept line") && seconds() - from < .5 && r.changes == 2 && r.asked(1, 0, 0),
          "the second time: from the folder, at once and without a request");

    r.album = kNone;
    again(L"Silent Song", .05);
    check(r.none(1, 2, 2, 1, 1), "     (nothing found)");
    age(r.folder, 6);
    again(L"Silent Song", .05);
    check(r.server.rests(.3) && r.asked(2, 2, 1, 1) && !r.lib->now(1), "none is kept too, for 6 days");
    age(r.folder, 2);
    again(L"Silent Song", .05);
    check(r.none(1, 3, 4, 2, 2), "and asked again after 7");
    again(L"Kept Song", 30);
    check(says(r.lines(1), L"kept line") && r.asked(3, 4, 2, 2), "lyrics are kept for longer");

    r.lib.reset();
    fs::create_directories(r.folder);
    for (const int days : { 1, 2, 3 }) {
        const fs::path filler = r.folder / std::to_wstring(days);
        std::ofstream{ filler };
        fs::resize_file(filler, 7'000'000);
        fs::last_write_time(filler, fs::file_time_type::clock::now() - std::chrono::hours(24 * 30 + 24 * days));
    }
    r.album = found("[00:01.00] newest line");
    again(L"Newest Song", .05);
    check(says(r.lines(1), L"newest line"), "     (one more)");
    uintmax_t total = 0;
    for (const auto& one : files(r.folder)) total += fs::file_size(one);
    check(total < 20'000'000 && !fs::exists(r.folder / L"3") && fs::exists(r.folder / L"2") && fs::exists(r.folder / L"1"),
          "over 20 MB: the oldest goes, and only as many as needed");
    again(L"Newest Song", 30);
    check(says(r.lines(1), L"newest line") && r.asked(4, 4, 2, 2), "the new one stays");
}

void no_folder() {
    Rig r("unwritable");
    std::ofstream{ r.folder };   // a file where the folder should be
    r.album = found("[00:01.00] shown all the same");
    r.start().song(1);
    check(says(r.lines(1), L"shown all the same"), "a folder that cannot be written: the lyrics are shown all the same");
}

// ---------------------------------------------------------------- the song changing

void pieces() {
    Rig r("pieces");
    r.setup.settle = .3;
    r.album = found("[00:01.00] a line");
    r.start().song(1, L"Old Song");
    check(!r.lines(1).empty(), "     (the first song)");
    // as Windows reports the next one: the length first, then the title, and then the same again and again
    r.song(1, L"Old Song", L"The Tin Choir", L"Kettle Songs", 180);
    pause(.1);
    for (int i = 0; i < 12; ++i, pause(.05)) r.song(2, L"New Song", L"The Tin Choir", L"Kettle Songs", 180 + i * .01);
    check(r.lib->now(2) != nullptr && !r.lib->now(1), "the same song reported again does not put the request off");
    check(r.settled(2) && r.asked(2, 0, 0), "a song change in pieces costs one request");
    r.song(3, L"A Title", L"", L"Kettle Songs", 200);
    pause(.4);
    r.song(4, L"A Title", L"The Tin Choir", L"Kettle Songs", 0);
    pause(.4);
    r.song(5, L"", L"The Tin Choir", L"Kettle Songs", 200);
    pause(.4);
    check(r.server.all().size() == 2 && !r.lib->now(5), "without a title, an artist or a length: no request");
}

void late() {
    Rig r("late");
    r.album = found("[00:01.00] of the first song");
    r.album.wait = .3;
    r.start().song(1, L"First Song");
    check(until([&] { return r.count("album") == 1; }), "     (asked)");
    { const std::lock_guard lock(r.mutex); r.album = kNone; }
    r.song(2, L"Second Song");
    bool wrong = false;
    until([&] { wrong |= r.lib->now(1) || r.lib->now(2); return r.count("search") == 1; });
    check(!wrong && r.none(2, 2, 2, 1, 1) && r.changes == 0, "the answer for the last song never shows for the next");
}

// ---------------------------------------------------------------- trouble

void no_answer() {
    Answer closed, half = found("[00:01.00] half of it"), slow = found("[00:01.00] too late");
    closed.cut = 1, half.cut = 2, slow.wait = 2;
    const std::pair<const char*, Answer> cases[] = { { "500", { 500 } },          { "502", { 502, "<html>bad gateway</html>" } },
                                                     { "503", { 503 } },          { "closed without an answer", closed },
                                                     { "cut in the middle", half }, { "too slow", slow } };
    for (const auto& [what, bad] : cases) {
        Rig r("trouble");
        r.setup.timeout = .3;
        r.next["album"] = { bad };
        r.album = found("[00:01.00] the second try");
        r.start().song(1);
        const bool there = says(r.lines(1), L"the second try");
        const auto log = r.server.all();
        check(there && r.asked(2, 0, 0) && log[1].at - log[0].at >= r.setup.retry - .03, std::string(what) + ": one more try, after the wait");
    }
    {
        Rig r("trouble-twice");
        r.next["album"] = { { 500 }, half };
        r.album = found("[00:01.00] played again");
        r.start().song(1);
        check(r.none(1, 2, 0, 0), "twice: left alone");
        r.song(2, L"Other Song");
        check(!r.lines(2).empty(), "     (another song)");
        r.song(3);
        check(says(r.lines(3), L"played again") && r.asked(4, 0, 0), "and asked again when it is played again: not kept as none");
    }
    {
        Rig r("trouble-steps");
        r.next["album"] = { { 500 }, kNone };
        r.next["plain"] = { { 500 } };
        r.start().song(1);
        check(r.none(1, 2, 1, 0), "one more try for a song, not for each of its steps");
    }
    {
        Rig r("trouble-words");
        r.words = list({ { "[00:01.00] after the wait" } });
        r.next["words"] = { { 429, "", "Retry-After: 1\r\n" } };
        r.start().song(1);
        const bool there = says(r.lines(1), L"after the wait");
        const auto log = r.server.all();
        check(there && r.asked(1, 2, 1, 2) && log[5].at - log[4].at >= r.setup.most - .03,
              "the search by words waits and tries again like the others");
    }
    for (const auto& [what, bad] : { std::pair<const char*, Answer>{ "a redirect", { 302, "", "Location: /api/get?moved=1\r\n" } },
                                     { "a 400", { 400, "{}" } } }) {
        Rig r("refused");
        r.next["album"] = { bad };
        r.album = found("[00:01.00] played again");
        r.start().song(1);
        check(r.none(1, 1, 0, 0), std::string(what) + ": one request, none followed and no other step");
        r.song(2, L"Other Song");
        r.lines(2);
        r.song(3);
        check(!r.lines(3).empty(), "     and not kept as none");
    }
}

void retry_after() {
    for (const int status : { 429, 503 }) {
        Rig r("retry-" + std::to_string(status));
        r.setup.most = 5;
        r.next["album"] = { { status, "", "Retry-After: 1\r\n" } };
        r.album = found("[00:01.00] after the wait");
        r.start().song(1, L"Held Song");
        check(until([&] { return r.count("album") == 1; }), "     (asked)");
        pause(.1);
        r.song(2, L"Next Song");
        const bool there = says(r.lines(2), L"after the wait");
        const auto log = r.server.all();
        check(there && r.asked(2, 0, 0) && log[1].at - log[0].at >= .97, std::to_string(status) + " holds back the next song too");
    }
    struct Case { const char* after; double wait; const char* what; };
    for (const Case& c : { Case{ "", .3, "a 429 that names no wait" }, Case{ "Retry-After: soon\r\n", .3, "one that names no number" },
                           Case{ "Retry-After: 99999999999999999999\r\n", .5, "a wait longer than believed" } }) {
        Rig r("retry-" + std::to_string(strlen(c.after)));
        r.album = found("[00:01.00] already kept");
        r.start().song(1, L"Kept Song");
        r.lines(1);
        r.next["album"] = { { 429, "", c.after } };
        r.album = found("[00:01.00] after the wait");
        r.song(2, L"Held Song");
        check(until([&] { return r.count("album") == 2; }), "     (asked)");
        pause(.05);
        const double from = seconds();
        r.song(3, L"Kept Song");
        check(says(r.lines(3), L"already kept") && seconds() - from < .15, "     a kept song is there during the wait");
        r.song(4, L"Held Song");
        const bool there = says(r.lines(4), L"after the wait");
        const auto log = r.server.all();
        const double waited = log.size() == 3 ? log[2].at - log[1].at : 0;
        check(there && waited >= c.wait - .03 && waited < c.wait + .25, std::string(c.what) + ": waited for");
    }
    {
        Rig r("retry-always");
        r.album = { 429, "", "Retry-After: 0\r\n" };
        r.start().song(1);
        check(r.none(1, 2, 0, 0), "429 again: the song is left alone");
    }
}

// ---------------------------------------------------------------- what comes in is not trusted

void untrusted() {
    Rig r("untrusted");
    r.start();
    unsigned id = 0;
    // the lines made of this answer to the first step; the other steps find nothing
    const auto read = [&](const std::string& body) {
        { const std::lock_guard lock(r.mutex); r.album = { 200, body }; }
        const int searches = r.count("search");
        ++id;
        r.song(id, std::to_wstring(id));
        until([&] { return r.lib->now(id) != nullptr || r.count("search") > searches; });
        r.server.rests(.02);
        return r.lib->now(id) != nullptr;
    };
    const std::string good = Record{}.json();
    const auto padded = [&](size_t size) { return "{\"pad\":\"" + std::string(size - good.size() - 9, 'p') + "\"," + good.substr(1); };
    check(read(padded(1 << 20)), "an answer of 1 MB is read");
    check(!read(padded((1 << 20) + 1)), "a larger one is not");
    const std::pair<const char*, std::string> bad[] = {
        { "nothing", "" }, { "no JSON", "<html>" }, { "cut off", good.substr(0, good.size() - 2) }, { "null", "null" }, { "a list", "[1]" },
        { "lyrics that are a number", "{\"syncedLyrics\":7}" }, { "no UTF-8", "{\"syncedLyrics\":\"\xff\xfe\"}" },
        { "a deep nest", std::string(400000, '[') }, { "a deep nest, closed", std::string(500000, '[') + std::string(500000, ']') } };
    for (const auto& [what, body] : bad) check(!read(body), std::string("an answer with ") + what + ": none");
    check(read(good), "and after all that a good one is read");
    const std::string odd = "[null,1,\"x\",[],{},{\"syncedLyrics\":\"[00:01.00] x\",\"duration\":\"200\"},"
                            "{\"syncedLyrics\":\"[00:01.00] x\",\"duration\":200,\"artistName\":5,\"trackName\":[]}]";
    { const std::lock_guard lock(r.mutex); r.album = kNone; r.search = { 200, odd }; }
    r.song(++id, L"Odd Search");
    check(r.server.rests(.3) && !r.lib->now(id), "a list of odd records: none");
    { const std::lock_guard lock(r.mutex); r.search = list({ { "[00:01.00] x", "The Tin Choir", std::string(400000, '(') } }); }
    const int searches = r.count("search");
    r.song(++id, L"Endless Title");
    until([&] { return r.count("search") > searches; });
    r.server.rests(.05);
    { const std::lock_guard lock(r.mutex); r.album = found("[00:01.00] the next one"); }
    r.song(++id, L"The Next One");
    check(says(r.lines(id, 1.5), L"the next one"), "a title made to be slow to clean holds nothing up");
}

// ---------------------------------------------------------------- the end, and the address

void ending() {
    const auto ends = [](Rig& r, const std::string& during) {
        const double from = seconds();
        r.lib.reset();
        const double took = seconds() - from;
        const int changes = r.changes;
        const size_t asked = r.server.all().size();
        pause(.1);
        check(took < .5 && r.changes == changes && r.server.all().size() == asked,
              "the end " + during + " takes " + std::to_string(static_cast<int>(took * 1000)) + " ms, and nothing after it");
    };
    {
        Rig r("end-request");
        r.setup.timeout = 10;
        r.album.wait = 4;
        r.start().song(1);
        check(until([&] { return r.count("album") == 1; }), "     (asking)");
        ends(r, "during a hanging request");
    }
    {
        Rig r("end-settle");
        r.setup.settle = 30;
        r.start().song(1);
        pause(.05);
        ends(r, "before a song is asked about");
    }
    {
        Rig r("end-quiet");
        r.setup.most = 100;
        r.album = { 429, "", "Retry-After: 100\r\n" };
        r.start().song(1);
        check(until([&] { return r.count("album") == 1; }), "     (told to wait)");
        pause(.05);
        ends(r, "during a wait");
    }
}

void address() {
    const LyricsSetup real;
    check(real.address == L"https://lrclib.net" && real.settle == 1 && real.retry == 5 && real.timeout == 10 && real.quiet == 60 && real.most == 86400,
          "as they stand, the address and the waits are the real ones");
    Rig r("tls");
    r.setup.address = L"https://127.0.0.1:" + std::to_wstring(r.server.port);
    r.setup.timeout = .5;
    r.start().song(1);
    check(until([&] { return r.server.tls > 0; }) && r.server.rests(.3) && r.server.all().empty(), "an https address is spoken to in TLS only");
}

// ---------------------------------------------------------------- what is sent

// the header names in lower case, with their values
std::map<std::string, std::string> headers(const std::string& head) {
    std::map<std::string, std::string> out;
    for (size_t at = head.find("\r\n") + 2; at < head.size();) {
        const size_t end = head.find("\r\n", at), colon = head.find(':', at);
        std::string name = head.substr(at, colon - at);
        for (char& c : name) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        size_t from = colon + 1;
        while (head[from] == ' ') ++from;
        out[name] = head.substr(from, end - from);
        at = end + 2;
    }
    return out;
}

void sent() {
    Rig r("sent");
    // the first answer tries to set a cookie
    r.next["album"] = { { 404, "", "Set-Cookie: who=you; Path=/\r\n" } };
    r.start().song(1, L"Caf\u00e9 & Rain=1? - 2011 Remaster", L"The Tin Choir, Mira Vell", L"Kettle Songs #2 + more", 200.6);
    check(r.none(1, 1, 2, 1, 1), "     (all five asked)");
    const auto log = r.server.all();
    if (log.size() != 5) return;
    using Map = std::map<std::string, std::string>;
    const std::string title = "Caf\xc3\xa9 & Rain=1? - 2011 Remaster", artists = "The Tin Choir, Mira Vell";
    check(parameters(log[0].query) == Map{ { "track_name", title }, { "artist_name", artists }, { "album_name", "Kettle Songs #2 + more" },
                                           { "duration", "201" } },
          "title, artist, album and whole seconds, and nothing else");
    check(parameters(log[1].query) == Map{ { "track_name", title }, { "artist_name", artists }, { "duration", "201" } },
          "then the same without the album");
    check(parameters(log[2].query) == Map{ { "track_name", title }, { "artist_name", artists }, { "duration", "204" } },
          "then with 3 s more");
    check(parameters(log[3].query) == Map{ { "track_name", "Caf\xc3\xa9 & Rain=1?" }, { "artist_name", "The Tin Choir" } },
          "the search: the clean title and the first artist");
    check(parameters(log[4].query) == Map{ { "q", "Caf\xc3\xa9 & Rain=1? The Tin Choir" } },
          "the search by words: the bare title and the first artist, and nothing else");
    for (const Request& q : log) {
        const auto h = headers(q.head);
        const Map expected{ { "connection", "Keep-Alive" }, { "host", "127.0.0.1:" + std::to_string(r.server.port) },
                            { "user-agent", "DynamicIslandForWindows/1.0" } };
        check(q.head.starts_with("GET /api/") && h == expected, "a GET with our User-Agent, host and no other header (no cookie back)");
    }
    const struct { const wchar_t* title; const char* clean; } names[] = {
        { L"Salt Road (feat. Mira Vell)", "Salt Road" },
        { L"Salt Road [Feat. Mira Vell] - Radio Edit", "Salt Road" },
        { L"Salt Road - Remastered 2009", "Salt Road" },
        { L"Salt Road (2011 Remaster)", "Salt Road" },
        { L"Salt Road - Part 2 - 2011 Remaster", "Salt Road - Part 2" },
        { L"Salt Road (Features of the Land) - Live", "Salt Road (Features of the Land) - Live" },
    };
    unsigned id = 1;
    for (const auto& n : names) {
        r.song(++id, n.title);
        check(r.settled(5 * id), "     (asked)");
        const auto all = r.server.all();
        check(all.size() == 5 * id && all[5 * id - 2].kind == "search" && parameters(all[5 * id - 2].query)["track_name"] == n.clean,
              std::string("title cleaned for the search, case ") + std::to_string(id - 1));
    }
}

}  // namespace

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    // a hang is a failure, not a wait
    std::thread([] {
        pause(25);
        check(false, "the test hung");
        TerminateProcess(GetCurrentProcess(), 2);
    }).detach();
    realConnect = reinterpret_cast<decltype(&WinHttpConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));

    const double started = seconds();
    const std::pair<const char*, void (*)()> groups[] = {
        { "lineAt", line_at },
        { "steps", three_steps },
        { "matching", matching },
        { "sent", sent },
        { "rows", rows },
        { "folder", kept },
        { "no folder", no_folder },
        { "pieces", pieces },
        { "late", late },
        { "no answer", no_answer },
        { "retry after", retry_after },
        { "untrusted", untrusted },
        { "ending", ending },
        { "address", address },
    };
    std::vector<std::thread> running;
    for (const auto& [name, run] : groups)
        running.emplace_back([name, run] {
            group = name;
            run();
        });
    for (std::thread& t : running) t.join();
    group = "all";

    check(strayHosts == 0, "nothing was asked of another host");
    printf("     all of it took %.1f s\n", seconds() - started);
    printf(failures ? "%d FAILED\n" : "all ok\n", failures.load());
    return failures != 0;
}
