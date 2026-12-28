// The "+", as tests, against a small server of our own on 127.0.0.1 with invented songs. One line per check, exit code 1
// on any failure, and no token, code, verifier or song name in any of them.
// Spotify is never asked and no browser is opened: WinHttpConnect refuses every other host and ShellExecuteExW only
// notes what it was given.
#include "../src/library.h"
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include "../src/frame.h"   // KeyLine
#include <bcrypt.h>
#include <dpapi.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <shellapi.h>
#include <timeapi.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ws2_32.lib")

namespace fs = std::filesystem;

namespace {

// The groups of checks run side by side, each with its own server, library and folder: nearly all of their time is waiting.
std::atomic<int> failures{ 0 };
thread_local const char* group = "";
void say(const std::string& line) {
    printf("%s\n", line.c_str());
    fflush(stdout);
}
void check(bool ok, const std::string& what) {
    say(std::string(ok ? "ok   " : "FAIL ") + group + ": " + what);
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
std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }     // ASCII only
std::string narrow(const std::wstring& s) {                                             // ASCII only
    std::string out;
    for (const wchar_t c : s) out += static_cast<char>(c);
    return out;
}

// ---------------------------------------------------------------- the two guards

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

std::atomic<int> strayHosts{ 0 }, deadConnects{ 0 };   // deadConnects: requests started to where nothing listens
std::atomic<int> deadPort{ -1 };
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"127.0.0.1")) { ++strayHosts; return nullptr; }
    if (port == deadPort) ++deadConnects;
    return realConnect(session, host, port, reserved);
}
std::mutex shellMutex;
std::vector<std::wstring> shellAsked;
BOOL WINAPI shellStub(SHELLEXECUTEINFOW* info) {
    const std::lock_guard lock(shellMutex);
    shellAsked.push_back(info->lpFile ? info->lpFile : L"");
    return TRUE;
}

// ---------------------------------------------------------------- a small server

struct Request {
    std::string kind, method, path, query, body, authorization, type, length;
    double at = 0;
};
struct Answer {
    int status = 200;
    std::string body, headers;   // headers: whole lines, each with its \r\n
    double wait = 0;             // seconds before it is sent
    int cut = 0;                 // 1: closed with nothing sent; 2: closed in the middle of the body
};

std::string header(const std::string& head, const char* name) {
    std::string low = head, want = std::string("\r\n") + name + ":";
    for (char& c : low) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    const size_t at = low.find(want);
    if (at == std::string::npos) return {};
    size_t from = at + want.size();
    while (head[from] == ' ') ++from;
    return head.substr(from, head.find("\r\n", from) - from);
}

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
        const std::string head = in.substr(0, end + 2);
        const size_t wanted = end + 4 + atoi(header(head, "content-length").c_str());
        while (in.size() < wanted) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
        }
        Request r;
        r.method = head.substr(0, head.find(' '));
        const std::string target = head.substr(r.method.size() + 1, head.find(' ', r.method.size() + 1) - r.method.size() - 1);
        const size_t q = target.find('?');
        r.path = target.substr(0, q);
        r.query = q == std::string::npos ? "" : target.substr(q + 1);
        r.body = in.substr(end + 4);
        r.authorization = header(head, "authorization");
        r.type = header(head, "content-type");
        r.length = header(head, "content-length");
        r.at = seconds();
        r.kind = r.path == "/api/token" && r.method == "POST" ? "token"
               : r.path == "/v1/me/player/currently-playing" && r.method == "GET" ? "playing"
               : r.path == "/v1/me/library/contains" && r.method == "GET" ? "contains"
               : r.path == "/v1/me/library" && r.method == "PUT" ? "save"
               : r.path == "/v1/me/library" && r.method == "DELETE" ? "remove" : "other";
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

    int count(const std::string& kind) {
        const std::lock_guard lock(mutex);
        return static_cast<int>(std::count_if(log.begin(), log.end(), [&](const Request& r) { return r.kind == kind; }));
    }
    int count() {
        const std::lock_guard lock(mutex);
        return static_cast<int>(log.size());
    }
    std::vector<Request> all(const std::string& kind) {
        const std::lock_guard lock(mutex);
        std::vector<Request> out;
        for (const Request& r : log)
            if (r.kind == kind) out.push_back(r);
        return out;
    }
    void clear() {
        const std::lock_guard lock(mutex);
        log.clear();
    }
    // nothing has come or gone for this long, counted from now at the earliest
    bool rests(double window) {
        const double from = seconds();
        return until([&] {
            const std::lock_guard lock(mutex);
            return !busy && seconds() - std::max(last, from) >= window;
        }, 5);
    }
};

// ---------------------------------------------------------------- the made-up Spotify

struct Track {
    std::string id, name;
    std::vector<std::string> artists;
    std::string by() const {
        std::string out;
        for (const auto& a : artists) out += (out.empty() ? "" : ", ") + a;
        return out;
    }
};
const Track kLanterns{ "3zInventedTrackId00001", "Paper Lanterns", { "The Quiet Harbours", "Mira Vell" } };
const Track kSalt{ "3zInventedTrackId00002", "Salt Road", { "Ode Parlour" } };
const Track kTin{ "3zInventedTrackId00003", "Tin Weather", { "Small Hours Choir" } };
const Track kGlass{ "3zInventedTrackId00004", "Glass Orchard", { "Juno Ashfield" } };

std::string playingJson(const Track& t) {
    std::string artists;
    for (const auto& a : t.artists) artists += std::string(artists.empty() ? "" : ",") + "{\"type\":\"artist\",\"name\":\"" + a + "\"}";
    return "{\"is_playing\":true,\"progress_ms\":41230,\"currently_playing_type\":\"track\",\"item\":{\"type\":\"track\",\"id\":\"" + t.id +
           "\",\"uri\":\"spotify:track:" + t.id + "\",\"name\":\"" + t.name + "\",\"is_local\":false,\"artists\":[" + artists + "]}}";
}

std::string parameter(const std::string& query, const std::string& name) {   // still percent-encoded
    for (size_t at = 0; at < query.size();) {
        const size_t end = std::min(query.find('&', at), query.size());
        if (!query.compare(at, name.size() + 1, name + "=")) return query.substr(at + name.size() + 1, end - at - name.size() - 1);
        at = end + 1;
    }
    return {};
}
std::string decoded(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '%' && i + 2 < s.size()) out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)), i += 2;
        else out += s[i];
    return out;
}
std::string base64url(const unsigned char* data, size_t n) {
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    unsigned bits = 0, held = 0;
    for (size_t i = 0; i < n; ++i)
        for (held = held << 8 | data[i], bits += 8; bits >= 6;) out += table[held >> (bits -= 6) & 63];
    if (bits) out += table[held << (6 - bits) & 63];
    return out;
}
std::string sha256(const std::string& s) {
    unsigned char hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())), static_cast<ULONG>(s.size()), hash, sizeof hash);
    return base64url(hash, sizeof hash);
}

const char* kClient = "0123456789abcdef0123456789abcdef";
const char* kCode = "CODE-invented-1";

struct Spotify {
    std::mutex mutex;
    Track playing, before;
    int lag = 0;                         // the next so many lookups still name `before`
    std::set<std::string> saved;
    std::string access = "AT-invented-1", refresh = "RT-invented-1";
    std::string challenge, redirect;     // of the login under way
    bool rotate = false;                 // every refresh brings a new refresh token
    int serial = 1, expiresIn = 3600;
    bool badVerifier = false;            // a verifier that did not fit, or was not one
    std::map<std::string, std::deque<Answer>> next;   // answers to give instead, one each; nothing is done for them
    std::map<std::string, Answer> always;             // the same, for good
    std::map<std::string, double> slow;               // seconds before the true answer

    std::string tokens(bool withRefresh) {
        return "{\"access_token\":\"" + access + "\",\"token_type\":\"Bearer\",\"expires_in\":" + std::to_string(expiresIn) +
               (withRefresh ? ",\"refresh_token\":\"" + refresh + "\"" : "") + "}";
    }
    bool accepted = true;                // a request has come with `access`
    void expire() {                      // the access token is no longer good: the next refresh brings another
        const std::lock_guard lock(mutex);
        if (!accepted) return;           // twice with nothing between would be a 401 twice: the end of the login
        access = "AT-invented-" + std::to_string(++serial);
        accepted = false;
    }

    Answer answer(const Request& r) {
        const std::lock_guard lock(mutex);
        if (auto& forced = next[r.kind]; !forced.empty()) {
            const Answer a = forced.front();
            forced.pop_front();
            return a;
        }
        if (const auto a = always.find(r.kind); a != always.end()) return a->second;
        Answer a = truth(r);
        if (const auto s = slow.find(r.kind); s != slow.end()) a.wait = s->second;
        return a;
    }
    Answer truth(const Request& r) {
        if (r.kind == "token") {
            const std::string grant = parameter(r.body, "grant_type");
            if (parameter(r.body, "client_id") != kClient) return { 400, "{\"error\":\"invalid_client\"}" };
            if (grant == "refresh_token") {
                if (decoded(parameter(r.body, "refresh_token")) != refresh) return { 400, "{\"error\":\"invalid_grant\"}" };
                if (!rotate) return { 200, tokens(false) };
                refresh = "RT-invented-" + std::to_string(++serial);
                return { 200, tokens(true) };
            }
            const std::string verifier = parameter(r.body, "code_verifier");
            const bool fits = verifier.size() >= 43 && verifier.size() <= 128 && sha256(verifier) == challenge &&
                              verifier.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-~") == std::string::npos;
            badVerifier |= !fits;
            if (grant != "authorization_code" || parameter(r.body, "code") != kCode || decoded(parameter(r.body, "redirect_uri")) != redirect || !fits)
                return { 400, "{\"error\":\"invalid_grant\"}" };
            return { 200, tokens(true) };
        }
        if (r.authorization != "Bearer " + access)
            return { 401, "{\"error\":{\"status\":401,\"message\":\"Missing/invalid/expired access token\"}}" };
        accepted = true;
        if (r.kind == "playing") {
            const Track& t = lag > 0 ? before : playing;
            if (lag > 0) --lag;
            if (t.id.empty()) return { 204 };
            return { 200, playingJson(t) };
        }
        const std::string uri = decoded(parameter(r.query, "uris"));
        if (uri.compare(0, 14, "spotify:track:")) return { 400, "{\"status\":400,\"message\":\"bad uris\"}" };
        const std::string id = uri.substr(14);
        if (r.kind == "contains") return { 200, saved.count(id) ? "[true]" : "[false]" };
        if (r.kind == "save") saved.insert(id);
        else if (r.kind == "remove") saved.erase(id);
        else return { 404 };
        return { 200 };
    }
    bool has(const Track& t) {
        const std::lock_guard lock(mutex);
        return saved.count(t.id) != 0;
    }
};

