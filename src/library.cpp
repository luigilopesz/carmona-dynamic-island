#include "library.h"
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <dpapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

namespace json = winrt::Windows::Data::Json;
constexpr double Never = std::numeric_limits<double>::infinity();
constexpr size_t MostAnswer = 256 * 1024, MostVisit = 4096, MostVisitors = 16;
constexpr DWORD kShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------- files

// The whole of a file, or nothing if it cannot be had or is larger than `limit`.
std::optional<std::string> slurp(const std::filesystem::path& path, DWORD limit) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, kShare, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string text(limit + 1, '\0');
    DWORD n = 0;
    const bool ok = ReadFile(h, text.data(), limit + 1, &n, nullptr) && n <= limit;
    CloseHandle(h);
    if (!ok) return {};
    text.resize(n);
    return text;
}

// The first line of the file, if it is 32 hexadecimal characters with nothing but spaces around them.
std::string clientId(const std::filesystem::path& path) {
    std::string line = slurp(path, 4096).value_or("");
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);   // an editor's mark, not a character
    line = line.substr(0, line.find('\n'));
    const size_t from = line.find_first_not_of(" \t\r"), to = line.find_last_not_of(" \t\r");
    line = from == std::string::npos ? "" : line.substr(from, to - from + 1);
    return line.size() == 32 && line.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos ? line : "";
}

// Encrypted for this Windows user, written beside and then swapped in: a crash leaves the old one or the new one.
void seal(const std::filesystem::path& to, const std::string& token) {
    DATA_BLOB in{ static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data())) }, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    std::filesystem::path beside = to;
    beside += L".new";
    const HANDLE h = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD n = 0;
        const bool whole = WriteFile(h, out.pbData, out.cbData, &n, nullptr) && n == out.cbData && FlushFileBuffers(h);
        CloseHandle(h);
        if (whole) MoveFileExW(beside.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    LocalFree(out.pbData);
}

// A token goes into a header, a form and a file: printable ASCII without spaces.
bool token_like(std::string_view s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return c > ' ' && c <= '~'; });
}

