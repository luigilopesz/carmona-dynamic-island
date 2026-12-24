#include "lyrics.h"
#include "files.h"
#include "order.h"
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

namespace json = winrt::Windows::Data::Json;
constexpr size_t MostAnswer = 1 << 20, MostLines = 2000, MostWords = 300;
constexpr uintmax_t Room = 20'000'000;               // the folder stays under this
constexpr auto NoneHolds = std::chrono::days(7);     // then a song that had no lyrics is asked about again
constexpr const wchar_t* Break = L"\u266A";

double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------- rows

// the seconds of "mm:ss" or "mm:ss.xx"; under 0: it is no time
double stamp(const std::wstring& s) {
    int minutes = 0, read = 0;
    double secs = 0;
    const bool fits = swscanf_s(s.c_str(), L"%4d:%lf%n", &minutes, &secs, &read) == 2 && read == static_cast<int>(s.size()) &&
                      minutes >= 0 && secs >= 0 && secs < 60;
    return fits ? minutes * 60 + secs : -1;
}

// What is sung in a row from there on: without the words' own times, spaces made single, and no longer than a line may be.
std::wstring sung(const std::wstring& row, size_t from) {
    std::wstring words;
    for (size_t i = from; i < row.size() && words.size() < MostWords; ++i) {
        if (row[i] == L'<') {   // a time is short: it is looked for close by only
            const size_t close = std::wstring_view(row).substr(i, 16).find(L'>');
            if (close != std::wstring_view::npos && stamp(row.substr(i + 1, close - 1)) >= 0) {
                i += close;
                continue;
            }
        }
        if (!iswspace(row[i])) words += row[i];
        else if (!words.empty() && words.back() != L' ') words += L' ';
    }
    while (!words.empty() && (words.back() == L' ' || IS_HIGH_SURROGATE(words.back()))) words.pop_back();
    return words;
}

