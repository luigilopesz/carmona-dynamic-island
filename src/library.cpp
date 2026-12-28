#include "library.h"
#include "files.h"
#include "frame.h"   // KeyLine
#include "login.h"
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

namespace json = winrt::Windows::Data::Json;
constexpr double Never = std::numeric_limits<double>::infinity();
constexpr size_t MostAnswer = 256 * 1024;

// ---------------------------------------------------------------- files

// The first line of the file, if it is 32 hexadecimal characters with nothing but spaces around them.
std::string clientId(const std::filesystem::path& path) {
    std::string line = slurp(path, 4096).value_or("");
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);   // an editor's mark, not a character
    line = line.substr(0, line.find('\n'));
    const size_t from = line.find_first_not_of(" \t\r"), to = line.find_last_not_of(" \t\r");
    line = from == std::string::npos ? "" : line.substr(from, to - from + 1);
    return line.size() == 32 && line.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos ? line : "";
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
std::string secret(const json::IJsonValue& v) { return asToken(text(v)); }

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

// ---------------------------------------------------------------- the login page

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
    std::atomic<KeyLine> line{ KeyLine::None };   // the API keys page's row
    std::atomic<bool> fresh{ false };      // `state` or `line` was changed and `changed` has not been told
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    std::mutex mutex;                      // over what follows; never held during a request or `changed`
    std::string client, refresh;
    unsigned account = 0;                  // one more with every sign-out: what was asked before it brings nothing
    // of the last sign-in, for the row: Saved (none, or it worked), Browser (under way), Failed or Ended
    KeyLine last = KeyLine::Saved, before = KeyLine::Saved;   // before: what it was when the browser was opened
    Playing playing;
    std::vector<Kept> kept;                // the newest last; a few, so that a click reaches the song it was shown for
    bool newSong = false, wantLogin = false;
    bool blocked = false;                  // Spotify said 403: nothing more until Connect, or the next start
    double quiet = 0;                      // after a 429: no request before this

    // the worker's alone
    std::string access;
    double accessUntil = 0;
    HINTERNET session = nullptr;
    Login way{ setup.visit };       // the login's way back from the browser

    std::thread worker;

    Impl(std::filesystem::path f, std::function<void()> c, LibrarySetup s)
        : folder(std::move(f)), changed(std::move(c)), setup(std::move(s)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
        CloseHandle(wake);
    }

    // under `mutex`
    Saved derive() const {
        if (client.empty()) return Saved::Off;
        if (blocked) return Saved::Unknown;
        if (refresh.empty()) return Saved::Login;
        if (steadyNow() < quiet) return Saved::Unknown;
        for (const Kept& k : kept)
            if (k.serial == playing.serial) return k.want ? Saved::Yes : Saved::No;
        return Saved::Unknown;
    }
    // under `mutex`
    void click(unsigned id) {
        const Saved s = derive();
        if (s == Saved::Login) return void(wantLogin = true);
        if (s == Saved::Off || blocked || refresh.empty() || steadyNow() < quiet) return;
        if (id == playing.id && playing.gaveUp) {   // no answer last time: ask again
            playing.gaveUp = playing.again = false, playing.asks = 0, playing.due = steadyNow();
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
    // under `mutex`: what the API keys page says
    KeyLine row() const {
        if (client.empty()) return KeyLine::None;
        if (blocked) return KeyLine::Failed;
        return last == KeyLine::Browser || refresh.empty() ? last : KeyLine::Works;
    }
    // under `mutex`
    void publish() {
        const Saved s = derive();
        const KeyLine l = row();
        if (state.exchange(s) != s) fresh = true;
        if (line.exchange(l) != l) fresh = true;
    }
    // under `mutex`: the browser is about to open
    void opening() {
        if (last != KeyLine::Browser) before = blocked ? KeyLine::Failed : last, last = KeyLine::Browser;
    }
    // under `mutex`: the sign-in is gone, its file too, and whatever is still to come of it
    void signOut() {
        refresh.clear();
        kept.clear();
        ++account;
        ++playing.serial;
        DeleteFileW((folder / L"spotify-login.bin").c_str());
    }
    bool signedOut() {
        const std::lock_guard lock(mutex);
        return refresh.empty();
    }
    void announce() {
        if (fresh.exchange(false) && changed) changed();
    }

    void run() {
        const HANDLE waits[] = { stop, wake, way.net };
        bool first = true;
        while (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0) {
            double next = Never;
            try {
                if (std::exchange(first, false)) load();
                next = step();
            } catch (...) {   // whatever it is, it takes the "+" and not the program
                block();
            }
            const double wait = next - steadyNow();
            announce();
            if (wait > 0) WaitForMultipleObjects(3, waits, FALSE, wait == Never ? INFINITE : static_cast<DWORD>(std::ceil(wait * 1000)));
        }
        if (session) WinHttpCloseHandle(session);
    }

    void load() {
        const std::string id = clientId(folder / L"spotify-client-id.txt");
        if (id.empty()) return;
        const auto file = folder / L"spotify-login.bin";
        const auto stored = unseal(file);
        if (stored && stored->empty()) DeleteFileW(file.c_str());
        const std::lock_guard lock(mutex);
        if (!client.empty()) return;   // connect() came first
        client = id;
        refresh = stored.value_or("");
        publish();
    }

    // Does what is due and returns when to be called again if nothing happens.
    double step() {
        const bool listened = way.listening();
        const auto back = way.serve("Spotify", "Right-click the island to try again.", [this](const std::string& form) { return traded(form); });
        if (listened && !way.listening()) {   // over: it worked, it failed, or it had no end in its time
            const std::lock_guard lock(mutex);
            if (last == KeyLine::Browser) last = !back ? before : *back ? KeyLine::Saved : KeyLine::Failed;
        }
        bool read, open;
        {
            const std::lock_guard lock(mutex);
            read = std::exchange(newSong, false) && client.empty();
            open = std::exchange(wantLogin, false) && refresh.empty();   // not if one has worked meanwhile
        }
        if (read) load();
        if (open) beginLogin();
        double next = way.due();

        // the next request: a click's first, then what the song needs
        std::optional<Kept> click;
        Playing song;
        {
            const std::lock_guard lock(mutex);
            publish();   // a wait after a 429 may be over
            if (client.empty() || refresh.empty() || blocked) return next;
            if (quiet > steadyNow()) return std::min(next, quiet);
            for (const Kept& k : kept) {
                if (!k.owed()) continue;
                if (k.due <= steadyNow()) {
                    click = k;
                    break;
                }
                next = std::min(next, k.due);
            }
            if (!click) {
                if (playing.due > steadyNow()) return std::min(next, playing.due);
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
                    k.again = true, k.due = steadyNow() + setup.retry;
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
                playing.due = playing.asks < 2 ? steadyNow() + setup.again[playing.asks] : Never;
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
        const double deadline = steadyNow() + setup.timeout;
        const auto done = [&] {   // waits for the callback; false: it failed, took too long, or the program ends
            const HANDLE waits[] = { x.done, stop, wake };
            for (;;) {
                const double left = std::max(0.0, deadline - steadyNow());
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
            playing.again = true, playing.due = got == Got::Later ? quiet : steadyNow() + setup.retry;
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
        quiet = steadyNow() + wait;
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
        return blocked || steadyNow() < quiet;
    }
    // The login is of no use any more: a new one is offered.
    void lose() {
        access.clear();
        const std::lock_guard lock(mutex);
        refresh.clear();
        kept.clear();
        last = KeyLine::Ended;
        publish();
    }

    // A request to the API, with an access token that is renewed when it has run out, or once when it is refused.
    Got api(const wchar_t* method, const std::wstring& path, Reply& out) {
        for (bool once = false;; once = true) {
            if (access.empty() || steadyNow() >= accessUntil) {
                const Got got = renew();
                if (got != Got::Fine) return got;
            }
            out = http(method, setup.api, path, L"Authorization: Bearer " + wide(access), {});
            if (signedOut()) return Got::No;   // meanwhile: the answer is nobody's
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
        unsigned mine;
        {
            const std::lock_guard lock(mutex);
            id = client, lasting = refresh, mine = account;
        }
        const Got got = token("grant_type=refresh_token&refresh_token=" + encoded(lasting) + "&client_id=" + id, false, mine);
        if (got == Got::Grant) {   // expired or revoked: never to be tried again
            DeleteFileW((folder / L"spotify-login.bin").c_str());
            lose();
        }
        if (got == Got::Client) block();   // the client id is wrong: logging in again would not help
        return got == Got::Fine || got == Got::Again || got == Got::Later ? got : Got::No;
    }

    // Both uses of the token address. What it brings is stored before anything else is asked. mine: the account it is
    // asked for; after a sign-out the answer counts for nothing, whatever it says.
    Got token(const std::string& form, bool login, unsigned mine) {
        if (barred()) return Got::No;
        const Reply r = http(L"POST", setup.accounts, L"/api/token", L"Content-Type: application/x-www-form-urlencoded", form);
        {
            const std::lock_guard lock(mutex);
            if (mine != account) return Got::No;
        }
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
        accessUntil = steadyNow() + std::clamp(length - 30, 0.0, 86400.0);
        if (!lasting.empty()) {
            const std::lock_guard lock(mutex);
            if (mine != account) return Got::No;   // Remove, just now: its file stays gone
            seal(folder / L"spotify-login.bin", lasting);
            refresh = lasting;
            publish();
        }
        return Got::Fine;
    }

    // ------------------------------------------------------------ login

    void beginLogin() {
        std::string id;
        {
            const std::lock_guard lock(mutex);
            id = client;
            opening();
        }
        const std::string url = way.page(narrow(setup.accounts) + "/authorize?client_id=" + id +
                                               "&scope=user-read-currently-playing%20user-library-read%20user-library-modify",
                                           setup.port, setup.login);
        if (url.empty()) {
            const std::lock_guard lock(mutex);
            last = KeyLine::Failed;
            return;
        }
        if (setup.open) setup.open(wide(url));
        else browse(wide(url));
    }

    // The browser is back with a code. True: logged in.
    bool traded(const std::string& form) {
        access.clear();
        std::string id;
        unsigned mine;
        {
            const std::lock_guard lock(mutex);
            id = client, mine = account;
        }
        const bool in = token(form + "&client_id=" + id, true, mine) == Got::Fine;
        if (in) {   // the song that is playing has not been asked about
            const std::lock_guard lock(mutex);
            playing.track.clear(), playing.asks = 0, playing.again = playing.gaveUp = false;
            playing.due = playing.title.empty() ? Never : steadyNow();
        }
        announce();
        return in;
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
        if (!p.title.empty()) p.due = steadyNow() + d->setup.settle, d->newSong = true;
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
void Library::connect() {
    const std::string id = clientId(d->folder / L"spotify-client-id.txt");   // as it lies there now: just pasted
    {
        const std::lock_guard lock(d->mutex);
        if (!id.empty()) d->opening(), d->wantLogin = true;
        d->client = id;
        d->blocked = false;   // another ID, or an account that is let in by now
        d->signOut();
        d->publish();
    }
    SetEvent(d->wake);
}

void Library::disconnect() {
    {
        const std::lock_guard lock(d->mutex);
        d->signOut();
        d->last = KeyLine::Saved;
        d->publish();
    }
    SetEvent(d->wake);
}

KeyLine Library::line() const { return d->line; }
