// The calendar (the sign-in, the next meeting, Remove), as tests, against a small server of our own on 127.0.0.1. Every
// token, title and link is made up. Google is never asked: this program's WinHttpConnect takes the two Google hosts to our
// server and refuses every other. No browser is opened: its ShellExecuteExW only takes notes, and the test is the browser.
// Its folders are under build\meetings\.
#include "../src/meetings.h"
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <winhttp.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    fflush(stdout);
    failures += !ok;
}
template <class F> bool until(F&& true_, double most = 3) {
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(most * 1000); !true_(); Sleep(5))
        if (GetTickCount64() > end) return false;
    return true;
}
double clock_() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double wall() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// ---------------------------------------------------------------- the guard

// Points this program's imports of a function somewhere else; false: it has none.
bool redirect(void* real, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    bool found = false;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++)
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); slot->u1.Function; slot++) {
            if (slot->u1.Function != reinterpret_cast<ULONGLONG>(real)) continue;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            found = true;
        }
    return found;
}

std::atomic<int> connects{ 0 }, strays{ 0 }, unsecured{ 0 };
std::atomic<unsigned short> serverPort{ 0 };
std::atomic<DWORD> waited{ 0 };   // how long the source last set out to sleep, ms
decltype(&WinHttpConnect) realConnect;
decltype(&WinHttpOpenRequest) realRequest;
decltype(&WaitForMultipleObjects) realWait;

HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if ((wcscmp(host, L"oauth2.googleapis.com") && wcscmp(host, L"www.googleapis.com")) || port != 443) { ++strays; return nullptr; }
    ++connects;
    return realConnect(session, L"127.0.0.1", serverPort, reserved);
}
HINTERNET WINAPI requestStub(HINTERNET connect, LPCWSTR verb, LPCWSTR path, LPCWSTR version, LPCWSTR referrer, LPCWSTR* types, DWORD flags) {
    unsecured += !(flags & WINHTTP_FLAG_SECURE);
    return realRequest(connect, verb, path, version, referrer, types, flags & ~WINHTTP_FLAG_SECURE);
}
DWORD WINAPI waitStub(DWORD count, const HANDLE* handles, BOOL all, DWORD ms) {
    if (count == 3) waited = ms;   // the source's own wait: its end, a call for it, the browser
    return realWait(count, handles, all, ms);
}

std::mutex openedMutex;
std::vector<std::wstring> opened;
BOOL WINAPI shellStub(SHELLEXECUTEINFOW* go) {
    std::lock_guard lock(openedMutex);
    opened.push_back(go->lpFile);
    return TRUE;
}
size_t pages() {
    std::lock_guard lock(openedMutex);
    return opened.size();
}
std::string narrow(const std::wstring& s) {   // ASCII only
    std::string out;
    for (const wchar_t c : s) out += static_cast<char>(c);
    return out;
}
std::wstring wide(const std::string& t) { return std::wstring(t.begin(), t.end()); }   // ASCII only
// the i-th thing the shell was given, once it is there
std::string page(size_t i) {
    until([&] { return pages() > i; });
    std::lock_guard lock(openedMutex);
    return i < opened.size() ? narrow(opened[i]) : "";
}

// ---------------------------------------------------------------- text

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
std::string value(const std::string& query, const std::string& name) { return decoded(parameter(query, name)); }
std::string sha256(const std::string& s) {   // as base64url
    unsigned char hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())), static_cast<ULONG>(s.size()), hash, sizeof hash);
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    unsigned bits = 0, held = 0;
    for (const unsigned char c : hash)
        for (held = held << 8 | c, bits += 8; bits >= 6;) out += table[held >> (bits -= 6) & 63];
    if (bits) out += table[held << (6 - bits) & 63];
    return out;
}

// ---------------------------------------------------------------- a small server

struct Request { std::string head, method, path, query, body; };
struct Answer { int status = 200; std::string body; };

std::string tokens(const std::string& access, const std::string& refresh, const std::string& scope) {
    std::string out = "{\"access_token\":\"" + access + "\",\"expires_in\":3599,\"token_type\":\"Bearer\"";
    if (!refresh.empty()) out += ",\"refresh_token\":\"" + refresh + "\"";
    if (!scope.empty()) out += ",\"scope\":\"" + scope + "\"";
    return out + "}";
}
const std::string kScope = "https://www.googleapis.com/auth/calendar.events.owned.readonly";
const std::string kEvents = "/calendar/v3/calendars/primary/events";