// The lines of a text as the service has it, rising. A row without words and the time before the first row are breaks.
// Nothing: no row with a time has words.
Lines parse(const std::wstring& text) {
    Lines lines;
    double offset = 0;
    bool any = false;
    std::vector<double> times;
    for (size_t start = 0; start < text.size() && lines.size() < MostLines;) {
        const size_t end = std::min(text.find(L'\n', start), text.size());
        const std::wstring row = text.substr(start, end - start);
        start = end + 1;
        // the times and tags in front, each in [ ]; after a time, what is no time is sung
        times.clear();
        size_t at = 0;
        while (at < row.size() && row[at] == L'[') {
            const size_t close = row.find(L']', at);
            if (close == row.npos) break;
            const std::wstring tag = row.substr(at + 1, close - at - 1);
            if (const double t = stamp(tag); t >= 0) times.push_back(t);
            else if (!times.empty()) break;
            else if (tag.starts_with(L"offset:")) offset = wcstol(tag.c_str() + 7, nullptr, 10) / 1000.0;   // ms; more: sooner
            at = close + 1;
        }
        if (times.empty()) continue;
        std::wstring words = sung(row, at);
        any |= !words.empty();
        if (words.empty()) words = Break;
        for (const double t : times)
            if (lines.size() < MostLines) lines.push_back({ t, words });
    }
    if (!any) return {};
    for (Line& line : lines) line.at = std::max(0.0, line.at - offset);
    stableSort(lines, [](const Line& a, const Line& b) { return a.at < b.at; });
    if (lines.front().at > 0) lines.insert(lines.begin(), { 0, Break });
    if (lines.size() > MostLines) lines.resize(MostLines);
    return lines;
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
bool is(const json::IJsonValue& v, json::JsonValueType type) { return v && v.ValueType() == type; }
json::IJsonValue member(const json::IJsonValue& v, const wchar_t* name) {
    return is(v, json::JsonValueType::Object) ? v.GetObject().TryLookup(name) : nullptr;
}
std::wstring text(const json::IJsonValue& v) {
    return is(v, json::JsonValueType::String) ? std::wstring(v.GetString()) : std::wstring();
}
// The timed text of a record. One that is said to be without words is never shown.
std::wstring timed(const json::IJsonValue& record) {
    const auto none = member(record, L"instrumental");
    return is(none, json::JsonValueType::Boolean) && none.GetBoolean() ? std::wstring() : text(member(record, L"syncedLyrics"));
}

// ---------------------------------------------------------------- the song

struct Sought {
    unsigned id = 0;
    std::wstring title, artist, album;
    int length = 0;              // whole seconds; 0: not known
    bool operator==(const Sought&) const = default;
    bool askable() const { return !title.empty() && !artist.empty() && length; }   // without one of these: no request
};

// without "(feat. ...)", "- 2011 Remaster" and "- Radio Edit", which the service's records often do not have
std::wstring clean(std::wstring title) {
    if (title.size() > MostWords) return title;   // no song's: and what comes in must not make this take for ever
    const auto extra = [](std::wstring s) {
        for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
        return s.starts_with(L"feat.") || s.starts_with(L"feat ") || s.starts_with(L"ft.") || s.find(L"remaster") != s.npos ||
               s.find(L"radio edit") != s.npos;
    };
    for (size_t open = 0; (open = title.find_first_of(L"([", open)) != title.npos;) {
        const size_t close = title.find(title[open] == L'(' ? L')' : L']', open);
        if (close != title.npos && extra(title.substr(open + 1, close - open - 1))) title.erase(open, close - open + 1);
        else ++open;
    }
    for (size_t dash; (dash = title.rfind(L" - ")) != title.npos && extra(title.substr(dash + 3));) title.erase(dash);
    while (!title.empty() && title.back() == L' ') title.pop_back();
    return title;
}
std::wstring firstArtist(const std::wstring& all) { return all.substr(0, std::min(all.find(L", "), all.find(L';'))); }
// The same words: whatever the case, accents, punctuation, symbols and spaces.
bool same(const std::wstring& a, const std::wstring& b) {
    // a name without a letter or digit is all symbols: without them it would be the same as any other of its kind
    const DWORD aside = std::ranges::any_of(a, [](wchar_t c) { return iswalnum(c); }) ? LINGUISTIC_IGNOREDIACRITIC | NORM_IGNORESYMBOLS : 0;
    return CompareStringEx(LOCALE_NAME_INVARIANT, LINGUISTIC_IGNORECASE | aside, a.c_str(), -1, b.c_str(), -1, nullptr, nullptr, 0) == CSTR_EQUAL;
}

// A name's words: what stands between spaces and punctuation. Each of , ; / & + is one too, written "&".
std::vector<std::wstring> words(const std::wstring& name) {
    std::vector<std::wstring> out;
    bool begins = true;
    for (const wchar_t c : name) {
        const bool joins = c && wcschr(L",;/&+", c);
        if (joins) out.emplace_back(L"&");
        else if (!iswspace(c) && !iswpunct(c)) {
            if (begins) out.emplace_back();
            out.back() += c;
        }
        begins = joins || iswspace(c) || iswpunct(c);
    }
    return out;
}

// The artists in a name, however they are joined, each without a leading "The", and the name as a whole (for "AC/DC").
std::vector<std::wstring> artists(const std::wstring& name) {
    std::vector<std::wstring> out{ name };
    std::wstring one;
    const auto done = [&] {
        if (!one.empty()) out.push_back(std::move(one));
        one.clear();
    };
    for (const std::wstring& word : words(name)) {
        if (word == L"&" || same(word, L"feat") || same(word, L"ft") || same(word, L"x") || same(word, L"and")) done();
        else if (!one.empty()) one += L' ' + word;
        else if (!same(word, L"the")) one = word;
    }
    done();
    return out;
}
bool shared(const std::vector<std::wstring>& ours, const std::vector<std::wstring>& theirs) {
    return std::ranges::find_first_of(theirs, ours, same) != theirs.end();
}

// a title without what stands in brackets or after " - "
std::wstring bare(const std::wstring& title) {
    std::wstring out;
    int depth = 0;
    for (const wchar_t c : title) {
        if (c == L'(' || c == L'[') ++depth;
        else if ((c == L')' || c == L']') && depth) --depth;
        else if (!depth) out += c;
    }
    out = out.substr(0, out.find(L" - "));
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

// How often a title says that it is another recording, word by word. Its lines would come at the wrong time.
auto otherRecording(const std::wstring& title) {
    static constexpr const wchar_t* Marks[] = { L"live", L"ao vivo", L"acoustic", L"acustico", L"remix",
                                                L"demo", L"sped up", L"slowed",  L"instrumental", L"karaoke" };
    std::array<int, std::size(Marks)> count{};
    auto all = words(title);
    std::erase(all, L"&");
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t k = 0; k < count.size(); ++k)
            count[k] += same(all[i], Marks[k]) || (i + 1 < all.size() && same(all[i] + all[i + 1], Marks[k]));
    return count;
}

// How well a record's title fits: 0 the same, 1 the same once both are bare, 2 not at all.
int titled(const std::wstring& theirs, const std::wstring& ours) {
    if (same(theirs, ours)) return 0;
    const std::wstring plain = bare(ours);
    return !plain.empty() && same(bare(theirs), plain) && otherRecording(theirs) == otherRecording(ours) ? 1 : 2;
}

// The timed lyrics in the search's list: of the record by one of the song's artists, as long give or take 10 s (another
// length rarely means other times), that is nearest: by the seconds its length is off, plus 3 when only the bare title is
// the same. The search also answers with other songs, and none of those may be shown.
std::wstring best(const json::IJsonValue& list, const Sought& song) {
    if (!is(list, json::JsonValueType::Array)) return {};
    const auto ours = artists(song.artist);
    std::wstring found;
    double nearest = 100;   // of what is found: the seconds its length is off, plus 3 for a bare title
    for (const auto& record : list.GetArray()) {
        const auto length = member(record, L"duration");
        if (!is(length, json::JsonValueType::Number)) continue;
        const int title = titled(text(member(record, L"trackName")), song.title);
        const double off = std::abs(length.GetNumber() - song.length), rank = off + 3 * title;
        const std::wstring synced = timed(record);
        if (title < 2 && off <= 10 && rank < nearest && shared(ours, artists(text(member(record, L"artistName")))) && !parse(synced).empty())
            nearest = rank, found = synced;
    }
    return found;
}

// ---------------------------------------------------------------- the folder

// The name of a song's file: a hash of what it is asked by, never the title.
std::wstring hashed(const Sought& song) {
    const std::wstring all = song.title + L'\n' + song.artist + L'\n' + song.album + L'\n' + std::to_wstring(song.length);
    BYTE hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(all.data())),
               static_cast<ULONG>(all.size() * sizeof(wchar_t)), hash, sizeof hash);
    std::wstring name;
    for (int i = 0; i < 16; ++i) name += L"0123456789abcdef"[hash[i] >> 4], name += L"0123456789abcdef"[hash[i] & 15];
    return name;
}