// What seal() wrote. Nothing: there is no file, or it cannot be had just now. Empty: it is there and is no login.
std::optional<std::string> unseal(const std::filesystem::path& from) {
    const auto sealed = slurp(from, 65536);
    if (!sealed) return {};
    DATA_BLOB in{ static_cast<DWORD>(sealed->size()), reinterpret_cast<BYTE*>(const_cast<char*>(sealed->data())) }, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
    std::string token(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return token_like(token) ? token : "";
}

// ---------------------------------------------------------------- text

// ASCII only, both ways: addresses, ids and tokens.
std::wstring wide(std::string_view s) { return std::wstring(s.begin(), s.end()); }
std::string narrow(std::wstring_view s) {
    std::string out;
    for (const wchar_t c : s) out += static_cast<char>(c);
    return out;
}
bool alnum(wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'); }

std::string encoded(std::string_view s) {
    std::string out;
    for (const unsigned char c : s) {
        if (alnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out += static_cast<char>(c);
        else out += '%', out += "0123456789ABCDEF"[c >> 4], out += "0123456789ABCDEF"[c & 15];
    }
    return out;
}

// The value of `name` in a query, as it is written there.
std::string parameter(std::string_view query, std::string_view name) {
    for (size_t at = 0; at < query.size();) {
        const size_t end = std::min(query.find('&', at), query.size());
        const std::string_view one = query.substr(at, end - at);
        if (one.size() > name.size() && one.starts_with(name) && one[name.size()] == '=') return std::string(one.substr(name.size() + 1));
        at = end + 1;
    }
    return {};
}

std::string base64url(const BYTE* data, DWORD bytes) {
    DWORD n = 0;
    CryptBinaryToStringA(data, bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &n);
    std::string out(n, '\0');
    CryptBinaryToStringA(data, bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &n);
    out.resize(n);
    std::erase(out, '=');
    std::replace(out.begin(), out.end(), '+', '-');
    std::replace(out.begin(), out.end(), '/', '_');
    return out;
}
// empty if Windows has none to give
std::string random(ULONG bytes) {
    BYTE b[64];
    if (BCryptGenRandom(nullptr, b, bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    return base64url(b, bytes);
}
std::string sha256(std::string_view s) {
    BYTE hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())), static_cast<ULONG>(s.size()), hash,
               sizeof hash);
    return base64url(hash, sizeof hash);
}

// ---------------------------------------------------------------- answers

// An answer is untrusted: any of it may be missing or of another kind, and Windows' parser throws for some.
json::IJsonValue parsed(const std::string& body) {
    try {
        json::JsonValue v{ nullptr };
        if (json::JsonValue::TryParse(winrt::to_hstring(body), v)) return v;
    } catch (const winrt::hresult_error&) {}
    return nullptr;
}
json::IJsonValue member(const json::IJsonValue& v, const wchar_t* name) {
    if (!v || v.ValueType() != json::JsonValueType::Object) return nullptr;
    return v.GetObject().TryLookup(name);
}
std::wstring text(const json::IJsonValue& v) {
    return v && v.ValueType() == json::JsonValueType::String ? std::wstring(v.GetString()) : std::wstring();
}
// the string, if it can be a token
std::string secret(const json::IJsonValue& v) {
    const std::wstring s = text(v);
    const bool ascii = std::all_of(s.begin(), s.end(), [](wchar_t c) { return c < 128; });
    return ascii && token_like(narrow(s)) ? narrow(s) : std::string();
}

std::wstring_view trimmed(std::wstring_view s) {
    while (!s.empty() && iswspace(s.front())) s.remove_prefix(1);
    while (!s.empty() && iswspace(s.back())) s.remove_suffix(1);
    return s;
}
bool is(const json::IJsonValue& v, json::JsonValueType type) { return v && v.ValueType() == type; }

// The id of the track Spotify says is playing, if that is the song Windows names: the same title, and one of its artists
// in Windows' artist, in any letter case. Otherwise nothing.
std::string match(const std::string& body, std::wstring_view title, std::wstring_view artist) {
    const auto all = parsed(body);
    const auto item = member(all, L"item"), local = member(item, L"is_local"), artists = member(item, L"artists");
    const std::wstring name = text(member(item, L"name")), id = text(member(item, L"id"));
    const std::wstring_view a = trimmed(name), b = trimmed(title);
    if (text(member(all, L"currently_playing_type")) != L"track" || text(member(item, L"type")) != L"track" ||
        (is(local, json::JsonValueType::Boolean) && local.GetBoolean()) || !is(artists, json::JsonValueType::Array) ||
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) != CSTR_EQUAL ||
        id.size() != 22 || !std::all_of(id.begin(), id.end(), alnum))
        return {};
    for (const auto& one : artists.GetArray()) {
        const std::wstring whole = text(member(one, L"name"));
        const std::wstring_view n = trimmed(whole);
        if (!n.empty() && FindStringOrdinal(FIND_FROMSTART, artist.data(), static_cast<int>(artist.size()), n.data(), static_cast<int>(n.size()), TRUE) >= 0)
            return narrow(id);
    }
    return {};
}

// The one boolean of "is it saved"; nothing for an answer that is not that.
std::optional<bool> first(const std::string& body) {
    const auto v = parsed(body);
    if (!is(v, json::JsonValueType::Array) || !v.GetArray().Size() || !is(v.GetArray().GetAt(0), json::JsonValueType::Boolean)) return {};
    return v.GetArray().GetAt(0).GetBoolean();
}

// ---------------------------------------------------------------- requests

struct Reply {
    DWORD status = 0;            // 0: no answer
    std::string body;
    std::wstring retryAfter;
};

// What WinHTTP's callbacks touch. They may still come when nobody waits any more, so it goes with the handle.
struct Exchange {
    const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD read = 0;
    bool failed = false;
    std::string sent;
    char buffer[8192];
    ~Exchange() { CloseHandle(done); }
};

void CALLBACK heard(HINTERNET, DWORD_PTR context, DWORD what, void*, DWORD length) {
    auto* const held = reinterpret_cast<std::shared_ptr<Exchange>*>(context);
    if (!held) return;
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) return delete held;
    Exchange& x = **held;
    if (what != WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE && what != WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE &&
        what != WINHTTP_CALLBACK_STATUS_READ_COMPLETE && what != WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
        return;
    x.failed = what == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR;
    x.read = length;
    SetEvent(x.done);
}

// ---------------------------------------------------------------- the login page's way back

struct Visitor {
    SOCKET socket;
    double until;
    std::string in;
    bool answered = false;
};

SOCKET listenOn(unsigned short port, unsigned short& got) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const BOOL mine = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&mine), sizeof mine);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this PC only
    a.sin_port = htons(port);
    int n = sizeof a;
    if (bind(s, reinterpret_cast<sockaddr*>(&a), n) || listen(s, 16) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &n)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    got = ntohs(a.sin_port);
    return s;
}