// Google, as far as the island asks it.
struct Server {
    std::mutex mutex;                  // over what follows
    std::vector<Request> asked;
    Answer grant, renewal, events;     // to a code, to a refresh token, to the question for the meetings
    int refuse = 0;                    // the next so many questions for the meetings get a 401
    DWORD delay = 0;                   // before an answer
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    std::thread thread;

    Server() {
        reset();
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 16);
        getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n);
        serverPort = ntohs(a.sin_port);
        thread = std::thread([this] {
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                serve(s);
                closesocket(s);
            }
        });
    }
    ~Server() {
        closesocket(listener);
        thread.join();
    }
    void reset() {
        std::lock_guard lock(mutex);
        asked.clear();
        grant = { 200, tokens("AT-invented-1", "RT-invented-1", "openid " + kScope) };
        renewal = { 200, tokens("AT-invented-2", "", kScope) };
        events = { 200, "{}" };
        refuse = 0, delay = 0;
    }
    void serve(SOCKET s) {
        const DWORD patience = 3000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&patience), sizeof patience);
        std::string in;
        char buffer[4096];
        const auto more = [&] {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n > 0) in.append(buffer, n);
            return n > 0;
        };
        while (in.find("\r\n\r\n") == std::string::npos)
            if (!more()) return;
        Request r;
        r.head = in.substr(0, in.find("\r\n\r\n") + 2);
        const size_t at = r.head.find("Content-Length:");
        const size_t wanted = r.head.size() + 2 + (at == std::string::npos ? 0 : atoi(r.head.c_str() + at + 15));
        while (in.size() < wanted)
            if (!more()) return;
        r.method = r.head.substr(0, r.head.find(' '));
        const std::string target = r.head.substr(r.method.size() + 1, r.head.find(' ', r.method.size() + 1) - r.method.size() - 1);
        const size_t q = target.find('?');
        r.path = target.substr(0, q);
        r.query = q == std::string::npos ? "" : target.substr(q + 1);
        r.body = in.substr(r.head.size() + 2);
        Answer a{ 404, "" };
        DWORD wait = 0;
        {
            std::lock_guard lock(mutex);
            asked.push_back(r);
            wait = delay;
            if (r.method == "POST" && r.path == "/token") a = parameter(r.body, "grant_type") == "authorization_code" ? grant : renewal;
            else if (r.method == "POST" && r.path == "/revoke") a = { 200, "{}" };
            else if (r.method == "GET" && r.path == kEvents) a = refuse > 0 ? (--refuse, Answer{ 401, "{}" }) : events;
        }
        Sleep(wait);
        const std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\nConnection: close\r\nContent-Length: " + std::to_string(a.body.size()) +
                                "\r\n\r\n" + a.body;
        send(s, out.data(), static_cast<int>(out.size()), 0);
        shutdown(s, SD_SEND);
    }
    void answer(std::string text, int code = 200) {
        std::lock_guard lock(mutex);
        events = { code, std::move(text) };
    }
    // the requests for a path; to the token address: of one kind
    std::vector<Request> all(const std::string& path, const std::string& grantType = "") {
        std::lock_guard lock(mutex);
        std::vector<Request> out;
        for (const Request& r : asked)
            if (r.path == path && (grantType.empty() || parameter(r.body, "grant_type") == grantType)) out.push_back(r);
        return out;
    }
    int count(const std::string& path = kEvents) { return static_cast<int>(all(path).size()); }   // by itself: questions for the meetings
    int total() {
        std::lock_guard lock(mutex);
        return static_cast<int>(asked.size());
    }
};

// ---------------------------------------------------------------- the browser