// The text kept for a song, empty for "none". Nothing: the service has to be asked.
std::optional<std::wstring> kept(const std::filesystem::path& file) {
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    if (ec) return {};
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size > MostAnswer) return {};
    const auto bytes = slurp(file, static_cast<DWORD>(size));
    if (!bytes) return {};
    if (bytes->empty() && std::filesystem::file_time_type::clock::now() - written > NoneHolds) return {};
    return std::wstring(winrt::to_hstring(*bytes));
}

// The oldest files go until the folder is small enough.
void trim(const std::filesystem::path& folder) {
    std::error_code ec;
    std::vector<std::filesystem::directory_entry> files;
    uintmax_t total = 0;
    for (const auto& one : std::filesystem::directory_iterator(folder, ec))
        if (one.is_regular_file(ec)) files.push_back(one), total += one.file_size(ec);
    while (total >= Room && !files.empty()) {   // nearly always once: no need to put them all in order
        const auto oldest = std::ranges::min_element(files, {}, [](const std::filesystem::directory_entry& one) { return one.last_write_time(); });
        total -= oldest->file_size(ec);
        std::filesystem::remove(oldest->path(), ec);
        files.erase(oldest);
    }
}

// Written beside and then renamed: what is read is whole or not there.
void keep(const std::filesystem::path& file, const std::wstring& text) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    auto beside = file;
    beside += L".new";
    if (spill(beside, winrt::to_string(text))) std::filesystem::rename(beside, file, ec);
    else std::filesystem::remove(beside, ec);
    trim(file.parent_path());
}