// One plain line and no more: nothing of the request goes into it.
void reply(SOCKET s, const char* status, std::string_view line) {
    const std::string out = std::string("HTTP/1.1 ") + status +
                            "\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
                            std::to_string(line.size()) + "\r\n\r\n" + std::string(line);
    send(s, out.data(), static_cast<int>(out.size()), 0);
    shutdown(s, SD_SEND);
}

void browse(const std::wstring& url) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW e{ sizeof e };
    e.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    e.lpVerb = L"open";
    e.lpFile = url.c_str();
    e.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&e);
    if (SUCCEEDED(com)) CoUninitialize();
}

// Again: a 5xx or no answer, worth one more try. Later: a 429, worth one more once the wait is over. Grant and Client:
// the token address's invalid_grant and invalid_client.
enum class Got { Fine, Again, Later, No, Grant, Client };

struct Playing {             // the song Windows reports now
    unsigned id = 0, serial = 0;       // serial: one more with every new song, so a late answer is known for what it is
    std::wstring title, artist;
    std::string track;                 // Spotify's id of it, while it is not yet known whether that is saved
    int asks = 0;                      // answers that named something else
    double due = Never;                // when to ask next
    bool again = false;                // the one retry after a 5xx, no answer or a 429 is used
    bool gaveUp = false;               // and it failed too: a click asks again
};
struct Kept {                // a song whose track is known
    unsigned id, serial;
    std::string track;
    bool has, want;                    // as Spotify has it, and as the last click wants it
    bool again = false;                // a request failed and has its one more try to come, at `due`
    double due = 0;
    bool owed() const { return want != has || again; }   // a request is still to be sent
};

}  // namespace

struct Library::Impl {
    const std::filesystem::path folder;
    const std::function<void()> changed;
    const LibrarySetup setup;