// ---------------------------------------------------------------- the browser

// One visit to the library's listener: what came back, until it closed.
std::string visit(unsigned short port, const std::string& send_, double patience = 3) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    const DWORD ms = static_cast<DWORD>(patience * 1000);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
    std::string out = "no connection";
    if (!connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) {
        send(s, send_.data(), static_cast<int>(send_.size()), 0);
        out.clear();
        char buffer[1024];
        for (int n; (n = recv(s, buffer, sizeof buffer, 0)) > 0;) out.append(buffer, n);
    }
    closesocket(s);
    return out;
}
std::string get(const std::string& target) { return "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"; }

// ---------------------------------------------------------------- a library and everything around it

void writeFile(const fs::path& to, const std::string& bytes) {
    const HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    if (h == INVALID_HANDLE_VALUE) return check(false, "the test could not write " + to.filename().string());
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr);
    CloseHandle(h);
}
std::string readFile(const fs::path& from) {
    const HANDLE h = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string out(65536, '\0');
    DWORD n = 0;
    ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &n, nullptr);
    CloseHandle(h);
    out.resize(n);
    return out;
}
std::string protect(const std::string& plain) {
    DATA_BLOB in{ static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data())) }, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string sealed(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return sealed;
}
std::string unprotect(const std::string& sealed) {
    DATA_BLOB in{ static_cast<DWORD>(sealed.size()), reinterpret_cast<BYTE*>(const_cast<char*>(sealed.data())) }, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "cannot be decrypted";
    std::string plain(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return plain;
}

struct Rig {
    Spotify spotify;
    Server server{ [this](const Request& r) { return spotify.answer(r); } };
    fs::path folder;
    std::atomic<unsigned> changes{ 0 };
    std::mutex mutex;                    // over opened
    std::vector<std::wstring> opened;    // the pages asked for
    LibrarySetup setup;
    std::unique_ptr<Library> lib;

    // `clientId`: what the file says; empty: no file. `loggedIn`: a login is there from before.
    Rig(const std::string& name, bool loggedIn = false, const std::string& clientId = kClient) : folder(fs::absolute(L"build\\library") / name) {
        std::error_code ec;
        fs::remove_all(folder, ec);
        fs::create_directories(folder, ec);
        if (!clientId.empty()) writeFile(folder / L"spotify-client-id.txt", clientId);
        if (loggedIn) writeFile(folder / L"spotify-login.bin", protect(spotify.refresh));
        setup.accounts = setup.api = L"http://127.0.0.1:" + std::to_wstring(server.port);
        setup.open = [this](const std::wstring& url) {
            const std::lock_guard lock(mutex);
            opened.push_back(url);
        };
        setup.port = 0;                  // any free one
        setup.settle = .03;
        setup.again[0] = .05, setup.again[1] = .1;
        setup.retry = .15;
        setup.timeout = 1;
        setup.quiet = .3, setup.most = .5;
        setup.login = 5, setup.visit = .25;
    }
    ~Rig() { lib.reset(); }

    Rig& start() {
        lib = std::make_unique<Library>(folder, [this] { ++changes; }, setup);
        return *this;
    }
    bool becomes(Saved s, double most = 3) {
        return until([&] { return lib->now() == s; }, most);
    }
    // the song Windows reports, which Spotify plays
    void song(unsigned id, const Track& t) {
        { const std::lock_guard lock(spotify.mutex); spotify.playing = t; }
        lib->song(id, wide(t.name), wide(t.by()));
    }
    bool rests(double window = .25) { return server.rests(window); }
    size_t pages() {
        const std::lock_guard lock(mutex);
        return opened.size();
    }
    std::string page(size_t i = 0) {
        const std::lock_guard lock(mutex);
        return i < opened.size() ? narrow(opened[i]) : "";
    }
    fs::path login() const { return folder / L"spotify-login.bin"; }
    // requests of each kind: token, playing, contains, save, remove
    bool asked(int token, int playing, int contains, int save = 0, int remove = 0) {
        const bool ok = server.count("token") == token && server.count("playing") == playing && server.count("contains") == contains &&
                        server.count("save") == save && server.count("remove") == remove && server.count("other") == 0;
        if (!ok)
            printf("     asked: token %d, playing %d, contains %d, save %d, remove %d, other %d\n", server.count("token"), server.count("playing"),
                   server.count("contains"), server.count("save"), server.count("remove"), server.count("other"));
        return ok;
    }
};

// ---------------------------------------------------------------- client id

void client_id() {
    {
        Rig r("no-id", false, "");
        r.start();
        pause(.1);
        r.song(1, kLanterns);
        pause(.15);
        check(r.lib->now() == Saved::Off && r.server.count() == 0, "no client id: off, and nothing is asked");
        r.lib->click(1);
        pause(.1);
        check(r.lib->now() == Saved::Off && r.pages() == 0, "off: a click does nothing");
        // the owner writes it while the program runs
        writeFile(r.folder / L"spotify-client-id.txt", std::string(kClient) + "\r\n");
        pause(.1);
        check(r.lib->now() == Saved::Off, "the file is not watched");
        r.song(2, kSalt);
        check(r.becomes(Saved::Login), "but read again when a new song comes");
    }
    const std::string good = kClient;
    for (const std::string& bad : { good.substr(1), good + "0", good.substr(1) + "g", "\n" + good, std::string("x"), good + " x", std::string() }) {
        Rig r("bad-id", false, bad);
        if (bad.empty()) writeFile(r.folder / L"spotify-client-id.txt", "");
        r.start();
        pause(.1);
        check(r.lib->now() == Saved::Off, "not 32 hexadecimal characters on the first line: off (" + std::to_string(bad.size()) + " bytes)");
    }
    for (const std::string& fine : { good, "  " + good + " \t\r\nanother line", std::string("0123456789ABCDEF0123456789abcdef\n"), "\xef\xbb\xbf" + good }) {
        Rig r("good-id", false, fine);
        r.start();
        check(r.becomes(Saved::Login) && until([&] { return r.changes > 0; }), "32 of them, spaces around ignored: a login is offered, and said");
    }
}

// ---------------------------------------------------------------- login

// what the page asked for
struct Asked {
    std::string page, client, type, redirect, state, scope, method, challenge;
    unsigned short port = 0;
};
Asked read(const std::string& url) {
    Asked a;
    const size_t q = url.find('?');
    a.page = url.substr(0, q);
    const std::string query = q == std::string::npos ? "" : url.substr(q + 1);
    a.client = parameter(query, "client_id");
    a.type = parameter(query, "response_type");
    a.redirect = decoded(parameter(query, "redirect_uri"));
    a.state = parameter(query, "state");
    a.scope = decoded(parameter(query, "scope"));
    a.method = parameter(query, "code_challenge_method");
    a.challenge = parameter(query, "code_challenge");
    if (a.redirect.starts_with("http://127.0.0.1:")) a.port = static_cast<unsigned short>(atoi(a.redirect.c_str() + 17));
    return a;
}
// the page opened after the first `before`: Spotify notes what it asked for
Asked opened(Rig& r, size_t before) {
    if (!until([&] { return r.pages() > before; })) return {};
    const Asked a = read(r.page(before));
    const std::lock_guard lock(r.spotify.mutex);
    r.spotify.challenge = a.challenge;
    r.spotify.redirect = a.redirect;
    return a;
}
// a click in state Login, or on the API keys page's Connect, and the page it opens
Asked clickLogin(Rig& r, unsigned id = 0) {
    const size_t before = r.pages();
    r.lib->click(id);
    return opened(r, before);
}
Asked connect(Rig& r) {
    const size_t before = r.pages();
    r.lib->connect();
    return opened(r, before);
}
// what the page's row comes to say
bool shows(Rig& r, KeyLine l) {
    return until([&] { return r.lib->line() == l; });
}
// what the reply says: its body, and of a page the words it shows, in their order
std::string body(const std::string& reply) {
    const size_t at = reply.find("\r\n\r\n");
    if (reply.find("Content-Type: text/html") == std::string::npos) return at == std::string::npos ? reply : reply.substr(at + 4);
    std::string out;
    bool tag = false, gap = false;
    for (size_t i = reply.find("<body"); i < reply.size(); ++i) {
        if (reply[i] == '<') tag = gap = true;
        else if (reply[i] == '>') tag = false;
        else if (!tag) {
            if (gap && !out.empty()) out += ' ';
            out += reply[i], gap = false;
        }
    }
    return out;
}
std::string callback(const Asked& a) { return get("/callback?code=" + std::string(kCode) + "&state=" + a.state); }
const char* const kDone = "Spotify is connected You can close this tab.";
const char* const kNot = "Not connected Right-click the island to try again.";
bool listening(unsigned short port) { return visit(port, get("/"), .3) != "no connection"; }

// the addresses this program listens on for that port
std::vector<DWORD> listeners(unsigned short port) {
    DWORD size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<char> buffer(size += 4096);
    std::vector<DWORD> out;
    if (GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0)) return out;
    const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buffer.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i)
        if (table->table[i].dwOwningPid == GetCurrentProcessId() && ntohs(static_cast<u_short>(table->table[i].dwLocalPort)) == port)
            out.push_back(table->table[i].dwLocalAddr);
    return out;
}
unsigned short freePort() {
    const Server s([](const Request&) { return Answer{}; });
    return s.port;
}

