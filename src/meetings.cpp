// The owner's Apps Script (docs/calendar/) hands out the next events; one GET for them every 5 minutes, on a thread of
// its own. Neither a title nor the address is ever written down.
#include "meetings.h"
#include "files.h"
#include "order.h"
#include "shots.h"   // shellOpen
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <tuple>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

constexpr double Every = 300, Sooner = 60;   // s between two questions; Sooner: after one that got no answer at all
constexpr double Stays = 300;                // s after its start a meeting is still the next one
constexpr size_t Most = 1 << 20;             // of an answer; five events are far smaller
constexpr wchar_t Calendar[] = L"https://calendar.google.com/calendar/r/day";

struct Event { std::string id; std::wstring title, link; double start, end; };   // s since 1970

double wall() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// The link, only if it leads to one of the meeting services; else the calendar. It is judged letter by letter, and
// whatever a browser might read in another way than this does is refused.
std::wstring safe(const std::wstring& link) {
    constexpr std::wstring_view https = L"https://";
    if (!link.starts_with(https) || std::ranges::any_of(link, [](wchar_t c) { return c <= L' ' || c > L'~' || c == L'"' || c == L'\\'; }))
        return Calendar;
    const size_t end = link.find_first_of(L"/?#", https.size());
    std::wstring host = link.substr(https.size(), end == std::wstring::npos ? end : end - https.size());
    for (wchar_t& c : host) c = static_cast<wchar_t>(towlower(c));
    if (host.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789.-") != std::wstring::npos) return Calendar;   // no @, no port
    return host == L"meet.google.com" || host == L"zoom.us" || host.ends_with(L".zoom.us") || host == L"teams.microsoft.com" ||
                   host == L"teams.live.com"
               ? link : Calendar;
}

// What the script answered, the soonest first. Nothing: it was no such list.
std::optional<std::vector<Event>> events(const std::string& body) {
    namespace json = winrt::Windows::Data::Json;
    try {
        std::vector<Event> all;
        for (const auto& value : json::JsonArray::Parse(winrt::to_hstring(body))) {
            const auto o = value.GetObject();
            const double start = o.GetNamedNumber(L"s");
            // every time of a repeated meeting has the same id at Google, so the start goes into ours
            all.push_back({ winrt::to_string(o.GetNamedString(L"i")) + "@" + std::to_string(static_cast<long long>(start)),
                            std::wstring(o.GetNamedString(L"t")), std::wstring(o.GetNamedString(L"l", L"")), start / 1000,
                            o.GetNamedNumber(L"e") / 1000 });
        }
        stableSort(all, [](const Event& a, const Event& b) { return a.start < b.start; });
        return all;
    } catch (const winrt::hresult_error&) { return {}; }
}

// One GET, its redirect followed: an Apps Script's answer lies at another address. The body of a 200, else nothing;
// `answered`: something came back.
std::string get(HINTERNET session, const std::wstring& address, bool& answered) {
    answered = false;
    std::string body;
    URL_COMPONENTS u{ sizeof u };
    u.dwHostNameLength = u.dwUrlPathLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &u)) return body;
    const HINTERNET connect = WinHttpConnect(session, std::wstring(u.lpszHostName, u.dwHostNameLength).c_str(), u.nPort, 0);
    const HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", u.lpszUrlPath, nullptr, WINHTTP_NO_REFERER,
                                                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                      : nullptr;
    // nothing of this PC or its user goes along: no cookie back, no sign-in if a server asks for one
    DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD status = 0, size = sizeof status;
    if (request && WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) &&
        WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr) &&
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                            &size, WINHTTP_NO_HEADER_INDEX)) {
        answered = true;
        char piece[4096];
        DWORD read = 0;
        while (status == 200 && body.size() < Most && WinHttpReadData(request, piece, sizeof piece, &read) && read) body.append(piece, read);
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    return body;
}

}  // namespace

struct Meetings::Impl {
    const std::function<double()> clock;
    std::function<void()> changed;           // over `gate`; none once the Meetings is gone
    std::mutex gate;
    std::wstring address;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    mutable std::mutex mutex;                // over the next two
    std::vector<Event> list;
    double offset = 0;                       // of `clock` against the time of day

    Impl(std::function<double()> c, std::function<void()> ch) : clock(std::move(c)), changed(std::move(ch)) {}
    ~Impl() {
        CloseHandle(stop);
        CloseHandle(wake);
    }

    Next next() const {
        std::lock_guard lock(mutex);
        const double now = clock();
        for (const Event& e : list)
            if (now < e.start + offset + Stays) return { e.id, e.title, e.start + offset, e.end + offset };
        return {};
    }

    void run() {
        const HINTERNET session = WinHttpOpen(L"DynamicIslandForWindows/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                              WINHTTP_NO_PROXY_BYPASS, 0);
        WinHttpSetTimeouts(session, 10000, 10000, 10000, 10000);
        const HANDLE waits[] = { stop, wake };
        Next told;
        for (double due = clock();;) {
            std::optional<std::vector<Event>> got;
            if (clock() >= due) {
                bool answered;
                got = events(get(session, address, answered));
                due = clock() + (answered ? Every : Sooner);
            }
            {
                // the offset is kept while it is about the same, so that the times given out do not tremble; after sleep
                // or a changed time of day it is not. It changes with the list, so no list is ever read without one.
                const double off = clock() - wall();
                std::lock_guard lock(mutex);
                if (std::abs(off - offset) > 1) offset = off;
                if (got) list = std::move(*got);
            }
            const Next n = next();
            if (std::tie(n.id, n.title, n.start, n.end) != std::tie(told.id, told.title, told.start, told.end)) {
                told = n;
                std::lock_guard lock(gate);
                if (changed) changed();
            }
            const double until = n.id.empty() ? due : std::min(due, n.start + Stays);
            const DWORD woke = WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(std::ceil(std::max(0.0, until - clock()) * 1000)));
            if (woke == WAIT_OBJECT_0) break;
            if (woke == WAIT_OBJECT_0 + 1) due = clock();
        }
        WinHttpCloseHandle(session);
    }
};

Meetings::Meetings(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder)
    : d(std::make_shared<Impl>(std::move(clock), std::move(changed))) {
    constexpr const char* Blank = " \t\r\n\v\f";   // the address is the first word of the file
    std::string address = slurp(folder / L"calendar-address.txt", 65536).value_or("");
    address.erase(0, address.find_first_not_of(Blank));
    address.erase(std::min(address.size(), address.find_first_of(Blank)));
    if (address.starts_with("\xEF\xBB\xBF")) address.erase(0, 3);   // Notepad's mark
    if (!address.starts_with("https://script.google.com/")) return;   // no file or not such an address: no thread
    d->address.assign(address.begin(), address.end());
    std::thread([d = d] { d->run(); }).detach();   // a question under way is not waited for when the program ends
}
Meetings::~Meetings() {
    {
        std::lock_guard lock(d->gate);
        d->changed = nullptr;
    }
    SetEvent(d->stop);
}

Meetings::Next Meetings::now() const { return d->next(); }

void Meetings::resumed() { SetEvent(d->wake); }

void Meetings::open(const std::string& id) {
    std::wstring link;
    {
        std::lock_guard lock(d->mutex);
        for (const Event& e : d->list)
            if (e.id == id) link = e.link;
    }
    shellOpen(safe(link));
}