// One visit to the island's listener: what came back, until it closed.
std::string visit(unsigned short port, const std::string& target, double patience = 3) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    const DWORD ms = static_cast<DWORD>(patience * 1000);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
    std::string out = "no connection";
    if (!connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) {
        const std::string request = "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
        send(s, request.data(), static_cast<int>(request.size()), 0);
        out.clear();
        char buffer[4096];
        for (int n; (n = recv(s, buffer, sizeof buffer, 0)) > 0;) out.append(buffer, n);
    }
    closesocket(s);
    return out;
}
bool listening(unsigned short port) { return visit(port, "/", .3) != "no connection"; }
// how many ports this program listens on: the test's own server is one
size_t listeners() {
    DWORD size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<char> buffer(size += 4096);
    if (GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0)) return 0;
    const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buffer.data());
    size_t mine = 0;
    for (DWORD i = 0; i < table->dwNumEntries; ++i) mine += table->table[i].dwOwningPid == GetCurrentProcessId();
    return mine;
}
// the words the page shows, in their order
std::string words(const std::string& reply) {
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

// what the click opened
struct Asked {
    std::string url, query, state, redirect;
    unsigned short port = 0;
};
Asked clickConnect(Meetings& m) {
    const size_t before = pages();
    m.connect();
    Asked a;
    a.url = page(before);
    const size_t q = a.url.find('?');
    a.query = q == std::string::npos ? "" : a.url.substr(q + 1);
    a.state = parameter(a.query, "state");
    a.redirect = value(a.query, "redirect_uri");
    if (a.redirect.starts_with("http://127.0.0.1:")) a.port = static_cast<unsigned short>(atoi(a.redirect.c_str() + 17));
    return a;
}
// the browser comes back with that
std::string back(const Asked& a, const std::string& with) { return visit(a.port, "/callback?" + with + "&state=" + a.state); }

// ---------------------------------------------------------------- the sealed file

std::string slurped(const fs::path& from) {
    const HANDLE h = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string out(65536, '\0');
    DWORD n = 0;
    ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &n, nullptr);
    CloseHandle(h);
    out.resize(n);
    return out;
}
std::string unprotect(const std::string& sealed) {
    DATA_BLOB in{ static_cast<DWORD>(sealed.size()), reinterpret_cast<BYTE*>(const_cast<char*>(sealed.data())) }, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "cannot be decrypted";
    std::string plain(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return plain;
}

// ---------------------------------------------------------------- a calendar and everything around it

const fs::path base = fs::absolute(L"build/meetings/run");
std::atomic<int> changes{ 0 };
const auto changed = [] { ++changes; };

fs::path login(const fs::path& folder) { return folder / L"calendar-login.bin"; }
void put(const fs::path& to, const std::string& bytes) {
    const HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr);
    CloseHandle(h);
}
// the island's own id at Google, and a made-up client secret for it
const std::string kClient = "394025730372-t6l81ucgaf9pgrdm0bl3qjr49f47qsa4.apps.googleusercontent.com", kSecret = "made-up+secret/1";
// a folder with a sign-in from before
fs::path signedIn(const char* name) {
    const fs::path at = base / name;
    fs::create_directories(at);
    const std::string token = "RT-invented-1";
    DATA_BLOB in{ static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data())) }, out{};
    CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    put(login(at), { reinterpret_cast<char*>(out.pbData), out.cbData });
    LocalFree(out.pbData);
    return at;
}

// ---------------------------------------------------------------- what Google sends

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}
// a time `in` seconds from now, as Google writes it when asked for UTC
std::string at(double in) {
    const time_t t = static_cast<time_t>(wall() + in);
    tm d{};
    gmtime_s(&d, &t);
    char out[32];
    strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &d);
    return out;
}
// `more`: further members, each with its comma in front
std::string event(const std::string& id, const std::string& title, double in, const std::string& more = "") {
    return "{\"id\":" + quoted(id) + ",\"summary\":" + quoted(title) + ",\"start\":{\"dateTime\":\"" + at(in) + "\"},\"end\":{\"dateTime\":\"" +
           at(in + 1800) + "\"}" + more + "}";
}
std::string list(const std::vector<std::string>& events) {
    std::string out = "{\"items\":[";
    for (const auto& e : events) out += (out.back() == '[' ? "" : ",") + e;
    return out + "]}";
}
std::string hangout(const std::string& link) { return ",\"hangoutLink\":" + quoted(link); }
std::string video(const std::string& link) {
    return ",\"conferenceData\":{\"entryPoints\":[{\"entryPointType\":\"phone\",\"uri\":\"tel:+1-000\"},{\"entryPointType\":\"video\",\"uri\":" +
           quoted(link) + "}]}";
}
std::string description(const std::string& text) { return ",\"description\":" + quoted(text); }
std::string location(const std::string& text) { return ",\"location\":" + quoted(text); }
std::string attendee(const char* self, const char* response) {
    return std::string("{") + self + "\"responseStatus\":\"" + response + "\"}";
}