// ---------------------------------------------------------------- requests

std::wstring encoded(const std::wstring& value) {
    std::wstring out;
    for (const unsigned char c : winrt::to_string(value)) {
        if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out += static_cast<wchar_t>(c);
        else out += L'%', out += L"0123456789ABCDEF"[c >> 4], out += L"0123456789ABCDEF"[c & 15];
    }
    return out;
}

// with the album, without it, without it and 3 s longer, the search by title and artist, the search by their words. The
// 3 s: Spotify can tell Windows a length that much short (probably its crossfade), and an exact request allows only 2 s.
std::wstring target(const Sought& song, int step) {
    if (step == 3) return L"/api/search?track_name=" + encoded(clean(song.title)) + L"&artist_name=" + encoded(firstArtist(song.artist));
    if (step == 4) return L"/api/search?q=" + encoded(bare(song.title) + L' ' + firstArtist(song.artist));
    return L"/api/get?track_name=" + encoded(song.title) + L"&artist_name=" + encoded(song.artist) +
           (step == 0 ? L"&album_name=" + encoded(song.album) : L"") + L"&duration=" + std::to_wstring(song.length + (step == 2 ? 3 : 0));
}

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

}  // namespace

int lineAt(const Lines& lines, double pos) {
    return static_cast<int>(std::ranges::upper_bound(lines, pos, {}, &Line::at) - lines.begin()) - 1;
}

struct Lyrics::Impl {
    const std::filesystem::path folder;
    const std::function<void()> changed;
    const LyricsSetup setup;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    mutable std::mutex mutex;                // over the next three; never held during a request, a file or `changed`
    Sought wanted;
    std::shared_ptr<const Lines> found;      // of `wanted`
    bool open = false;                       // the answer for `wanted` is still on its way
    std::atomic<unsigned> serial{ 0 };       // one more with every other song, so a late answer is known for what it is

    // the worker's alone
    HINTERNET session = nullptr;
    double quiet = 0;                        // the service asked for a wait: no request for any song before this
    std::thread worker;

    Impl(std::filesystem::path f, std::function<void()> c, LyricsSetup s)
        : folder(std::move(f)), changed(std::move(c)), setup(std::move(s)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
        CloseHandle(wake);
    }

    void run() {
        const HANDLE waits[] = { stop, wake };
        for (unsigned seen = 0; WaitForSingleObject(stop, 0) != WAIT_OBJECT_0;) {
            Sought song;
            unsigned now;
            {
                const std::lock_guard lock(mutex);
                song = wanted, now = serial;
            }
            if (now == seen) {
                WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                continue;
            }
            seen = now;
            try {
                look(song, now);
            } catch (...) {}   // whatever it is, it takes this song's lyrics and not the program
            const std::lock_guard lock(mutex);
            if (serial == now) open = false;   // found, none, or given up
        }
        if (session) WinHttpCloseHandle(session);
    }