    std::atomic<Saved> state{ Saved::Off };
    std::atomic<bool> fresh{ false };      // `state` was changed and `changed` has not been told
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr),
                 net = CreateEventW(nullptr, TRUE, FALSE, nullptr);   // something came to the login's sockets

    std::mutex mutex;                      // over what follows; never held during a request, a file or `changed`
    std::string client, refresh;
    Playing playing;
    std::vector<Kept> kept;                // the newest last; a few, so that a click reaches the song it was shown for
    bool newSong = false, wantLogin = false;
    bool blocked = false;                  // Spotify said 403: nothing more until the program is started again
    double quiet = 0;                      // after a 429: no request before this

    // the worker's alone
    std::string access;
    double accessUntil = 0;
    HINTERNET session = nullptr;
    SOCKET listener = INVALID_SOCKET;
    std::vector<Visitor> visitors;
    std::string verifier, loginState, redirect;
    double loginUntil = Never;

    std::thread worker;

    Impl(std::filesystem::path f, std::function<void()> c, LibrarySetup s)
        : folder(std::move(f)), changed(std::move(c)), setup(std::move(s)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
        CloseHandle(wake);
        CloseHandle(net);
    }

    // under `mutex`
    Saved derive() const {
        if (client.empty()) return Saved::Off;
        if (blocked) return Saved::Unknown;
        if (refresh.empty()) return Saved::Login;
        if (seconds() < quiet) return Saved::Unknown;
        for (const Kept& k : kept)
            if (k.serial == playing.serial) return k.want ? Saved::Yes : Saved::No;
        return Saved::Unknown;
    }
    // under `mutex`
    void click(unsigned id) {
        const Saved s = derive();
        if (s == Saved::Login) return void(wantLogin = true);
        if (s == Saved::Off || blocked || refresh.empty() || seconds() < quiet) return;
        if (id == playing.id && playing.gaveUp) {   // no answer last time: ask again
            playing.gaveUp = playing.again = false, playing.asks = 0, playing.due = seconds();
            return;
        }
        // the newest track found for that song
        for (auto k = kept.rbegin(); k != kept.rend(); ++k) {
            if (k->id != id) continue;
            if (id == playing.id && k->serial != playing.serial) return;   // found for what this number was called before
            k->want = !k->want;
            return publish();
        }
    }
    // under `mutex`
    void publish() {
        const Saved s = derive();
        if (state.exchange(s) != s) fresh = true;
    }
    void announce() {
        if (fresh.exchange(false) && changed) changed();
    }

    void run() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        const HANDLE waits[] = { stop, wake, net };
        bool first = true;
        while (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0) {
            double next = Never;
            try {
                if (std::exchange(first, false)) load();
                next = step();
            } catch (...) {   // whatever it is, it takes the "+" and not the program
                block();
            }
            const double wait = next - seconds();
            announce();
            if (wait > 0) WaitForMultipleObjects(3, waits, FALSE, wait == Never ? INFINITE : static_cast<DWORD>(std::ceil(wait * 1000)));
        }
        endLogin();
        for (const Visitor& v : visitors) closesocket(v.socket);
        if (session) WinHttpCloseHandle(session);
        WSACleanup();
    }

    void load() {
        const std::string id = clientId(folder / L"spotify-client-id.txt");
        if (id.empty()) return;
        const auto file = folder / L"spotify-login.bin";
        const auto stored = unseal(file);
        if (stored && stored->empty()) DeleteFileW(file.c_str());
        const std::lock_guard lock(mutex);
        client = id;
        refresh = stored.value_or("");
        publish();
    }

    // Does what is due and returns when to be called again if nothing happens.
    double step() {
        serve();
        bool read, login;
        {
            const std::lock_guard lock(mutex);
            read = std::exchange(newSong, false) && client.empty();
            login = std::exchange(wantLogin, false) && refresh.empty();   // not if one has worked meanwhile
        }
        if (read) load();
        if (login) beginLogin();
        double next = loginUntil;
        for (const Visitor& v : visitors) next = std::min(next, v.until);

        // the next request: a click's first, then what the song needs
        std::optional<Kept> click;
        Playing song;
        {
            const std::lock_guard lock(mutex);
            publish();   // a wait after a 429 may be over
            if (client.empty() || refresh.empty() || blocked) return next;
            if (quiet > seconds()) return std::min(next, quiet);
            for (const Kept& k : kept) {
                if (!k.owed()) continue;
                if (k.due <= seconds()) {
                    click = k;
                    break;
                }
                next = std::min(next, k.due);
            }
            if (!click) {
                if (playing.due > seconds()) return std::min(next, playing.due);
                song = playing;
            }
        }
        if (click) send(*click);
        else ask(std::move(song));
        return 0;
    }

    // Saves or removes what a click asked for. A click that came meanwhile is seen to in the next round.
    void send(const Kept& click) {
        Reply r;
        const Got got = api(click.want ? L"PUT" : L"DELETE", L"/v1/me/library?uris=spotify%3Atrack%3A" + wide(click.track), r);
        const std::lock_guard lock(mutex);
        for (Kept& k : kept) {
            if (k.serial == click.serial) {
                if (got == Got::Again && !k.again) {
                    k.again = true, k.due = seconds() + setup.retry;
                    continue;
                }
                if (got == Got::Fine) k.has = click.want;
                else k.want = k.has;
                k.again = false, k.due = 0;
            } else if (got == Got::Fine && k.track == click.track) {   // the same track under another number
                const bool still = k.owed();
                k.has = click.want;
                if (!still) k.want = click.want;
            }
        }
        publish();
    }

    // What is playing at Spotify, and whether that is saved. Nothing is kept for a song that is no longer the one.
    void ask(Playing song) {
        Reply r;
        if (song.track.empty()) {
            const Got got = api(L"GET", L"/v1/me/player/currently-playing", r);
            const std::string track = got == Got::Fine ? match(r.body, song.title, song.artist) : std::string();
            const std::lock_guard lock(mutex);
            if (playing.serial != song.serial) return;
            if (got != Got::Fine) return failed(got);
            playing.again = false;   // each request has its own one more try
            if (track.empty()) {   // at a song change Spotify can still name the old one
                playing.due = playing.asks < 2 ? seconds() + setup.again[playing.asks] : Never;
                ++playing.asks;
                return;
            }
            song.track = playing.track = track;
        }
        const Got got = api(L"GET", L"/v1/me/library/contains?uris=spotify%3Atrack%3A" + wide(song.track), r);
        const auto saved = got == Got::Fine ? first(r.body) : std::nullopt;
        const std::lock_guard lock(mutex);
        if (playing.serial != song.serial) return;
        if (got != Got::Fine) return failed(got);
        playing.due = Never;
        if (!saved) return;
        if (kept.size() >= 4) {   // the oldest that owes nothing makes room
            const auto old = std::find_if(kept.begin(), kept.end(), [](const Kept& k) { return !k.owed(); });
            if (old != kept.end()) kept.erase(old);
        }
        kept.push_back({ song.id, song.serial, song.track, *saved, *saved });
        publish();
    }

    // ------------------------------------------------------------ requests

    // One request, the whole of it within the time it has. Ends early when the program does.
    Reply http(const wchar_t* method, const std::wstring& base, const std::wstring& path, const std::wstring& headers, std::string body) {
        Reply out;
        URL_COMPONENTS u{ sizeof u };
        u.dwHostNameLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(base.c_str(), 0, 0, &u)) return out;
        if (!session) {
            session = WinHttpOpen(L"DynamicIsland", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS,
                                  WINHTTP_FLAG_ASYNC);
            if (!session) return out;
            WinHttpSetStatusCallback(session, heard, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
            DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        }
        const HINTERNET connect = WinHttpConnect(session, std::wstring(u.lpszHostName, u.dwHostNameLength).c_str(), u.nPort, 0);
        if (!connect) return out;
        const HINTERNET request = WinHttpOpenRequest(connect, method, path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
        const auto x = std::make_shared<Exchange>();
        x->sent = std::move(body);
        auto* const held = new std::shared_ptr<Exchange>(x);
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(held);
        if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
            delete held;
        } else {
            exchange(request, *x, headers, out);
        }
        if (request) WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        return out;
    }

    void exchange(HINTERNET request, Exchange& x, const std::wstring& headers, Reply& out) {
        const double deadline = seconds() + setup.timeout;
        const auto done = [&] {   // waits for the callback; false: it failed, took too long, or the program ends
            const HANDLE waits[] = { x.done, stop, wake };
            for (;;) {
                const double left = std::max(0.0, deadline - seconds());
                const DWORD woke = WaitForMultipleObjects(3, waits, FALSE, static_cast<DWORD>(std::ceil(left * 1000)));
                if (woke == WAIT_OBJECT_0) return !x.failed;
                if (woke != WAIT_OBJECT_0 + 2) return false;
                announce();   // the caller changed something meanwhile
            }
        };
        const DWORD bytes = static_cast<DWORD>(x.sent.size());
        if (!(WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1), x.sent.data(), bytes, bytes, 0) && done() &&
              WinHttpReceiveResponse(request, nullptr) && done()))
            return;
        DWORD status = 0, size = sizeof status;
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                 WINHTTP_NO_HEADER_INDEX))
            return;
        wchar_t after[64];
        size = sizeof after;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, after, &size, WINHTTP_NO_HEADER_INDEX))
            out.retryAfter = after;
        DWORD length = 0;
        size = sizeof length;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &length, &size,
                            WINHTTP_NO_HEADER_INDEX);
        for (;;) {
            if (!(WinHttpReadData(request, x.buffer, sizeof x.buffer, nullptr) && done())) return;
            if (!x.read) {
                if (out.body.size() < length) return;   // cut short, and WinHTTP does not mind
                break;
            }
            if (out.body.size() + x.read > MostAnswer) {   // too much to be an answer: none of it is used
                out.body.clear();
                break;
            }
            out.body.append(x.buffer, x.read);
        }
        out.status = status;
    }

    // under `mutex`: asking about the song failed
    void failed(Got got) {
        const bool passing = got == Got::Again || got == Got::Later;
        if (passing && !playing.again) {   // once more: in a while, or as soon as the wait after a 429 is over
            playing.again = true, playing.due = got == Got::Later ? quiet : seconds() + setup.retry;
            return;
        }
        playing.gaveUp = passing;
        playing.due = Never;
    }

    // under `mutex`: what a click still asked for has failed
    void forget() {
        for (Kept& k : kept) k.want = k.has, k.again = false, k.due = 0;
    }
    // the "+" is done for, until the next start
    void block() {
        const std::lock_guard lock(mutex);
        blocked = true;
        forget();
        publish();
    }
    // a 429: `after` seconds without a request, if that is a number of them
    void hush(const std::wstring& after) {
        const bool number = !after.empty() && after.find_first_not_of(L"0123456789") == std::wstring::npos;
        const double wait = number ? std::min(static_cast<double>(wcstoull(after.c_str(), nullptr, 10)), setup.most) : setup.quiet;
        const std::lock_guard lock(mutex);
        quiet = seconds() + wait;
        forget();
        publish();
    }
    // what a 429 or a 403 comes to; nothing: it is neither
    std::optional<Got> refused(const Reply& r) {
        if (r.status == 429) return hush(r.retryAfter), Got::Later;
        if (r.status == 403) return block(), Got::No;
        return {};
    }
    bool barred() {
        const std::lock_guard lock(mutex);
        return blocked || seconds() < quiet;
    }
    // The login is of no use any more: a new one is offered.
    void lose() {
        access.clear();
        const std::lock_guard lock(mutex);
        refresh.clear();
        kept.clear();
        publish();
    }

    // A request to the API, with an access token that is renewed when it has run out, or once when it is refused.
    Got api(const wchar_t* method, const std::wstring& path, Reply& out) {
        for (bool once = false;; once = true) {
            if (access.empty() || seconds() >= accessUntil) {
                const Got got = renew();
                if (got != Got::Fine) return got;
            }
            out = http(method, setup.api, path, L"Authorization: Bearer " + wide(access), {});
            if (out.status != 401) break;
            access.clear();
            if (once) return lose(), Got::No;
        }
        if (!out.status || out.status >= 500) return Got::Again;
        if (const auto no = refused(out)) return *no;
        return out.status / 100 == 2 ? Got::Fine : Got::No;
    }

    Got renew() {
        std::string id, lasting;
        {
            const std::lock_guard lock(mutex);
            id = client, lasting = refresh;
        }
        const Got got = token("grant_type=refresh_token&refresh_token=" + encoded(lasting) + "&client_id=" + id, false);
        if (got == Got::Grant) {   // expired or revoked: never to be tried again
            DeleteFileW((folder / L"spotify-login.bin").c_str());
            lose();
        }
        if (got == Got::Client) block();   // the client id is wrong: logging in again would not help
        return got == Got::Fine || got == Got::Again || got == Got::Later ? got : Got::No;
    }

    // Both uses of the token address. What it brings is stored before anything else is asked.
    Got token(const std::string& form, bool login) {
        if (barred()) return Got::No;
        const Reply r = http(L"POST", setup.accounts, L"/api/token", L"Content-Type: application/x-www-form-urlencoded", form);
        if (!r.status || r.status >= 500) return Got::Again;
        if (const auto no = refused(r)) return *no;
        const auto body = parsed(r.body);
        const std::wstring error = text(member(body, L"error"));
        if (error == L"invalid_grant") return Got::Grant;
        if (error == L"invalid_client") return Got::Client;
        const std::string next = secret(member(body, L"access_token")), lasting = secret(member(body, L"refresh_token"));
        if (r.status != 200 || next.empty() || (login && lasting.empty())) return Got::No;
        access = next;
        const auto life = member(body, L"expires_in");
        const double length = life && life.ValueType() == json::JsonValueType::Number ? life.GetNumber() : 3600;
        accessUntil = seconds() + std::clamp(length - 30, 0.0, 86400.0);
        if (!lasting.empty()) {
            seal(folder / L"spotify-login.bin", lasting);
            const std::lock_guard lock(mutex);
            refresh = lasting;
            publish();
        }
        return Got::Fine;
    }

    // ------------------------------------------------------------ login

    void beginLogin() {
        if (listener == INVALID_SOCKET) {
            verifier = random(64);
            loginState = random(16);
            if (verifier.empty() || loginState.empty()) return;
            unsigned short port = 0;
            listener = listenOn(setup.port, port);
            if (listener == INVALID_SOCKET) listener = listenOn(0, port);
            if (listener == INVALID_SOCKET) return;
            WSAEventSelect(listener, net, FD_ACCEPT);
            redirect = "http://127.0.0.1:" + std::to_string(port) + "/callback";
            loginUntil = seconds() + setup.login;
        }
        std::string id;
        {
            const std::lock_guard lock(mutex);
            id = client;
        }
        const std::wstring url = setup.accounts + wide("/authorize?client_id=" + id + "&response_type=code&redirect_uri=" + encoded(redirect) +
                                                       "&state=" + loginState +
                                                       "&scope=user-read-currently-playing%20user-library-read%20user-library-modify"
                                                       "&code_challenge_method=S256&code_challenge=" + sha256(verifier));
        if (setup.open) setup.open(url);
        else browse(url);
    }

    void endLogin() {
        if (listener != INVALID_SOCKET) closesocket(listener);
        listener = INVALID_SOCKET;
        loginUntil = Never;
        std::erase_if(visitors, [](const Visitor& v) {
            if (!v.answered) closesocket(v.socket);
            return !v.answered;
        });
    }

    // The connections to the listener, none of which is waited for.
    void serve() {
        ResetEvent(net);
        const double now = seconds();
        if (listener != INVALID_SOCKET)
            for (SOCKET s; (s = accept(listener, nullptr, nullptr)) != INVALID_SOCKET;) {
                WSAEventSelect(s, net, FD_READ | FD_CLOSE);
                if (visitors.size() >= MostVisitors) {   // the oldest makes room
                    closesocket(visitors.front().socket);
                    visitors.erase(visitors.begin());
                }
                visitors.push_back({ s, now + setup.visit });
            }
        SOCKET back = INVALID_SOCKET;
        std::string query;
        for (size_t i = 0; i < visitors.size();) {
            Visitor& v = visitors[i];
            bool gone = now >= v.until;
            if (!gone && !v.answered) {
                char buffer[MostVisit];
                const int n = recv(v.socket, buffer, static_cast<int>(MostVisit - v.in.size()), 0);
                if (n > 0) v.in.append(buffer, n);
                else gone = n == 0 || WSAGetLastError() != WSAEWOULDBLOCK;
                if (!gone && (v.in.find("\r\n\r\n") != std::string::npos || v.in.size() >= MostVisit)) {
                    // only the first line counts: GET /callback?... with the state this login was given
                    const std::string_view line = std::string_view(v.in).substr(0, v.in.find("\r\n"));
                    const size_t end = line.find(' ', 4);
                    const std::string_view asked = line.starts_with("GET /callback?") && end != std::string_view::npos
                                                       ? line.substr(14, end - 14)
                                                       : std::string_view();
                    if (back == INVALID_SOCKET && listener != INVALID_SOCKET && parameter(asked, "state") == loginState) {
                        back = v.socket;
                        query = asked;
                        visitors.erase(visitors.begin() + i);
                        continue;
                    }
                    reply(v.socket, "404 Not Found", "Not found.");
                    v.answered = true;
                }
            }
            if (gone) {
                closesocket(v.socket);
                visitors.erase(visitors.begin() + i);
            } else ++i;
        }
        if (back != INVALID_SOCKET) finishLogin(back, query);
        if (now >= loginUntil) endLogin();
    }

    // The browser is back: the listening ends, the code is traded, and the page says how that went.
    void finishLogin(SOCKET s, const std::string& query) {
        const std::string code = parameter(query, "code");
        const bool clean = std::all_of(code.begin(), code.end(), [](unsigned char c) { return alnum(c) || strchr("-._~%+", c); });
        endLogin();
        access.clear();
        std::string id;
        {
            const std::lock_guard lock(mutex);
            id = client;
        }
        const bool in = !code.empty() && clean &&
                        token("grant_type=authorization_code&code=" + code + "&redirect_uri=" + encoded(redirect) + "&client_id=" + id +
                                  "&code_verifier=" + verifier, true) == Got::Fine;
        if (in) {   // the song that is playing has not been asked about
            const std::lock_guard lock(mutex);
            playing.track.clear(), playing.asks = 0, playing.again = playing.gaveUp = false;
            playing.due = playing.title.empty() ? Never : seconds();
        }
        announce();
        reply(s, "200 OK", in ? "Done. You can close this tab." : "Not connected. Click the + to try again.");
        visitors.push_back({ s, seconds() + setup.visit, {}, true });
    }
};

Library::Library(std::filesystem::path folder, std::function<void()> changed, LibrarySetup setup)
    : d(std::make_unique<Impl>(std::move(folder), std::move(changed), std::move(setup))) {}
Library::~Library() = default;

void Library::song(unsigned id, std::wstring title, std::wstring artist) {
    {
        const std::lock_guard lock(d->mutex);
        Playing& p = d->playing;
        if (id == p.id && title == p.title && artist == p.artist) return;
        p = { id, p.serial + 1, std::move(title), std::move(artist) };
        if (!p.title.empty()) p.due = seconds() + d->setup.settle, d->newSong = true;
        d->publish();
    }
    SetEvent(d->wake);
}

void Library::click(unsigned id) {
    {
        const std::lock_guard lock(d->mutex);
        d->click(id);
    }
    SetEvent(d->wake);
}

Saved Library::now() const { return d->state; }