// ---------------------------------------------------------------- the sign-in

void signing_in(Server& server) {
    server.reset();
    const fs::path folder = base / "signin";   // not there yet
    const int before = changes;
    Meetings meetings(clock_, changed, folder);
    Sleep(300);
    check(!connects && !pages() && changes == before && meetings.line() == KeyLine::None && meetings.now().id.empty(),
          "without a sign-in nothing is asked and nothing is opened");

    // built without the client secret Google would refuse the sign-in: Connect brings the guide, and nothing else
    {
        googleSecret = "";
        const size_t had = pages();
        meetings.connect();
        const bool guide = page(had) == "https://github.com/luigilopesz/carmona-dynamic-island/blob/main/docs/setup.md#8-meetings";
        const fs::path kept = signedIn("nosecret");
        Meetings old(clock_, changed, kept);
        Sleep(300);
        check(guide && pages() == had + 1 && listeners() == 1 && !connects && meetings.line() == KeyLine::None &&
                  old.line() == KeyLine::None && fs::exists(login(kept)),
              "built without the secret: the click opens the guide, not connected, no listener, and a sign-in kept from before rests");
        googleSecret = kSecret.c_str();
    }
    server.answer(list({ event("a", "Standup", 600) }));

    const Asked a = clickConnect(meetings);
    check(meetings.line() == KeyLine::Browser, "a click: the page says the browser is open");
    check(a.url.starts_with("https://accounts.google.com/o/oauth2/v2/auth?") && value(a.query, "client_id") == kClient &&
              value(a.query, "response_type") == "code" && value(a.query, "scope") == kScope && a.redirect == "http://127.0.0.1:" + std::to_string(a.port) + "/callback" &&
              a.state.size() >= 16 && value(a.query, "code_challenge_method") == "S256" && value(a.query, "code_challenge").size() == 43 &&
              value(a.query, "access_type") == "offline" && value(a.query, "prompt") == "consent" && a.url.find("secret") == std::string::npos,
          "then Google's sign-in page, asked for the events read only, with the island's id, a state and a challenge");
    check(until([] { return waited > 298000 && waited <= 300001; }), "waited for 5 minutes");
    check(listening(a.port), "and the way back is open");
    const size_t first = pages();
    meetings.connect();
    check(page(first) == a.url, "a second click opens the same page again");

    const std::string reply = back(a, "code=4/0Ab-invented_1&scope=email");
    check(reply.starts_with("HTTP/1.1 200") && reply.find("Content-Type: text/html; charset=utf-8") != std::string::npos &&
              words(reply) == "Google Calendar is connected You can close this tab.",
          "the browser shows the island's page: connected");
    check(reply.find("invented") == std::string::npos && reply.find(a.state) == std::string::npos && reply.find("<script") == std::string::npos &&
              reply.find("src=") == std::string::npos && reply.find("href=") == std::string::npos && reply.find("url(") == std::string::npos,
          "nothing of the request in it, no script, nothing loaded");
    check(until([&] { return meetings.line() == KeyLine::Works && changes > before; }) && meetings.came() && !meetings.came(), "connected, said once");

    const auto trades = server.all("/token", "authorization_code");
    const std::string form = trades.size() == 1 ? trades[0].body : "";
    check(value(form, "code") == "4/0Ab-invented_1" && value(form, "redirect_uri") == a.redirect && value(form, "client_id") == kClient &&
              value(form, "client_secret") == kSecret &&
              sha256(value(form, "code_verifier")) == value(a.query, "code_challenge") &&
              trades[0].head.find("Content-Type: application/x-www-form-urlencoded") != std::string::npos,
          "the code is traded with the verifier the challenge was made of, the island's id and the client secret");
    const std::string sealed = slurped(login(folder));
    check(unprotect(sealed) == "RT-invented-1" && sealed.find("RT-invented") == std::string::npos, "the refresh token lies sealed in calendar-login.bin");
    check(until([&] { return meetings.now().title == L"Standup"; }), "and the meetings come at once");
    const auto questions = server.all(kEvents);
    check(questions.size() == 1 && questions[0].head.find("Authorization: Bearer AT-invented-1\r\n") != std::string::npos &&
              server.all("/token").size() == 1,
          "asked with the access token that came, and not renewed");
    check(!listening(a.port), "the listener is gone");
}