void whole_login() {
    Rig r("login");
    r.setup.port = freePort();
    r.start();
    check(r.becomes(Saved::Login), "no login yet: one is offered");
    const Asked a = clickLogin(r);
    check(a.page == narrow(r.setup.accounts) + "/authorize", "a click opens the authorize page");
    check(a.client == kClient && a.type == "code" && a.method == "S256", "with the client id, response_type code and S256");
    check(a.scope == "user-read-currently-playing user-library-read user-library-modify", "asking for the three scopes and no other");
    check(a.redirect == "http://127.0.0.1:" + std::to_string(r.setup.port) + "/callback", "to come back to 127.0.0.1 on the port set");
    check(a.state.size() >= 16 && a.challenge.size() == 43, "with a random state and a SHA-256 challenge");
    check(listeners(a.port) == std::vector<DWORD>{ htonl(INADDR_LOOPBACK) }, "listening on 127.0.0.1 only");
    check(r.server.count() == 0, "nothing is asked of Spotify before the browser is back");

    const std::string reply = visit(a.port, callback(a));
    check(reply.starts_with("HTTP/1.1 200") && body(reply) == kDone, "the browser shows the island's page: connected");
    check(reply.find(kCode) == std::string::npos && reply.find(a.state) == std::string::npos, "with nothing from the request in it");
    check(r.becomes(Saved::Unknown), "logged in, and no song: unknown");
    check(r.asked(1, 0, 0), "one token request");
    const Request token = r.server.all("token").at(0);
    check(token.type == "application/x-www-form-urlencoded" && token.authorization.empty() && token.body.find("secret") == std::string::npos,
          "a form, with no Authorization header and no secret");
    check(!r.spotify.badVerifier, "whose verifier fits the challenge");
    const std::string sealed = readFile(r.login());
    std::string utf16;
    for (const char c : r.spotify.refresh) utf16 += c, utf16 += '\0';
    check(unprotect(sealed) == r.spotify.refresh, "the refresh token, and nothing else, is stored under Windows' encryption");
    check(!sealed.empty() && sealed.find(r.spotify.refresh) == std::string::npos && sealed.find(utf16) == std::string::npos &&
              sealed.find(r.spotify.access) == std::string::npos,
          "not in the clear");
    check(std::distance(fs::directory_iterator(r.folder), fs::directory_iterator()) == 2, "and no second file is left beside it");
    check(until([&] { return !listening(a.port); }, 1), "the listening ends with the answer");
}

void what_does_not_count() {
    Rig r("login-others");
    r.start().becomes(Saved::Login);
    const Asked a = clickLogin(r);
    const auto refused = [&](const std::string& request) { return visit(a.port, request).starts_with("HTTP/1.1 404"); };
    check(refused(get("/callback?code=" + std::string(kCode) + "&state=not-the-state")), "a wrong state: 404");
    check(refused(get("/callback?code=" + std::string(kCode))), "no state: 404");
    check(refused(get("/callback?code=x&state=" + a.state.substr(1))), "part of the state: 404");
    check(refused(get("/")) && refused(get("/favicon.ico")) && refused(get("/callback/x?code=x&state=" + a.state)) &&
              refused(get("/callbacks?code=x&state=" + a.state)),
          "another path, right state or not: 404");
    check(refused("POST /callback?code=x&state=" + a.state + " HTTP/1.1\r\n\r\n"), "another method: 404");
    check(refused(get("/callback?junk=" + std::string(4100, 'j') + "&code=" + kCode + "&state=" + a.state)),
          "a state past the first 4 KB is not read: 404");
    check(r.server.count() == 0 && r.lib->now() == Saved::Login, "none of it asks Spotify for anything");

    // connections that say nothing, or half of a request
    std::vector<SOCKET> quiet;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    to.sin_port = htons(a.port);
    for (int i = 0; i < 20; ++i) {
        const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        connect(s, reinterpret_cast<sockaddr*>(&to), sizeof to);
        if (i % 2) send(s, "GET /callback?state=", 20, 0);
        quiet.push_back(s);
    }
    const double asked = seconds();
    check(refused(get("/x")) && seconds() - asked < .2, "20 connections that say nothing, or stop halfway, hold nobody up");
    const DWORD patience = 2000;
    setsockopt(quiet.back(), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&patience), sizeof patience);
    char c;
    const bool closed = recv(quiet.back(), &c, 1, 0) != SOCKET_ERROR || WSAGetLastError() != WSAETIMEDOUT;
    check(closed && seconds() - asked < 1.5, "and each is closed after its time");
    for (const SOCKET s : quiet) closesocket(s);

    // a request in pieces, with more headers than 4 KB
    const SOCKET slow = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    connect(slow, reinterpret_cast<sockaddr*>(&to), sizeof to);
    const std::string whole = "GET /callback?code=" + std::string(kCode) + "&state=" + a.state + " HTTP/1.1\r\nCookie: " +
                              std::string(6000, 'c') + "\r\n\r\n";
    send(slow, whole.data(), 30, 0);
    pause(.05);
    send(slow, whole.data() + 30, static_cast<int>(whole.size() - 30), 0);
    std::string reply;
    char buffer[512];
    for (int n; (n = recv(slow, buffer, sizeof buffer, 0)) > 0;) reply.append(buffer, n);
    closesocket(slow);
    check(body(reply) == kDone && r.becomes(Saved::Unknown), "after all that, the real answer still logs in, in pieces and long as it is");
}

void refused_logins() {
    {
        Rig r("login-denied");
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        const std::string reply = visit(a.port, get("/callback?error=access_denied&state=" + a.state));
        check(body(reply) == kNot, "the owner declines: the page says not connected");
        check(r.lib->now() == Saved::Login && r.server.count() == 0 && !fs::exists(r.login()), "and nothing else happens");
        check(until([&] { return !listening(a.port); }, 1), "the listening ends with that answer too");
    }
    {
        Rig r("login-bad-code");
        r.spotify.next["token"] = { { 400, "{\"error\":\"invalid_grant\",\"error_description\":\"Authorization code expired\"}" } };
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        check(body(visit(a.port, callback(a))) == kNot && r.lib->now() == Saved::Login && !fs::exists(r.login()),
              "Spotify refuses the code: not connected, still a login offered");
        check(r.asked(1, 0, 0), "after one token request");
        const Asked b = clickLogin(r);
        check(b.state != a.state && b.challenge != a.challenge, "the next click starts afresh, with a new state and verifier");
        check(body(visit(b.port, callback(b))) == kDone, "and that one logs in");
    }
    // answers to the code that are no login
    for (const char* const answer : { "{\"access_token\":\"AT-x\",\"expires_in\":3600}", "{\"access_token\":7,\"refresh_token\":\"RT-x\"}",
                                      "[\"AT-x\"]", "not json", "{\"access_token\":\"AT x\\r\\ny\",\"refresh_token\":\"RT-x\"}" }) {
        Rig r("login-odd");
        r.spotify.next["token"] = { { 200, answer } };
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        check(body(visit(a.port, callback(a))) == kNot && r.lib->now() == Saved::Login && !fs::exists(r.login()),
              std::string("an answer with no usable tokens is no login (") + std::to_string(strlen(answer)) + " bytes)");
    }
}