    // Waits until then. False: the program ends, or another song is wanted.
    bool rest(double until, unsigned mine) {
        const HANDLE waits[] = { stop, wake };
        while (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0 && serial == mine) {
            const double left = until - seconds();
            if (left <= 0) return true;
            WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(std::ceil(left * 1000)));
        }
        return false;
    }

    // Everything for one song.
    void look(const Sought& song, unsigned mine) {
        if (!song.askable()) return;
        const auto file = folder / hashed(song);
        if (const auto text = kept(file)) return show(parse(*text), mine);
        if (!rest(seconds() + setup.settle, mine)) return;
        std::wstring synced;
        Lines lines;
        bool again = false;   // one more try for this song is used up
        for (int step = song.album.empty() ? 1 : 0; step < 5 && lines.empty();) {
            if (!rest(quiet, mine)) return;
            const Reply r = get(target(song, step));
            if (r.status == 429 || (r.status == 503 && !r.retryAfter.empty())) hush(r.retryAfter);
            if (serial != mine) return;
            if (!r.status || r.status == 429 || r.status >= 500) {   // not kept: it is asked anew when played again
                if (std::exchange(again, true) || !rest(seconds() + setup.retry, mine)) return;
                continue;
            }
            if (r.status == 200) {
                const auto answer = parsed(r.body);
                synced = step < 3 ? timed(answer) : best(answer, song);
                lines = parse(synced);
            } else if (r.status != 404) return;
            ++step;
        }
        keep(file, lines.empty() ? std::wstring() : synced);
        show(std::move(lines), mine);
    }

    void hush(const std::wstring& after) {
        const bool number = !after.empty() && after.find_first_not_of(L"0123456789") == std::wstring::npos;
        quiet = seconds() + (number ? std::min(wcstod(after.c_str(), nullptr), setup.most) : setup.quiet);
    }

    void show(Lines lines, unsigned mine) {
        if (lines.empty()) return;
        {
            const std::lock_guard lock(mutex);
            if (serial != mine) return;
            found = std::make_shared<const Lines>(std::move(lines));
        }
        if (changed) changed();
    }

    // ------------------------------------------------------------ requests

    // One GET, the whole of it within the time it has. Ends early when the program does.
    Reply get(const std::wstring& path) {
        Reply out;
        URL_COMPONENTS u{ sizeof u };
        u.dwHostNameLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(setup.address.c_str(), 0, 0, &u)) return out;
        if (!session) {
            session = WinHttpOpen(L"DynamicIslandForWindows/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
            if (!session) return out;
            WinHttpSetStatusCallback(session, heard, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
            DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        }
        const HINTERNET connect = WinHttpConnect(session, std::wstring(u.lpszHostName, u.dwHostNameLength).c_str(), u.nPort, 0);
        if (!connect) return out;
        const HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
        const auto x = std::make_shared<Exchange>();
        auto* const held = new std::shared_ptr<Exchange>(x);
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(held);
        // nothing of this PC or this user goes with it: no cookie back, no sign-in if a server asks for one
        DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) ||
            !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
            delete held;
        } else {
            exchange(request, *x, out);
        }
        if (request) WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        return out;
    }

    void exchange(HINTERNET request, Exchange& x, Reply& out) {
        const double deadline = seconds() + setup.timeout;
        const auto done = [&] {   // waits for the callback; false: it failed, took too long, or the program ends
            const HANDLE waits[] = { x.done, stop };
            const double left = std::max(0.0, deadline - seconds());
            return WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(std::ceil(left * 1000))) == WAIT_OBJECT_0 && !x.failed;
        };
        if (!(WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && done() &&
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
};

Lyrics::Lyrics(std::filesystem::path folder, std::function<void()> changed, LyricsSetup setup)
    : d(std::make_unique<Impl>(std::move(folder), std::move(changed), std::move(setup))) {}
Lyrics::~Lyrics() = default;

void Lyrics::song(unsigned id, std::wstring title, std::wstring artist, std::wstring album, double dur) {
    const int length = dur > 0 && dur < 86400 ? static_cast<int>(std::lround(dur)) : 0;
    Sought next{ id, std::move(title), std::move(artist), std::move(album), length };
    {
        const std::lock_guard lock(d->mutex);
        if (next == d->wanted) return;
        d->wanted = std::move(next);
        d->open = d->wanted.askable();
        d->found = nullptr;
        ++d->serial;
    }
    SetEvent(d->wake);
}

bool Lyrics::coming(unsigned id) const {
    const std::lock_guard lock(d->mutex);
    return id == d->wanted.id && d->open;
}

std::shared_ptr<const Lines> Lyrics::now(unsigned id) const {
    const std::lock_guard lock(d->mutex);
    return id == d->wanted.id ? d->found : nullptr;
}