void turned_down(Server& server) {
    server.reset();
    const fs::path folder = base / "cancel";
    {
        Meetings meetings(clock_, changed, folder);
        const Asked a = clickConnect(meetings);
        const std::string stray = visit(a.port, "/callback?code=x&state=wrong");
        check(stray.starts_with("HTTP/1.1 404") && stray.ends_with("\r\n\r\nNot found.") && meetings.line() == KeyLine::Browser,
              "a wrong state: a plain 404, and still waited for");
        check(visit(a.port, "/favicon.ico").starts_with("HTTP/1.1 404"), "anything else: a 404 too");
        const std::string reply = back(a, "error=access_denied");
        check(words(reply) == "Not connected Right-click the island to try again.", "Cancel at Google: the page says not connected");
        check(until([&] { return meetings.line() == KeyLine::Failed; }) && !meetings.came() && !server.total() && !fs::exists(login(folder)),
              "not connected: nothing traded, nothing kept");
        check(!listening(a.port), "and the listener is gone");
    }
    {   // five minutes without an end (here half a second): back to what it was before the click
        Meetings meetings(clock_, changed, folder, .5);
        const Asked a = clickConnect(meetings);
        check(meetings.line() == KeyLine::Browser && until([&] { return meetings.line() == KeyLine::None; }) && !listening(a.port),
              "no end in its time: as before the click, and no listener");
        const Asked b = clickConnect(meetings);
        back(b, "error=access_denied");
        check(until([&] { return meetings.line() == KeyLine::Failed; }) && b.state != a.state, "a later click is a new sign-in");
        clickConnect(meetings);
        check(until([&] { return meetings.line() == KeyLine::Failed; }), "after a failure it goes back to that");
    }
    auto meetings = std::make_unique<Meetings>(clock_, changed, folder);
    const Asked a = clickConnect(*meetings);
    const ULONGLONG start = GetTickCount64();
    meetings.reset();
    check(GetTickCount64() - start < 100 && until([&] { return !listening(a.port); }, 1), "it ends at once during a sign-in, and the listener goes");
}

void not_a_sign_in(Server& server) {
    const struct { const char* what; Answer grant; } cases[] = {
        { "no refresh token", { 200, tokens("AT-invented-1", "", kScope) } },
        { "another scope", { 200, tokens("AT-invented-1", "RT-invented-1", kScope + ".other openid") } },
        { "no scope", { 200, tokens("AT-invented-1", "RT-invented-1", "") } },
        { "an error", { 400, "{\"error\":\"invalid_grant\"}" } } };
    for (const auto& c : cases) {
        server.reset();
        server.grant = c.grant;
        const fs::path folder = base / "nosign";
        Meetings meetings(clock_, changed, folder);
        const std::string reply = back(clickConnect(meetings), "code=x");
        const bool failed = until([&] { return meetings.line() == KeyLine::Failed; });
        Sleep(100);
        check(words(reply).starts_with("Not connected") && failed && !meetings.came() && !fs::exists(login(folder)) && !server.count(),
              std::string("no sign-in: ") + c.what);
    }
}

// ---------------------------------------------------------------- the meetings