void waiting_for_the_browser() {
    {
        Rig r("login-twice");
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        const Asked b = clickLogin(r);
        check(!a.state.empty() && r.page(0) == r.page(1), "a second click during the wait opens the same page again");
        check(listeners(a.port).size() == 1, "and starts no second login");
        check(body(visit(a.port, callback(a))) == kDone && r.asked(1, 0, 0), "which then works");
    }
    {
        Rig r("login-given-up");
        r.setup.login = .3;
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        check(listening(a.port), "the login is waited for");
        pause(.5);
        check(!listening(a.port) && listeners(a.port).empty() && r.lib->now() == Saved::Login, "and given up after its time");
        const Asked b = clickLogin(r);
        check(b.state != a.state && body(visit(b.port, callback(b))) == kDone, "a later click starts a new one, which works");
    }
    {
        Rig r("login-click-late");
        r.spotify.slow["token"] = .3;
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        std::thread browser([&] { visit(a.port, callback(a)); });
        check(until([&] { return r.server.count("token") == 1; }), "     (trading the code)");
        r.lib->click(0);   // the button still offers a login
        browser.join();
        check(r.becomes(Saved::Unknown) && r.rests(.2) && r.pages() == 1 && listeners(a.port).empty(),
              "a click while the code is traded opens no page once the login has worked");
    }
    {
        Rig r("login-throws");
        r.setup.open = [](const std::wstring&) { throw std::runtime_error("no browser"); };
        r.start().becomes(Saved::Login);
        r.lib->click(0);
        check(r.becomes(Saved::Unknown), "something throws inside: the + goes dark, and the program stays");
    }
    {
        const Server holds([](const Request&) { return Answer{}; });   // some other program has the port
        Rig r("login-port-taken");
        r.setup.port = holds.port;
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        check(a.port && a.port != holds.port, "the port is taken: a free one instead");
        check(body(visit(a.port, callback(a))) == kDone, "and the login works there");
    }
    {
        Rig r("login-browser");
        r.setup.open = nullptr;
        { const std::lock_guard lock(shellMutex); shellAsked.clear(); }
        r.start().becomes(Saved::Login);
        r.lib->click(0);
        const bool asked = until([] { const std::lock_guard lock(shellMutex); return !shellAsked.empty(); });
        const std::lock_guard lock(shellMutex);
        check(asked && narrow(shellAsked[0]).starts_with(narrow(r.setup.accounts) + "/authorize?client_id="),
              "as it stands, Windows is asked to open the page's address");
    }
    const LibrarySetup real;
    check(real.accounts == L"https://accounts.spotify.com" && real.api == L"https://api.spotify.com" && real.port == 8912 &&
              real.settle == .5 && real.again[0] == 1 && real.again[1] == 3 && real.retry == 5 && real.timeout == 5 && real.quiet == 60 &&
              real.most == 86400 && real.login == 180 && real.visit == 2,
          "as they stand, the addresses, the port and the waits are the real ones");
}

// ---------------------------------------------------------------- a new song

void new_song() {
    Rig r("song", true);
    r.start();
    check(r.becomes(Saved::Unknown) && r.rests() && r.server.count() == 0, "a stored login and no song: unknown, and nothing asked");
    r.song(1, kLanterns);
    check(r.becomes(Saved::No), "a song that is not saved: the +");
    check(r.rests() && r.asked(1, 1, 1), "after a new access token: what is playing, and whether that is saved");
    const Request playing = r.server.all("playing").at(0), contains = r.server.all("contains").at(0), token = r.server.all("token").at(0);
    check(token.body.find("grant_type=refresh_token&refresh_token=RT-") == 0 && token.body.find(std::string("&client_id=") + kClient) != std::string::npos,
          "the token from the refresh token and the client id");
    check(playing.query.empty() && playing.authorization == "Bearer " + r.spotify.access, "what is playing: no parameter, the access token");
    check(contains.query == "uris=spotify%3Atrack%3A" + kLanterns.id && contains.authorization == playing.authorization,
          "whether it is saved: its address, percent-encoded");

    { const std::lock_guard lock(r.spotify.mutex); r.spotify.saved.insert(kSalt.id); }
    r.server.clear();
    r.song(2, kSalt);
    check(r.lib->now() == Saved::Unknown, "the next song is unknown at once");
    check(r.becomes(Saved::Yes), "then, saved: the check");
    check(r.rests() && r.asked(0, 1, 1), "for two requests: the access token is kept");

    r.server.clear();
    r.song(2, kSalt);
    pause(.1);
    check(r.lib->now() == Saved::Yes && r.rests() && r.server.count() == 0, "the same song reported again costs nothing");
    r.lib->song(3, L"", L"");
    check(r.becomes(Saved::Unknown) && r.rests() && r.server.count() == 0, "no song: unknown, and nothing asked");
    r.song(4, kSalt);
    check(r.becomes(Saved::Yes) && r.rests() && r.asked(0, 1, 1), "the song again, as another: asked anew");

    { const std::lock_guard lock(r.spotify.mutex); r.spotify.expiresIn = 0; }
    r.lib.reset();
    r.server.clear();
    r.start().song(5, kSalt);
    check(r.becomes(Saved::Yes) && r.rests() && r.asked(2, 1, 1), "an access token that has run out is renewed before each request");
}

void login_then_the_song() {
    Rig r("song-login");
    r.start().song(1, kLanterns);
    check(r.becomes(Saved::Login) && r.rests() && r.server.count() == 0, "without a login a song costs nothing");
    const Asked a = clickLogin(r, 1);
    check(body(visit(a.port, callback(a))) == kDone && r.becomes(Saved::No), "after the login, the song that is playing is asked about");
    check(r.rests() && r.asked(1, 1, 1) && !r.spotify.has(kLanterns), "and the click that started the login saved nothing");
}

void matching() {
    Rig r("matching", true);
    r.start();
    unsigned id = 0;
    // Spotify plays `t`, Windows calls it that: does it count as the song?
    const auto counts = [&](const Track& t, const wchar_t* title, const wchar_t* artist) {
        r.rests(.2);
        r.server.clear();
        { const std::lock_guard lock(r.spotify.mutex); r.spotify.playing = t; }
        r.lib->song(++id, title, artist);
        until([&] { return r.lib->now() == Saved::No || r.server.count("playing") == 3; });
        r.rests(.2);
        return r.lib->now() == Saved::No && r.server.count("playing") == 1;
    };
    const auto not_counted = [&](const Track& t, const wchar_t* title, const wchar_t* artist) {
        return !counts(t, title, artist) && r.lib->now() == Saved::Unknown && r.server.count("playing") == 3 && r.server.count("contains") == 0;
    };
    check(counts(kLanterns, L" \tpAPER lANTERNS  ", L"THE QUIET HARBOURS"), "letter case and outer spaces do not matter");
    check(counts(kLanterns, L"Paper Lanterns", L"Mira Vell"), "any one of its artists will do");
    check(counts(kLanterns, L"Paper Lanterns", L"Somebody, mira vell & others"), "also among others in Windows' artist");
    const Track accents{ kLanterns.id, "\xc3\x9c" "berfahrt \xc3\x86rin", { "Bj\xc3\xb6rn \xc3\x98st" } };
    check(counts(accents, L"\u00fcBERFAHRT \u00e6RIN", L"BJ\u00d6RN \u00d8ST"), "letter case, also beyond ASCII");
    check(not_counted(kLanterns, L"Paper Lantern", L"Mira Vell"), "another title: three answers, then unknown");
    check(not_counted(kLanterns, L"Paper Lanterns (Live)", L"Mira Vell"), "a title with more to it is another");
    check(not_counted(kLanterns, L"Paper Lanterns", L"Ode Parlour"), "another artist");
    check(not_counted(Track{ kLanterns.id, "Paper Lanterns", { "" } }, L"Paper Lanterns", L"Mira Vell"), "an artist with no name matches nobody");
    check(not_counted(Track{ kLanterns.id, "Paper Lanterns", {} }, L"Paper Lanterns", L"Mira Vell"), "nor does a track with no artists");
    check(not_counted(Track{}, L"Paper Lanterns", L"Mira Vell"), "nothing playing (204)");
}

void spotify_lags() {
    for (int lag = 1; lag <= 3; ++lag) {
        Rig r("lag", true);
        r.setup.again[0] = .1, r.setup.again[1] = .2;
        { const std::lock_guard lock(r.spotify.mutex); r.spotify.before = kSalt, r.spotify.lag = lag; }
        r.start().song(1, kLanterns);
        if (lag < 3) check(r.becomes(Saved::No) && r.rests() && r.asked(1, lag + 1, 1),
                           "Spotify still names the old song " + std::to_string(lag) + " times: asked again until it names this one");
        else check(until([&] { return r.server.count("playing") == 3; }) && r.rests(.5) && r.lib->now() == Saved::Unknown && r.asked(1, 3, 0),
                   "three times: unknown from then on");
        const auto asks = r.server.all("playing");
        if (lag == 2) check(asks.size() == 3 && asks[1].at - asks[0].at >= .09 && asks[2].at - asks[1].at >= .19, "with the set waits between");
    }
}

// ---------------------------------------------------------------- clicks

// a library with that song asked about, and nothing counted yet
void settled(Rig& r, unsigned id, const Track& t, Saved as = Saved::No) {
    if (!r.lib) r.start();
    r.song(id, t);
    check(r.becomes(as) && r.rests(.1), "     (the song is known)");
    r.server.clear();
}

void clicks() {
    Rig r("click", true);
    settled(r, 1, kLanterns);
    r.spotify.slow["save"] = r.spotify.slow["remove"] = .2;

    double from = seconds();
    r.lib->click(1);
    check(r.lib->now() == Saved::Yes && seconds() - from < .05, "a click on the +: the check at once, and click returns at once");
    check(r.rests() && r.asked(0, 0, 0, 1) && r.spotify.has(kLanterns) && r.lib->now() == Saved::Yes, "then one request saves the song");
    const Request save = r.server.all("save").at(0);
    check(save.query == "uris=spotify%3Atrack%3A" + kLanterns.id && save.body.empty() && save.length == "0" &&
              save.authorization == "Bearer " + r.spotify.access,
          "the song in the address, nothing in the body");

    r.server.clear();
    from = seconds();
    r.lib->click(1);
    check(r.lib->now() == Saved::No && seconds() - from < .05, "a click on the check: the + at once");
    check(r.rests() && r.asked(0, 0, 0, 0, 1) && !r.spotify.has(kLanterns), "and one request removes it again");
    check(r.server.all("remove").at(0).query == save.query, "from the same address");

    r.server.clear();
    r.spotify.next["save"] = { { 400, "{\"status\":400,\"message\":\"no\"}", "", .1 } };
    r.lib->click(1);
    check(r.lib->now() == Saved::Yes && r.becomes(Saved::No) && r.rests() && r.asked(0, 0, 0, 1), "it fails: back to the +");

    r.server.clear();
    r.lib->click(2);
    pause(.05);
    check(r.lib->now() == Saved::No && r.rests(.1) && r.server.count() == 0, "a click for a song that was never asked about sends nothing");
    r.spotify.slow["playing"] = .2;
    r.song(2, kSalt);
    r.lib->click(2);
    check(until([&] { return r.server.count("playing") == 1; }) && r.lib->now() == Saved::Unknown, "while it is being asked about");
    r.lib->click(2);
    check(r.becomes(Saved::No) && r.rests(.1) && r.asked(0, 1, 1), "a click does nothing, then or later");
}

void many_clicks() {
    Rig r("clicks-many", true);
    settled(r, 1, kLanterns);
    r.spotify.slow["save"] = r.spotify.slow["remove"] = .15;
    const auto clicked = [&](int during) {   // one click, then more while its request is under way
        r.server.clear();
        const std::string first = r.spotify.has(kLanterns) ? "remove" : "save";
        r.lib->click(1);
        check(until([&] { return r.server.count(first) == 1; }), "     (the request is under way)");
        for (int i = 0; i < during; ++i) r.lib->click(1);
        r.rests(.3);
    };
    clicked(9);
    check(r.asked(0, 0, 0, 1, 1) && !r.spotify.has(kLanterns) && r.lib->now() == Saved::No,
          "ten clicks, the last wish is the +: one more request, and there it is");
    clicked(10);
    check(r.asked(0, 0, 0, 1, 0) && r.spotify.has(kLanterns) && r.lib->now() == Saved::Yes, "eleven, the last wish is the check: no more");
    r.server.clear();
    for (int i = 0; i < 10; ++i) r.lib->click(1);
    check(r.rests(.3) && r.server.count() <= 2 && r.spotify.has(kLanterns) && r.lib->now() == Saved::Yes,
          "ten at once: two requests at the very most, and as it was");
}

void click_and_song_change() {
    {
        Rig r("click-change", true);
        settled(r, 1, kLanterns);
        r.lib->click(1);
        r.song(2, kSalt);
        check(r.becomes(Saved::No) && r.rests() && r.spotify.has(kLanterns) && !r.spotify.has(kSalt) && r.asked(0, 1, 1, 1),
              "a click just before the next song goes to the old one");
    }
    {
        Rig r("click-after", true);
        settled(r, 1, kLanterns);
        r.spotify.slow["playing"] = .2;
        r.song(2, kSalt);
        r.lib->click(1);   // the button was still the old song's
        check(until([&] { return r.spotify.has(kLanterns); }) && r.becomes(Saved::No) && r.rests() && !r.spotify.has(kSalt) && r.asked(0, 1, 1, 1),
              "so does a click for the old song after the next one has begun, which changes nothing of the new one");
        r.server.clear();
        r.lib->click(1);
        check(r.lib->now() == Saved::No && r.rests() && !r.spotify.has(kLanterns) && r.asked(0, 0, 0, 0, 1),
              "and again when the next one is already known");
    }
    {
        // the same track under a new number, while the click's request is under way
        Rig r("click-replay", true);
        settled(r, 1, kLanterns);
        r.spotify.slow["save"] = .2;
        r.lib->click(1);
        check(until([&] { return r.server.count("save") == 1; }), "     (the request is under way)");
        r.song(2, kLanterns);
        check(r.becomes(Saved::Yes) && r.rests() && r.lib->now() == Saved::Yes && r.asked(0, 1, 1, 1), "the same track again: saved there too");
    }
}

// ---------------------------------------------------------------- refused

const Answer k401{ 401, "{\"error\":{\"status\":401,\"message\":\"The access token expired\"}}" };
const Answer k403{ 403, "Check settings on https://developer.spotify.com/dashboard, the user may not be registered." };
const Answer k500{ 500, "{\"error\":{\"status\":500,\"message\":\"Server error\"}}" };
Answer k429(const std::string& retryAfter) {
    return { 429, "{\"error\":{\"status\":429,\"message\":\"Too many requests\"}}", retryAfter.empty() ? "" : "Retry-After: " + retryAfter + "\r\n" };
}

void unauthorised() {
    for (const std::string kind : { "playing", "contains" }) {
        Rig r("401", true);
        r.spotify.next[kind] = { k401 };
        r.start().song(1, kLanterns);
        check(r.becomes(Saved::No) && r.rests(.1) && r.asked(2, kind == "playing" ? 2 : 1, kind == "contains" ? 2 : 1),
              "401 to '" + kind + "' once: a new access token, and once more");
    }
    {
        Rig r("401-save", true);
        settled(r, 1, kLanterns);
        r.spotify.expire();
        r.lib->click(1);
        check(until([&] { return r.spotify.has(kLanterns); }) && r.rests(.1) && r.lib->now() == Saved::Yes && r.asked(1, 0, 0, 2),
              "and the same for a click");
    }
    {
        Rig r("401-twice", true);
        r.spotify.always["playing"] = k401;
        r.start().song(1, kLanterns);
        check(r.becomes(Saved::Login) && r.rests() && r.asked(2, 2, 0), "401 again with a new token: a login is offered, and nothing more tried");
        check(fs::exists(r.login()), "the stored one stays");
        r.song(2, kSalt);
        check(r.rests(.1) && r.asked(2, 2, 0) && r.lib->now() == Saved::Login, "a new song asks nothing");
        { const std::lock_guard lock(r.spotify.mutex); r.spotify.always.clear(); }
        const Asked a = clickLogin(r, 2);
        check(body(visit(a.port, callback(a))) == kDone && r.becomes(Saved::No), "and after a new login all is well");
    }
}

void forbidden() {
    for (const std::string kind : { "token", "playing", "contains", "save" }) {
        Rig r("403", true);
        r.spotify.next[kind] = { k403 };
        r.start().song(1, kLanterns);
        if (kind == "save") {
            r.becomes(Saved::No);
            r.lib->click(1);
        }
        check(until([&] { return r.server.count(kind) == 1; }) && r.becomes(Saved::Unknown) && r.rests(.1),
              "403 to '" + kind + "': unknown");
        r.server.clear();
        r.lib->click(1);
        r.song(2, kSalt);
        pause(.1);
        r.lib->click(2);
        check(r.rests(.4) && r.server.count() == 0 && r.lib->now() == Saved::Unknown, "and nothing is asked again, by song or click");
        if (kind == "contains") {
            r.lib.reset();
            r.start().song(3, kSalt);
            check(r.becomes(Saved::No), "until the program is started again");
        }
    }
}

void too_many() {
    struct Case { std::string after; double wait; const char* what; };
    for (const Case& c : { Case{ "1", 1, "Retry-After: 1" }, Case{ "", .3, "no Retry-After" }, Case{ "soon", .3, "a Retry-After that is no number" },
                           Case{ "-5", .3, "a negative one" }, Case{ "Wed, 23 Dec 2026 07:28:00 GMT", .3, "a date" },
                           Case{ "99999999999999999999999", .6, "one longer than the longest believed" } }) {
        Rig r("429", true);
        r.setup.quiet = .3, r.setup.most = c.after == "1" ? 5 : .6;
        r.spotify.next["playing"] = { k429(c.after) };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 1; }), "     (asked)");
        pause(.05);
        r.song(2, kSalt);   // a new song and a click ask nothing either
        r.lib->click(2);
        const bool unknown = r.lib->now() == Saved::Unknown;
        check(unknown && r.becomes(Saved::No, 4) && r.rests(.1) && r.asked(1, 2, 1),
              std::string("429 with ") + c.what + ": unknown and quiet, then the song of that moment is asked about");
        const auto asks = r.server.all("playing");
        const double waited = asks.size() == 2 ? asks[1].at - asks[0].at : 0;
        check(waited >= c.wait - .03 && waited < c.wait + .25, "     after " + std::to_string(c.wait).substr(0, 3) + " s");
    }
    {
        Rig r("429-always", true);
        r.spotify.always["playing"] = k429("0");
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 2; }) && r.rests(.3) && r.asked(1, 2, 0) && r.lib->now() == Saved::Unknown,
              "429 again and again, even with Retry-After: 0: asked once more, then left alone");
        { const std::lock_guard lock(r.spotify.mutex); r.spotify.always.clear(); }
        r.lib->click(1);
        check(r.becomes(Saved::No) && !r.spotify.has(kLanterns), "     until a click asks again");
    }
    {
        Rig r("429-save", true);
        r.setup.quiet = .3;
        settled(r, 1, kLanterns);
        r.spotify.next["save"] = { k429("") };
        r.lib->click(1);
        check(r.becomes(Saved::Unknown) && r.server.count("save") == 1, "429 to a click: unknown meanwhile");
        r.lib->click(1);
        const double from = seconds();
        check(r.becomes(Saved::No) && seconds() - from > .2 && r.rests(.2) && r.asked(0, 0, 0, 1),
              "then the + again: the click is not repeated");
    }
}