void the_question_and_the_list(Server& server) {
    server.reset();
    const std::string self = "\"self\":true,";
    server.answer(list({ "{\"id\":\"day\",\"summary\":\"All day\",\"start\":{\"date\":\"2026-01-15\"},\"end\":{\"date\":\"2026-01-16\"}}",
                         event("no", "Declined", 120, ",\"attendees\":[" + attendee("", "accepted") + "," + attendee(self.c_str(), "declined") + "]"),
                         event("old", "Old", -310),
                         event("b", "Later", 3600),
                         event("a", "Standup", 600, ",\"attendees\":[" + attendee("", "declined") + "," + attendee(self.c_str(), "accepted") + "]") }));
    const fs::path folder = signedIn("list");
    const int before = changes;
    const std::string from = at(0), end = at(86400);
    Meetings meetings(clock_, changed, folder);
    check(meetings.line() == KeyLine::Works, "a sign-in from before: connected");
    check(until([&] { return !meetings.now().id.empty(); }), "asked at the start");

    const auto renewals = server.all("/token", "refresh_token");
    const std::string form = renewals.size() == 1 ? renewals[0].body : "";
    check(value(form, "refresh_token") == "RT-invented-1" && value(form, "client_id") == kClient && value(form, "client_secret") == kSecret &&
              form.find("redirect_uri") == std::string::npos,
          "first an access token, renewed with the refresh token, the id and the secret");
    const auto questions = server.all(kEvents);
    const Request q = questions.size() == 1 ? questions[0] : Request{};
    check(q.method == "GET" && q.head.find("Authorization: Bearer AT-invented-2\r\n") != std::string::npos && q.head.find("Cookie") == std::string::npos,
          "then the meetings, with that token");
    // written so, the earlier of two times is the smaller text
    const std::string min = value(q.query, "timeMin"), max = value(q.query, "timeMax");
    check(min >= from && min <= at(0) && max >= end && max <= at(86400), "from now to 24 hours on");
    check(value(q.query, "singleEvents") == "true" && value(q.query, "orderBy") == "startTime" && value(q.query, "eventTypes") == "default" &&
              value(q.query, "maxResults") == "20" && value(q.query, "timeZone") == "UTC",
          "each time of a repeated one by itself, by its start, meetings only, 20 at most, in UTC");
    check(value(q.query, "fields") == "items(id,summary,start/dateTime,end/dateTime,location,description,hangoutLink,"
                                      "conferenceData/entryPoints(entryPointType,uri),attendees(self,responseStatus))",
          "and only what is used");

    const Meetings::Next next = meetings.now();
    check(next.title == L"Standup", "no all-day one, none declined, none long begun; the soonest of the rest");
    check(std::abs(next.start - clock_() - 600) < 3 && std::abs(next.end - next.start - 1800) < .01, "start and end in the island's clock");
    check(changes == before + 1, "and that was told once");
    check(until([&] { return waited > 298000 && waited <= 300001; }), "the next question in 5 minutes");

    // asks again and waits until the answer is in and was taken
    const auto again = [&](const std::string& text, int code = 200) {
        server.answer(text, code);
        const int had = server.count();
        meetings.resumed();
        const bool came = until([&] { return server.count() > had; });
        Sleep(150);
        return came;
    };
    check(again(list({ event("a", "Standup", 600) })) && server.all("/token").size() == 1, "after waking it asks at once, with the same token");
    again("{\"items\":[{\"id\":\"z\",\"summary\":\"Elsewhere\",\"start\":{\"dateTime\":\"2100-01-01T12:00:00+02:00\"},"
          "\"end\":{\"dateTime\":\"2100-01-01T12:30:00+02:00\"}}]}");
    // 2100-01-01 10:00:00 UTC, in seconds since 1970
    check(std::abs(meetings.now().start - clock_() + wall() - 4102480800.0) < 3, "a time with an offset is read as what it is");

    // ------------------------------------------------------------ the link
    const std::wstring calendar = L"https://calendar.google.com/calendar/r/day";
    const auto goes = [&](const std::string& more) {
        static int n = 0;
        const std::string title = "link " + std::to_string(++n);
        again(list({ event(title, title, 600, more) }));
        const size_t had = pages();
        meetings.open(meetings.now().id);
        return wide(page(had));
    };
    const std::string meet = "https://meet.google.com/abc-defg-hij", zoom = "https://zoom.us/j/1";
    check(goes(hangout(meet) + video(zoom) + location("https://zoom.us/j/2")) == wide(meet), "Google's Meet link first");
    check(goes(video(zoom) + location("https://zoom.us/j/2")) == wide(zoom), "then the video entry of the conference");
    check(goes(location("Room 4, https://zoom.us/j/3")) == L"https://zoom.us/j/3", "then a link in the place");
    check(goes(description("<a href=\"https://example.com/x\">agenda</a> Join: https://us02web.zoom.us/j/4?pwd=a&amp;x=1. See you")) ==
              L"https://us02web.zoom.us/j/4?pwd=a&x=1",
          "or in the description, past other links, &amp; made & and the full stop dropped");
    check(goes(description("(https://teams.microsoft.com/l/meetup-join/19%3a)")) == L"https://teams.microsoft.com/l/meetup-join/19%3a", "nor the bracket");
    check(goes(description("https://example.com/zoom.us and https://zoom.us.example.com/j, get Zoom at https://zoom.us. https://teams.live.com/")) == calendar,
          "no meeting link written, a bare front page is none: the calendar");
    for (const char* link : { "https://meet.google.com/abc-defg-hij", "https://zoom.us/j/1?pwd=a%20b", "https://us02web.zoom.us/j/2",
                              "https://teams.microsoft.com/l/meetup-join/19%3a", "https://teams.live.com/meet/1", "https://MEET.Google.com/x" })
        check(goes(hangout(link)) == wide(link), std::string("opens ") + link);
    for (const char* link : { "", "http://meet.google.com/x", "file:///C:/x.exe", "https://example.com/zoom.us", "https://zoom.us.example.com/j",
                              "https://notzoom.us/j", "https://zoom.us@example.com/j", "https://example.com\\@zoom.us/j",
                              "https://zoom.us/j/1\" --flag", "https://example.com:1.zoom.us/j", "https://meet.google.com:444/x", "https://evil.teams.live.com.example.com/x" })
        check(goes(hangout(link)) == calendar, std::string("the calendar instead of \"") + link + "\"");
    const size_t had = pages();
    meetings.open("nobody");
    check(wide(page(had)) == calendar, "one that is gone: the calendar");

    // ------------------------------------------------------------ which one
    again(list({ event("series", "Daily", 600) }));
    const std::string first = meetings.now().id;
    again(list({ event("series", "Daily", 4200) }));
    check(!first.empty() && meetings.now().id != first, "each time of a repeated meeting has its own id");

    const std::string kept = meetings.now().id;
    check(again("Sorry, something went wrong", 500) && meetings.now().id == kept, "an error: the last good list stays");
    check(again("<!DOCTYPE html><title>Sign in</title>") && meetings.now().id == kept, "a page instead of a list: it stays");
    check(again("{\"items\":1}") && meetings.now().id == kept && again("[1]") && meetings.now().id == kept, "something else: it stays");
    check(again("{}") && meetings.now().id.empty(), "no items: no meeting");
    again(list({ event("first", "First", -298), event("second", "Second", 900) }));
    const int told = changes;
    check(meetings.now().title == L"First", "one stays for 5 minutes after its start");
    check(until([&] { return meetings.now().title == L"Second" && changes > told; }, 5), "then the next one comes, and that is told");

    const unsigned short port = serverPort;
    serverPort = 1;   // nothing listens there: as with no network
    waited = 0;
    meetings.resumed();
    check(until([] { return waited > 58000 && waited <= 60001; }, 20), "no answer at all: asked again in a minute");
    check(meetings.now().title == L"Second" && meetings.line() == KeyLine::Works, "and the last good list stays");
    serverPort = port;
    check(meetings.line() == KeyLine::Works && fs::exists(login(folder)), "none of this ends the sign-in");
}