void trouble() {
    struct Case { Answer answer; const char* what; };
    Answer noAnswer, half{ 200, playingJson(kLanterns) };
    noAnswer.cut = 1, half.cut = 2;
    for (const Case& c : { Case{ k500, "500" }, Case{ { 502, "<html>bad gateway</html>" }, "502" }, Case{ { 503 }, "503" },
                           Case{ noAnswer, "a connection closed without an answer" }, Case{ half, "a connection cut in the middle" },
                           Case{ { 200, playingJson(kLanterns), "", 2 }, "an answer that takes too long" } }) {
        {
            Rig r("trouble-once", true);
            r.setup.timeout = .3;
            r.spotify.next["playing"] = { c.answer };
            r.start().song(1, kLanterns);
            check(r.becomes(Saved::No) && r.asked(1, 2, 1), std::string(c.what) + " once: asked once more");
            const auto asks = r.server.all("playing");
            check(asks.size() == 2 && asks[1].at - asks[0].at >= r.setup.retry - .03, "     after the set wait");
        }
        if (std::string(c.what) != "500" && c.answer.wait == 0 && !c.answer.cut) continue;
        Rig r("trouble-twice", true);
        r.setup.timeout = .3;
        r.spotify.next["playing"] = { c.answer, c.answer };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 2; }) && until([&] { return r.lib->now() == Saved::Unknown; }) &&
                  r.server.rests(.3 + (c.answer.wait > 0 ? .3 : 0)) && r.asked(1, 2, 0),
              std::string(c.what) + " twice: unknown, and no third time");
        r.lib->click(1);
        check(r.becomes(Saved::No) && r.rests(.1) && r.asked(1, 3, 1) && !r.spotify.has(kLanterns), "     a click then asks again, and saves nothing");
    }
    {
        Rig r("trouble-each", true);
        r.spotify.next["playing"] = { k500 };
        r.spotify.next["contains"] = { k500 };
        r.start().song(1, kLanterns);
        check(r.becomes(Saved::No) && r.rests(.1) && r.asked(1, 2, 2), "500 once to each of the song's requests: each has its one more try");
    }
    for (const std::string kind : { "token", "contains" }) {
        Rig r("trouble-twice", true);
        r.spotify.next[kind] = { k500, k500 };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count(kind) == 2; }) && r.rests(.4) && r.lib->now() == Saved::Unknown &&
                  r.asked(kind == "token" ? 2 : 1, kind == "token" ? 0 : 1, kind == "token" ? 0 : 2),
              "500 twice to '" + kind + "': unknown, and only that request was repeated");
        r.song(2, kSalt);
        check(r.becomes(Saved::No), "     the next song is asked about");
    }
    {
        // nothing listens at the API's address
        Rig r("no-network", true);
        deadPort = freePort();
        r.setup.api = L"http://127.0.0.1:" + std::to_wstring(deadPort);
        r.setup.timeout = .3;
        r.start().song(1, kLanterns);
        check(until([&] { return deadConnects == 2; }) && r.rests(1) && deadConnects == 2 && r.server.count("token") == 1 &&
                  r.lib->now() == Saved::Unknown,
              "no network: a token, two tries at the API, then unknown");
        check(fs::exists(r.login()), "the login is not lost by it");
    }
    {
        Rig r("save-once", true);
        settled(r, 1, kLanterns);
        r.spotify.next["save"] = { k500 };
        r.lib->click(1);
        check(until([&] { return r.server.count("save") == 1; }) && r.lib->now() == Saved::Yes, "500 to a click: the check stays meanwhile");
        check(until([&] { return r.spotify.has(kLanterns); }) && r.rests(.1) && r.asked(0, 0, 0, 2) && r.lib->now() == Saved::Yes,
              "and one more try saves it");
    }
    {
        Rig r("save-twice", true);
        settled(r, 1, kLanterns);
        r.spotify.next["save"] = { k500, k500 };
        r.lib->click(1);
        check(r.becomes(Saved::No) && r.rests(.4) && r.asked(0, 0, 0, 2), "500 twice to a click: back to the +, no third try");
    }
    {
        Rig r("save-changed-mind", true);
        settled(r, 1, kLanterns);
        r.spotify.next["save"] = { k500 };
        r.lib->click(1);
        check(until([&] { return r.server.count("save") == 1; }), "     (failed once)");
        r.lib->click(1);
        check(r.lib->now() == Saved::No && r.rests(.4) && r.asked(0, 0, 0, 1, 1) && !r.spotify.has(kLanterns) && r.lib->now() == Saved::No,
              "clicked back before the second try: what is tried then is the last wish");
    }
    {
        Rig r("save-replay", true);
        r.setup.retry = .4;
        settled(r, 1, kLanterns);
        r.spotify.next["save"] = { k500 };
        r.lib->click(1);
        check(until([&] { return r.server.count("save") == 1; }), "     (failed once)");
        r.song(2, kLanterns);
        check(r.becomes(Saved::No), "     (the same track, asked about before the second try: not saved yet)");
        check(r.becomes(Saved::Yes) && r.rests(.1) && r.spotify.has(kLanterns), "the second try saves it: the new number shows that too");
    }
    {
        Rig r("redirect", true);
        r.spotify.next["playing"] = { { 302, "", "Location: " + narrow(r.setup.api) + "/elsewhere\r\n" } };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 1; }) && r.rests(.4) && r.asked(1, 1, 0) && r.lib->now() == Saved::Unknown,
              "a redirect is not followed");
    }
    {
        Rig r("tls", true);
        r.setup.api = L"https://127.0.0.1:" + std::to_wstring(r.server.port);
        r.setup.timeout = .5;
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.tls > 0; }) && r.rests(1) && r.server.count("playing") == 0 && r.lib->now() == Saved::Unknown,
              "an https address is spoken to in TLS only");
    }
}

// ---------------------------------------------------------------- untrusted

void untrusted() {
    Rig r("untrusted", true);
    r.setup.again[0] = r.setup.again[1] = .01;
    r.start().becomes(Saved::Unknown);   // it has read its files: until then it says Off
    const std::string good = playingJson(kLanterns);
    const auto with = [&](const std::string& from, const std::string& to) {
        std::string s = good;
        s.replace(s.find(from), from.size(), to);
        return s;
    };
    const auto padded = [&](size_t size) { return with("{\"is_playing\"", "{\"pad\":\"" + std::string(size, 'p') + "\",\"is_playing\""); };
    unsigned id = 0;
    const auto asked = [&](const std::string& playing, const std::string& contains) {
        { const std::lock_guard lock(r.spotify.mutex);
          r.spotify.always["playing"] = { 200, playing };
          r.spotify.always["contains"] = { 200, contains }; }
        r.server.clear();
        r.song(++id, kLanterns);
        until([&] { return r.lib->now() != Saved::Unknown || r.server.count("contains") == 1 || r.server.count("playing") == 3; });
        r.rests(.05);
        return r.lib->now();
    };
    const std::pair<const char*, std::string> bad[] = {
        { "nothing", "" }, { "no JSON", "<html>" }, { "cut off", good.substr(0, good.size() - 2) }, { "a list", "[1,2]" }, { "null", "null" },
        { "an empty object", "{}" }, { "an ad", "{\"is_playing\":true,\"currently_playing_type\":\"ad\",\"item\":null}" },
        { "a podcast", with("\"currently_playing_type\":\"track\"", "\"currently_playing_type\":\"episode\"") },
        { "an episode as the item", with("\"item\":{\"type\":\"track\"", "\"item\":{\"type\":\"episode\"") },
        { "a local file", with("\"is_local\":false", "\"is_local\":true") },
        { "no id", with("\"id\":", "\"di\":") }, { "an id of 21", with(kLanterns.id, kLanterns.id.substr(1)) },
        { "an id of 23", with(kLanterns.id, kLanterns.id + "1") }, { "an id with a slash", with(kLanterns.id, "3zInventedTrack/d00001") },
        { "an id with an ampersand", with(kLanterns.id, "3zInventedTrack&d00001") },
        { "an id beyond ASCII", with(kLanterns.id, "3zInventedTrack\xc3\xa9" "00001") },
        { "an id that is a number", with("\"" + kLanterns.id + "\"", "7") }, { "a name that is a number", with("\"Paper Lanterns\"", "7") },
        { "artists that are a word", with("\"artists\":[", "\"artists\":\"The Quiet Harbours\",\"x\":[") },
        { "artists that are none", with("\"artists\":[", "\"artists\":[1,null,{},{\"name\":2}],\"x\":[") },
        { "an item that is a word", with("\"item\":{", "\"item\":\"x\",\"y\":{") },
        { "a number too large", with("41230", "1e999999") }, { "a deep nest", std::string(200000, '[') },
        { "300 KB", padded(300 * 1024) } };
    for (const auto& [what, answer] : bad)
        check(asked(answer, "[false]") == Saved::Unknown && r.server.count("playing") == 3 && r.server.count("contains") == 0,
              std::string("what is playing, answered with ") + what + ": unknown");
    check(asked(padded(250 * 1024), "[false]") == Saved::No, "while an answer just inside 256 KB is read");
    check(asked(with("\"is_local\":false,", ""), "[true]") == Saved::Yes, "and one that leaves out is_local");
    const std::pair<const char*, std::string> no[] = { { "nothing", "" }, { "an empty list", "[]" }, { "a number", "[1]" },
        { "a word", "[\"true\"]" }, { "an object", "{\"0\":true}" }, { "a bare true", "true" }, { "300 KB", "[true" + std::string(300 * 1024, ' ') + "]" } };
    for (const auto& [what, answer] : no) {
        const bool unknown = asked(good, answer) == Saved::Unknown;
        r.lib->click(id);
        pause(.02);
        check(unknown && r.rests(.05) && r.server.count("save") == 0 && r.server.count("remove") == 0,
              std::string("'is it saved' answered with ") + what + ": unknown, and a click sends nothing");
    }
}

// ---------------------------------------------------------------- tokens

void rotation() {
    Rig r("rotation", true);
    r.spotify.rotate = true;
    r.spotify.expiresIn = 0;   // a refresh before every request
    std::atomic<int> late{ 0 };
    r.server.handle = [&](const Request& q) {   // before an API request, the newest refresh token is already on disk
        if (q.kind != "token") {
            const std::lock_guard lock(r.spotify.mutex);
            if (unprotect(readFile(r.login())) != r.spotify.refresh) ++late;
        }
        return r.spotify.answer(q);
    };
    r.start().song(1, kLanterns);
    check(r.becomes(Saved::No) && r.rests(.1), "     (the first song)");
    r.song(2, kSalt);
    check(r.becomes(Saved::No) && r.rests(.1) && r.asked(4, 2, 2), "a new refresh token with each refresh is the one used next");
    check(late == 0, "and each is stored before the next request");
    r.lib.reset();
    r.start().song(3, kTin);
    check(r.becomes(Saved::No), "also by the next start of the program");
}

void lost_logins() {
    {
        Rig r("revoked", true);
        r.spotify.refresh = "RT-invented-other";   // the stored one is no good
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("token") == 1; }) && r.becomes(Saved::Login) && r.rests(.4) && r.asked(1, 0, 0),
              "a revoked login (invalid_grant): a login is offered, after one try");
        check(!fs::exists(r.login()), "and the file is deleted");
        const Asked a = clickLogin(r, 1);
        check(body(visit(a.port, callback(a))) == kDone && r.becomes(Saved::No), "a new one works");
    }
    for (const auto& [what, stored] : { std::pair<const char*, std::string>{ "bytes that cannot be decrypted", "not what Windows sealed" },
                                        { "half a file", protect("RT-invented-1").substr(0, 40) },
                                        { "no token inside", protect("two words\r\n") }, { "nothing inside", "" } }) {
        Rig r("damaged", true);
        writeFile(r.login(), stored);
        r.start();
        check(r.becomes(Saved::Login) && !fs::exists(r.login()) && r.server.count() == 0,
              std::string("a login file with ") + what + ": deleted, and a login is offered");
    }
    {
        Rig r("locked", true);
        const HANDLE held = CreateFileW(r.login().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        r.start();
        check(r.becomes(Saved::Login), "a login file another program holds: a login is offered");
        CloseHandle(held);
        check(fs::exists(r.login()), "but the file stays");
    }
    {
        Rig r("bad-client", true);
        r.spotify.next["token"] = { { 400, "{\"error\":\"invalid_client\"}" } };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("token") == 1; }) && r.becomes(Saved::Unknown) && r.rests(.1), "invalid_client: unknown");
        r.song(2, kSalt);
        check(r.rests(.4) && r.asked(1, 0, 0) && fs::exists(r.login()), "the login is kept, and nothing more is asked");
    }
    for (const Answer& odd : { Answer{ 400, "{\"error\":\"unsupported_grant_type\"}" }, Answer{ 200, "{}" }, Answer{ 404, "" } }) {
        Rig r("odd-refresh", true);
        r.spotify.next["token"] = { odd };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("token") == 1; }) && r.rests(.4) && r.asked(1, 0, 0) && r.lib->now() == Saved::Unknown &&
                  fs::exists(r.login()),
              "another answer without a token (" + std::to_string(odd.status) + "): unknown, the login is kept");
        r.song(2, kSalt);
        check(r.becomes(Saved::No), "     and the next song tries again");
    }
}

// ---------------------------------------------------------------- Connect and Remove, on the API keys page

std::string denied(const Asked& a) { return get("/callback?error=access_denied&state=" + a.state); }

void connect_from_the_page() {
    Rig r("connect", false, "");
    r.start();
    check(r.rests(.1) && r.lib->line() == KeyLine::None && r.lib->now() == Saved::Off, "no client id: the row has none");
    writeFile(r.folder / L"spotify-client-id.txt", kClient);   // pasted after the start
    unsigned told = r.changes;
    const Asked a = connect(r);
    check(a.client == kClient && r.lib->line() == KeyLine::Browser && until([&] { return r.changes > told; }),
          "connect: the page is opened with the ID that came after the start, and the row says so");
    // another ID is pasted while the browser is open
    const std::string other(32, 'f');
    writeFile(r.folder / L"spotify-client-id.txt", other);
    const Asked b = connect(r);
    check(b.client == other && b.port == a.port && b.state == a.state && listeners(a.port).size() == 1,
          "connect again meanwhile: the page with the new ID, on the listener that is there");
    writeFile(r.folder / L"spotify-client-id.txt", kClient);
    const Asked c = connect(r);
    told = r.changes;
    check(body(visit(c.port, callback(c))) == kDone && shows(r, KeyLine::Works) && fs::exists(r.login()) &&
              until([&] { return r.changes > told; }),
          "back with a code: connected, the file is there, and that is told");

    Rig s("connect-plus");
    s.start().becomes(Saved::Login);
    const Asked d = clickLogin(s);
    check(shows(s, KeyLine::Browser) && body(visit(d.port, callback(d))) == kDone && shows(s, KeyLine::Works),
          "the + signs in as it did, and the row shows it the same way");
}

void a_sign_in_that_does_not_end_well() {
    {
        Rig r("connect-cancel");
        r.start();
        check(shows(r, KeyLine::Saved), "an ID and no sign-in: the row has the ID");
        const Asked a = connect(r);
        check(body(visit(a.port, denied(a))) == kNot && shows(r, KeyLine::Failed) && r.lib->now() == Saved::Login,
              "cancelled at Spotify: the browser and the row say not connected");
    }
    {
        Rig r("connect-late");
        r.setup.login = .3;
        r.start().becomes(Saved::Login);
        const Asked a = connect(r);
        check(r.lib->line() == KeyLine::Browser && shows(r, KeyLine::Saved) && !listening(a.port), "no end in its time: what the row said before");
        const Asked b = connect(r);
        visit(b.port, denied(b));
        shows(r, KeyLine::Failed);
        connect(r);
        check(r.lib->line() == KeyLine::Browser && shows(r, KeyLine::Failed), "  also where that was: not connected");
    }
}

void another_id_after_a_refused_one() {
    Rig r("connect-refused", true, std::string(32, 'f'));   // an ID Spotify does not know
    r.start().song(1, kLanterns);
    check(until([&] { return r.server.count("token") == 1; }) && shows(r, KeyLine::Failed) && r.becomes(Saved::Unknown),
          "invalid_client: the row says not connected");
    writeFile(r.folder / L"spotify-client-id.txt", kClient);
    const Asked a = connect(r);
    check(a.client == kClient && body(visit(a.port, callback(a))) == kDone && shows(r, KeyLine::Works) && r.becomes(Saved::No),
          "another ID and connect: it works without a new start");
}

void disconnect_from_the_page() {
    {
        Rig r("disconnect", true);
        settled(r, 1, kLanterns);
        check(shows(r, KeyLine::Works), "     (connected)");
        r.lib->disconnect();
        check(r.lib->line() == KeyLine::Saved && r.lib->now() == Saved::Login && !fs::exists(r.login()) &&
                  fs::exists(r.folder / L"spotify-client-id.txt"),
              "remove: signed out at once, the file gone, the ID there");
        r.song(2, kSalt);
        check(r.rests(.3) && r.server.count() == 0, "and nothing is asked any more");
    }
    // while a renewal is being answered: with a new refresh token, or with the news that the old one has ended
    for (const bool ended : { false, true }) {
        Rig r("disconnect-late", true);
        r.spotify.rotate = true;
        if (ended) r.spotify.refresh = "RT-invented-other";
        r.spotify.slow["token"] = .2;
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("token") == 1; }), "     (renewing)");
        r.lib->disconnect();
        check(r.rests(.3) && r.asked(1, 0, 0) && !fs::exists(r.login()) && r.lib->line() == KeyLine::Saved && r.lib->now() == Saved::Login,
              std::string("remove while a renewal is answered") + (ended ? " with invalid_grant" : "") + ": the sign-in does not come back");
    }
    // a refusal that comes late says nothing against the ID
    Rig r("disconnect-request", true);
    Answer late = k403;
    late.wait = .2;
    r.spotify.next["playing"] = { late };
    r.start().song(1, kLanterns);
    check(until([&] { return r.server.count("playing") == 1; }), "     (asking)");
    r.lib->disconnect();
    check(r.rests(.3) && r.asked(1, 1, 0) && r.lib->line() == KeyLine::Saved && r.lib->now() == Saved::Login,
          "remove while a song is asked about: the late answer is nobody's");
}

void a_sign_in_that_spotify_ended() {
    Rig r("connect-ended", true);
    r.spotify.refresh = "RT-invented-other";
    r.start().song(1, kLanterns);
    check(shows(r, KeyLine::Ended) && r.becomes(Saved::Login), "invalid_grant: connect again");
    Rig s("connect-401", true);
    s.spotify.always["playing"] = k401;
    s.start().song(1, kLanterns);
    check(shows(s, KeyLine::Ended), "401 again after a renewal: the same");
}

// ---------------------------------------------------------------- skipping and late answers

void skipping() {
    Rig r("skipping", true);
    r.setup.settle = LibrarySetup{}.settle;   // the real half second
    r.start().becomes(Saved::Unknown);
    double last = 0;
    for (unsigned i = 1; i <= 20; ++i) {
        r.song(i, i % 2 ? kLanterns : kSalt);
        last = seconds();
        if (i < 20) pause(.1);
    }
    check(r.server.count() == 0, "20 songs skipped in 2 s: not one request on the way");
    check(r.becomes(Saved::No) && r.rests(.2) && r.asked(1, 1, 1), "and two for the one that stays, and a token");
    check(r.server.all("token").at(0).at - last >= .47, "half a second after it came");
}