void renewed(Server& server) {
    server.reset();
    server.answer(list({ event("a", "Standup", 600) }));
    const fs::path folder = signedIn("renewed");
    Meetings meetings(clock_, changed, folder);
    check(until([&] { return meetings.now().title == L"Standup"; }), "signed in, one meeting");
    server.answer(list({ event("b", "Review", 600) }));
    {
        std::lock_guard lock(server.mutex);
        server.refuse = 1;
        server.renewal = { 200, tokens("AT-invented-3", "", kScope) };
    }
    meetings.resumed();
    check(until([&] { return meetings.now().title == L"Review"; }) && server.all("/token", "refresh_token").size() == 2 && server.count() == 3 &&
              server.all(kEvents)[2].head.find("Bearer AT-invented-3\r\n") != std::string::npos,
          "a 401: renewed once, and asked again");
    {
        std::lock_guard lock(server.mutex);
        server.refuse = 100;
    }
    meetings.resumed();
    check(until([&] { return server.count() == 5; }), "refused again with the new token");
    Sleep(200);
    check(server.count() == 5 && server.all("/token").size() == 3 && meetings.now().title == L"Review" && meetings.line() == KeyLine::Works,
          "asked no third time, and the last good list stays");
    {
        std::lock_guard lock(server.mutex);
        server.renewal = { 500, "{}" };
    }
    meetings.resumed();
    check(until([&] { return server.all("/token").size() == 4; }), "a renewal that fails");
    Sleep(200);
    check(meetings.line() == KeyLine::Works && fs::exists(login(folder)) && meetings.now().title == L"Review", "leaves the sign-in");
    {
        std::lock_guard lock(server.mutex);
        server.renewal = { 400, "{\"error\":\"invalid_grant\",\"error_description\":\"Token has been expired or revoked.\"}" };
    }
    const int told = changes;
    meetings.resumed();
    check(until([&] { return meetings.line() == KeyLine::Ended && changes > told; }), "invalid_grant: Google has ended the sign-in");
    check(meetings.now().id.empty() && !fs::exists(login(folder)) && !meetings.came(), "gone with its file and its meetings");
    const int had = server.total();
    const size_t shown = pages();
    meetings.resumed();
    Sleep(300);
    check(server.total() == had && pages() == shown && server.count("/revoke") == 0, "nothing is asked any more, and nothing is opened by itself");
}