void late_answers() {
    for (const std::string kind : { "playing", "contains" }) {
        Rig r("late", true);
        r.spotify.saved.insert(kLanterns.id);
        r.spotify.slow[kind] = .2;
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count(kind) == 1; }), "     (asked about the first song)");
        r.song(2, kSalt);
        bool wrong = false;
        const bool done = until([&] { wrong |= r.lib->now() == Saved::Yes; return r.lib->now() == Saved::No; });
        check(done && !wrong && r.rests(.1) && r.asked(1, 2, kind == "playing" ? 1 : 2),
              "the old song's answer to '" + kind + "' comes after the new one began: thrown away");
        r.lib->click(1);
        check(r.rests(.1) && r.server.count("save") == 0 && r.server.count("remove") == 0, "     and a click for that song sends nothing");
    }
}

// ---------------------------------------------------------------- ending

void ending() {
    const auto ends = [](Rig& r, const std::string& during) {
        const double from = seconds();
        r.lib.reset();
        const double took = seconds() - from;
        const unsigned changes = r.changes;
        const int asked = r.server.count();
        pause(.1);
        check(took < .5, "the end " + during + " takes " + std::to_string(static_cast<int>(took * 1000)) + " ms");
        check(r.changes == changes && r.server.count() == asked, "     and nothing is said or asked after it");
    };
    {
        Rig r("end-rest", true);
        settled(r, 1, kLanterns);
        ends(r, "at rest");
    }
    {
        Rig r("end-at-once", true);
        r.start();
        ends(r, "right after the start");
    }
    for (const std::string kind : { "token", "playing", "contains", "save" }) {
        Rig r("end-request", true);
        r.setup.timeout = 5;
        r.spotify.slow[kind] = 3;
        r.start().song(1, kLanterns);
        if (kind == "save") {
            r.becomes(Saved::No);
            r.lib->click(1);
        }
        check(until([&] { return r.server.count(kind) == 1; }), "     (asking)");
        ends(r, "during the request '" + kind + "'");
    }
    {
        Rig r("end-retry", true);
        r.setup.retry = 5;
        r.spotify.next["playing"] = { k500 };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 1; }), "     (failed)");
        pause(.05);
        ends(r, "while a retry is waited for");
    }
    {
        Rig r("end-quiet", true);
        r.setup.most = 100;
        r.spotify.next["playing"] = { k429("100") };
        r.start().song(1, kLanterns);
        check(until([&] { return r.server.count("playing") == 1; }), "     (told to be quiet)");
        pause(.05);
        ends(r, "during the quiet after a 429");
    }
    {
        Rig r("end-login");
        r.setup.login = 180, r.setup.visit = 2;
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        const SOCKET silent = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        to.sin_port = htons(a.port);
        connect(silent, reinterpret_cast<sockaddr*>(&to), sizeof to);
        pause(.05);
        ends(r, "during a login");
        check(listeners(a.port).empty() && !listening(a.port), "     and the port is closed");
        closesocket(silent);
    }
    {
        Rig r("end-code");
        r.setup.timeout = 5;
        r.spotify.slow["token"] = 3;
        r.start().becomes(Saved::Login);
        const Asked a = clickLogin(r);
        std::thread browser([&] { visit(a.port, callback(a), 1); });
        check(until([&] { return r.server.count("token") == 1; }), "     (trading the code)");
        ends(r, "while the code is traded");
        browser.join();
    }
}

// ---------------------------------------------------------------- 200 random sequences

void random_sequences() {
    Rig r("random", true);
    r.setup.settle = .002;
    r.setup.again[0] = .004, r.setup.again[1] = .006;
    r.setup.retry = .008;
    r.setup.quiet = .01, r.setup.most = .02;
    r.start().becomes(Saved::Unknown);
    const Track* const tracks[] = { &kLanterns, &kSalt, &kTin, &kGlass };
    const char* const kinds[] = { "token", "playing", "contains", "save", "remove" };
    Answer closed;
    closed.cut = 1;
    const Answer failures_[] = { k500, closed, k429(""), k429("0") };   // none of them does what was asked
    const Track* now = &kLanterns;
    unsigned id = 0;
    int wrong = 0;
    r.song(++id, *now);
    for (unsigned seed = 1; seed <= 200; ++seed) {
        std::mt19937 rng(seed);
        const auto pick = [&](int n) { return static_cast<int>(rng() % n); };
        for (int op = 3 + pick(8); op--;) {
            switch (pick(10)) {
            case 0: case 1: case 2: {   // the next song, which Spotify may be slow to name
                { const std::lock_guard lock(r.spotify.mutex);
                  r.spotify.before = *now;
                  r.spotify.lag = pick(3) ? 0 : 1 + pick(2); }
                now = tracks[pick(4)];
                r.song(++id, *now);
                break;
            }
            case 8: {
                const std::lock_guard lock(r.spotify.mutex);
                auto& queue = r.spotify.next[kinds[pick(5)]];
                if (queue.size() < 2) queue.push_back(failures_[pick(4)]);
                break;
            }
            case 9: r.spotify.expire(); break;
            default: r.lib->click(pick(5) ? id : id - 1); break;
            }
            pause(pick(4) * .001);
        }
        // no more failures: what is still under way ends, and what is shown is what Spotify has
        { const std::lock_guard lock(r.spotify.mutex); r.spotify.next.clear(); r.spotify.lag = 0; }
        const auto agrees = [&] { return r.lib->now() == (r.spotify.has(*now) ? Saved::Yes : Saved::No); };
        r.rests(.035);
        if (r.lib->now() == Saved::Unknown) r.lib->click(id);   // it failed twice: a click asks again
        if (until(agrees, 1) && r.rests(.035) && agrees()) continue;
        ++wrong;
        say("     seed " + std::to_string(seed) + ": state " + std::to_string(static_cast<int>(r.lib->now())) + ", saved " +
            std::to_string(r.spotify.has(*now)));
    }
    check(wrong == 0, "200 sequences of songs, clicks and failures: each ends showing what Spotify has (" + std::to_string(wrong) + " do not)");
    check(r.server.count("save") > 50 && r.server.count("remove") > 20, "     (with " + std::to_string(r.server.count("save")) + " saves and " +
                                                                          std::to_string(r.server.count("remove")) + " removals among them)");
}

// ---------------------------------------------------------------- what it costs

double privateMB() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return static_cast<double>(m.PrivateUsage) / (1024 * 1024);
}
double processorSeconds() {
    FILETIME created, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    const auto s = [](FILETIME t) { return ((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) * 1e-7; };
    return s(kernel) + s(user);
}
std::string two(double v) {
    char text[32];
    snprintf(text, sizeof text, "%.2f", v);
    return text;
}

// First, and alone: nothing the library needs is loaded yet.
void cost() {
    Rig r("cost", true);
    const double before = privateMB();
    r.start().becomes(Saved::Unknown);
    pause(.3);
    const double rest = privateMB() - before;
    r.song(1, kLanterns);
    r.becomes(Saved::No);
    r.lib->click(1);
    until([&] { return r.spotify.has(kLanterns); });
    r.rests(.3);
    const double after = privateMB() - before;
    check(rest <= 1.5 && after <= 3,
          "private memory the part adds: " + two(rest) + " MB with its login read, " + two(after) + " MB after requests (1.5 and 3 at most)");
    const double used = processorSeconds();
    pause(10);
    const double spent = processorSeconds() - used;
    check(spent < .05, "processor time over 10 s at rest: " + two(spent * 1000) + " ms");
}

}  // namespace

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    // a hang is a failure, not a wait
    std::thread([] {
        pause(90);
        check(false, "the test hung");
        TerminateProcess(GetCurrentProcess(), 2);
    }).detach();
    realConnect = reinterpret_cast<decltype(&WinHttpConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));
    const bool shell = redirect("ShellExecuteExW", reinterpret_cast<void*>(shellStub)) != nullptr;
    check(realConnect && shell, "no other host can be asked and no browser opened");

    const double started = seconds();
    group = "cost";
    cost();
    timeBeginPeriod(1);   // the random sequences wait a few ms at a time
    const std::pair<const char*, void (*)()> groups[] = {
        { "client_id", client_id },
        { "whole_login", whole_login },
        { "what_does_not_count", what_does_not_count },
        { "refused_logins", refused_logins },
        { "waiting_for_the_browser", waiting_for_the_browser },
        { "new_song", new_song },
        { "login_then_the_song", login_then_the_song },
        { "matching", matching },
        { "spotify_lags", spotify_lags },
        { "clicks", clicks },
        { "many_clicks", many_clicks },
        { "click_and_song_change", click_and_song_change },
        { "unauthorised", unauthorised },
        { "forbidden", forbidden },
        { "too_many", too_many },
        { "trouble", trouble },
        { "untrusted", untrusted },
        { "rotation", rotation },
        { "lost_logins", lost_logins },
        { "connect_from_the_page", connect_from_the_page },
        { "a_sign_in_that_does_not_end_well", a_sign_in_that_does_not_end_well },
        { "another_id_after_a_refused_one", another_id_after_a_refused_one },
        { "disconnect_from_the_page", disconnect_from_the_page },
        { "a_sign_in_that_spotify_ended", a_sign_in_that_spotify_ended },
        { "skipping", skipping },
        { "late_answers", late_answers },
        { "ending", ending },
        { "random_sequences", random_sequences },
    };
    std::vector<std::thread> running;
    for (const auto& [name, run] : groups)
        running.emplace_back([name, run] {
            group = name;
            run();
        });
    for (std::thread& t : running) t.join();
    group = "all";
    timeEndPeriod(1);

    check(strayHosts == 0, "nothing was asked of another host");
    printf("     all of it took %.1f s\n", seconds() - started);
    printf(failures ? "%d FAILED\n" : "all ok\n", failures.load());
    return failures != 0;
}