void removed(Server& server) {
    server.reset();
    server.answer(list({ event("a", "Standup", 600) }));
    const fs::path folder = signedIn("removed");
    Meetings meetings(clock_, changed, folder);
    check(until([&] { return meetings.now().title == L"Standup"; }), "signed in, one meeting");
    {
        std::lock_guard lock(server.mutex);
        server.delay = 500;   // Google is slow, with a question under way
    }
    meetings.resumed();
    until([&] { return server.count() == 2; });
    const size_t shown = pages();
    meetings.disconnect();
    check(meetings.line() == KeyLine::None && meetings.now().id.empty() && !fs::exists(login(folder)), "Remove: gone here at once");
    check(until([&] { return server.count("/revoke") == 1; }), "and Google is told");
    const auto told = server.all("/revoke");
    check(told.size() == 1 && told[0].method == "POST" && told[0].body == "token=RT-invented-1", "which token");
    Sleep(800);
    const int had = server.total();
    meetings.resumed();
    Sleep(300);
    check(meetings.now().id.empty() && meetings.line() == KeyLine::None && !fs::exists(login(folder)) && server.total() == had && pages() == shown,
          "what was under way brings nothing back, and nothing is asked any more");
    Meetings after(clock_, changed, folder);
    Sleep(200);
    check(after.line() == KeyLine::None && server.total() == had, "nor after a new start");

    {   // the program ends in the middle of a question
        std::lock_guard lock(server.mutex);
        server.delay = 1000;
    }
    auto late = std::make_unique<Meetings>(clock_, changed, signedIn("late"));
    Sleep(300);   // the answer is on its way
    const int before = changes;
    const ULONGLONG start = GetTickCount64();
    late.reset();
    const ULONGLONG took = GetTickCount64() - start;
    Sleep(1500);
    check(took < 100 && changes == before, "it ends at once, also in the middle of a question, and tells nothing afterwards");
}

}  // namespace

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    realConnect = &WinHttpConnect, realRequest = &WinHttpOpenRequest, realWait = &WaitForMultipleObjects;
    const bool mine = redirect(reinterpret_cast<void*>(realConnect), reinterpret_cast<void*>(&connectStub)) &&
                      redirect(reinterpret_cast<void*>(realRequest), reinterpret_cast<void*>(&requestStub)) &&
                      redirect(reinterpret_cast<void*>(&ShellExecuteExW), reinterpret_cast<void*>(&shellStub)) &&
                      redirect(reinterpret_cast<void*>(realWait), reinterpret_cast<void*>(&waitStub));
    check(mine, "the network and the shell are the test's own");
    if (!mine) return 1;   // else Google would be asked
    googleSecret = kSecret.c_str();   // never the real one, whatever this PC has

    std::error_code gone;
    fs::remove_all(base, gone);
    Server server;
    signing_in(server);
    turned_down(server);
    not_a_sign_in(server);
    the_question_and_the_list(server);
    renewed(server);
    removed(server);
    check(!strays && !unsecured, "nobody but Google was asked, and always encrypted");
    fs::remove_all(base, gone);
    printf(failures ? "%d failures\n" : "OK: 0 failures\n", failures);
    return failures != 0;
}
