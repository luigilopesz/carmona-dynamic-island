// The owner's Google Calendar, read only: the sign-in (login.h), then one GET for the
// next events every 5 minutes, on a thread of its own. No token, title or address is ever written down, but for the sealed
// sign-in.
#include "meetings.h"
#include "login.h"
#include "order.h"
#include "post.h"
#include "shots.h"   // shellOpen
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cwchar>
#include <mutex>
#include <optional>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// Google gives a desktop program a client "secret" that it says is none there; it must not lie in the repository.
#if __has_include("google_secret.h")
#include "google_secret.h"   // inline constexpr const char* kGoogleSecret
#else
inline constexpr const char* kGoogleSecret = "";
#endif
const char* googleSecret = kGoogleSecret;

namespace {

namespace json = winrt::Windows::Data::Json;

// the island as registered with Google: public, unlike the secret
constexpr char kClient[] = "394025730372-t6l81ucgaf9pgrdm0bl3qjr49f47qsa4.apps.googleusercontent.com";
constexpr char kScope[] = "https://www.googleapis.com/auth/calendar.events.owned.readonly";
constexpr char kSignIn[] = "https://accounts.google.com/o/oauth2/v2/auth";
constexpr wchar_t kTokens[] = L"https://oauth2.googleapis.com", kApi[] = L"https://www.googleapis.com";
constexpr wchar_t kForm[] = L"Content-Type: application/x-www-form-urlencoded";
// only what is used
constexpr wchar_t kEvents[] = L"/calendar/v3/calendars/primary/events?singleEvents=true&orderBy=startTime&eventTypes=default&maxResults=20"
                              L"&timeZone=UTC&fields=items(id,summary,start/dateTime,end/dateTime,location,description,hangoutLink,"
                              L"conferenceData/entryPoints(entryPointType,uri),attendees(self,responseStatus))";

constexpr double Every = 300, Sooner = 60;   // s between two questions; Sooner: after one that got no answer at all
constexpr double Stays = 300;                // s after its start a meeting is still the next one
constexpr double Within = 10;                // s, the most a request has
constexpr size_t Most = 1 << 20;             // of an answer: 20 events with their descriptions are far smaller
constexpr wchar_t Calendar[] = L"https://calendar.google.com/calendar/r/day";
// what Connect opens in a program built without the client secret: how to get the calendar
constexpr wchar_t kGuide[] = L"https://github.com/luigilopesz/carmona-dynamic-island/blob/main/docs/setup.md#8-meetings";

struct Event { std::string id; std::wstring title, link; double start, end; };   // s since 1970

double wall() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::wstring wide(std::string_view s) { return std::wstring(s.begin(), s.end()); }   // ASCII only
void wipe(std::wstring& secret) {
    SecureZeroMemory(secret.data(), secret.size() * sizeof(wchar_t));
    secret.clear();
}

// who is asking, in every form to the token address
std::string client() {
    return std::string("&client_id=") + kClient + "&client_secret=" + encoded(googleSecret);
}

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

// The first link to one of the meeting services written in a place or a description; empty: none.
std::wstring written(const std::wstring& words) {
    for (size_t at = 0; (at = words.find(L"https://", at)) != std::wstring::npos; ++at) {
        std::wstring link = words.substr(at, words.find_first_of(L" \t\r\n\"'<>\\", at) - at);
        // a description is often a web page's text: "&" stands there as "&amp;", and a full stop may follow the link
        for (size_t amp; (amp = link.find(L"&amp;")) != std::wstring::npos;) link.replace(amp, 5, L"&");
        link.erase(link.find_last_not_of(L".,;:!?)]") + 1);
        const size_t path = link.find_first_of(L"/?#", 8);   // after the host: a bare front page is nobody's meeting
        if (path != std::wstring::npos && link[path] == L'/' && path + 1 < link.size() && safe(link) == link) return link;
    }
    return {};
}

// a time as Google's address takes it
std::string utc(double s) {
    const time_t t = static_cast<time_t>(s);
    tm d{};
    gmtime_s(&d, &t);
    char out[32]{};
    strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &d);
    return out;
}
// Seconds since 1970 of a time as Google writes it, "2026-01-15T09:00:00Z" or with an offset. Nothing: it is none.
std::optional<double> instant(const std::wstring& s) {
    tm d{};
    if (swscanf_s(s.c_str(), L"%4d-%2d-%2dT%2d:%2d:%2d", &d.tm_year, &d.tm_mon, &d.tm_mday, &d.tm_hour, &d.tm_min, &d.tm_sec) != 6) return {};
    d.tm_year -= 1900, d.tm_mon -= 1;
    double t = static_cast<double>(_mkgmtime(&d));
    int hours = 0, minutes = 0;
    if (const size_t at = s.find_first_of(L"+-", 19); at != std::wstring::npos && swscanf_s(s.c_str() + at + 1, L"%2d:%2d", &hours, &minutes) == 2)
        t -= (s[at] == L'+' ? 60 : -60) * (hours * 60 + minutes);
    return t;
}

// the entries of a list; of anything else none
json::JsonArray entries(const json::IJsonValue& v) {
    return v && v.ValueType() == json::JsonValueType::Array ? v.GetArray() : json::JsonArray();
}
bool yes(const json::IJsonValue& v) { return v && v.ValueType() == json::JsonValueType::Boolean && v.GetBoolean(); }

// What Google answered, the soonest first: no all-day one, none the owner declined. Nothing: it was no such list.
std::optional<std::vector<Event>> events(const std::string& body) {
    try {
        const json::IJsonValue all = parsed(body);
        if (!all || all.ValueType() != json::JsonValueType::Object) return {};
        const json::IJsonValue items = member(all, L"items");   // left out where there is none
        if (items && items.ValueType() != json::JsonValueType::Array) return {};
        std::vector<Event> out;
        for (const json::IJsonValue e : entries(items)) {
            // an all-day one has a date and no time
            const auto start = instant(text(member(member(e, L"start"), L"dateTime"))), end = instant(text(member(member(e, L"end"), L"dateTime")));
            if (!start || !end) continue;
            bool declined = false;
            for (const json::IJsonValue a : entries(member(e, L"attendees")))
                declined |= yes(member(a, L"self")) && text(member(a, L"responseStatus")) == L"declined";
            if (declined) continue;
            std::wstring link = text(member(e, L"hangoutLink"));
            for (const json::IJsonValue way : entries(member(member(e, L"conferenceData"), L"entryPoints")))
                if (link.empty() && text(member(way, L"entryPointType")) == L"video") link = text(member(way, L"uri"));
            if (link.empty()) link = written(text(member(e, L"location")) + L' ' + text(member(e, L"description")));
            // every time of a repeated meeting can keep one id at Google, so the start goes into ours
            out.push_back({ winrt::to_string(text(member(e, L"id"))) + "@" + std::to_string(static_cast<long long>(*start)),
                            text(member(e, L"summary")), link, *start, *end });
        }
        stableSort(out, [](const Event& a, const Event& b) { return a.start < b.start; });
        return out;
    } catch (const winrt::hresult_error&) { return {}; }
}

}  // namespace

struct Meetings::Impl {
    const std::function<double()> clock;
    std::function<void()> changed;           // over `gate`; none once the Meetings is gone
    std::mutex gate;
    const std::filesystem::path file;        // the sealed sign-in
    const double wait;                       // how long the browser is waited for
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool started = false;                    // the thread; the island's thread's alone

    mutable std::mutex mutex;                // over what follows; never held during a request
    std::vector<Event> list;
    double offset;                           // of `clock` against the time of day
    std::string refresh;                     // empty: not signed in
    unsigned account = 0;                    // one more with every sign-in and its end: what was asked for an earlier one is dropped
    KeyLine line = KeyLine::None, before = KeyLine::None;   // before: what the page said before the browser was opened
    bool open = false, awake = false, came = false, news = false;   // news: `line` has changed and that is to be told
    std::string revoke;                      // a removed sign-in's token, for Google to be told

    // the thread's alone
    std::wstring access;
    unsigned accessFor = 0;                  // the account it is of
    double due = 0;                          // when to ask next
    Login login;

    Impl(std::function<double()> c, std::function<void()> ch, std::filesystem::path f, double w)
        : clock(std::move(c)), changed(std::move(ch)), file(std::move(f)), wait(w), offset(clock() - wall()) {}
    ~Impl() {
        wipe(access);
        CloseHandle(stop);
        CloseHandle(wake);
    }

    // Once. The thread holds `self` too: a question under way is not waited for when the program ends.
    static void start(const std::shared_ptr<Impl>& self) {
        if (!std::exchange(self->started, true)) std::thread([d = self] { d->run(); }).detach();
    }

    Next next() const {
        std::lock_guard lock(mutex);
        const double now = clock();
        for (const Event& e : list)
            if (now < e.start + offset + Stays) return { e.id, e.title, e.start + offset, e.end + offset };
        return {};
    }

    // under `mutex`
    void say(KeyLine now) { line = now, news = true; }
    // under `mutex`: the sign-in is gone, its file and its meetings with it
    void forget(KeyLine said) {
        refresh.clear();
        ++account;
        list.clear();
        DeleteFileW(file.c_str());
        say(said);
    }

    // The owner's click: Google's own page in the browser. The way back is waited for beside everything else.
    void signIn() {
        const std::string url = login.page(std::string(kSignIn) + "?client_id=" + kClient + "&scope=" + encoded(kScope) +
                                               "&access_type=offline&prompt=consent", 0, wait);
        if (!url.empty()) return shellOpen(wide(url));
        std::lock_guard lock(mutex);
        say(KeyLine::Failed);
    }

    // The browser is back with a code. True: signed in, which takes a refresh token and our scope.
    bool traded(const std::string& form) {
        const Reply r = post(kTokens, L"/token", { kForm }, form + client(), Within, stop);
        const auto all = parsed(r.body);
        const std::wstring scopes = L" " + text(member(all, L"scope")) + L" ";
        const std::string lasting = asToken(text(member(all, L"refresh_token")));
        const bool in = r.status == 200 && !lasting.empty() && scopes.find(L" " + wide(kScope) + L" ") != std::wstring::npos;
        if (!in) return false;
        std::lock_guard lock(mutex);
        refresh = lasting, accessFor = ++account, came = true, due = clock();
        wipe(access);
        access = wide(asToken(text(member(all, L"access_token"))));
        list.clear();
        seal(file, lasting);
        say(KeyLine::Works);
        return true;
    }

    // A new access token, if Google gives one. Returns the answer's status; 0: none came.
    DWORD renew(const std::string& lasting, unsigned mine) {
        const Reply r = post(kTokens, L"/token", { kForm }, "grant_type=refresh_token&refresh_token=" + encoded(lasting) + client(), Within, stop);
        const auto all = parsed(r.body);
        if (r.status == 200) access = wide(asToken(text(member(all, L"access_token"))));
        else if (text(member(all, L"error")) == L"invalid_grant") {   // ended at Google: never to be tried again
            std::lock_guard lock(mutex);
            if (mine == account) forget(KeyLine::Ended);
        }
        return r.status;
    }

    // One question for the next meetings, with a new access token where there is none or Google refuses it.
    void ask() {
        std::string lasting;
        unsigned mine;
        {
            std::lock_guard lock(mutex);
            lasting = refresh, mine = account;
        }
        if (mine != accessFor) wipe(access), accessFor = mine;
        DWORD answered = 0;
        std::optional<std::vector<Event>> got;
        for (bool again = false;; again = true) {
            if (access.empty()) answered = renew(lasting, mine);
            if (access.empty()) break;
            const double now = wall();
            const std::wstring path = kEvents + wide("&timeMin=" + encoded(utc(now)) + "&timeMax=" + encoded(utc(now + 86400)));
            const Reply r = post(kApi, path.c_str(), { L"Authorization: Bearer ", access }, {}, Within, stop, Most);
            answered = r.status;
            if (r.status == 200) got = events(r.body);
            if (r.status != 401 || again) break;
            wipe(access);   // renewed once, and asked again
        }
        std::lock_guard lock(mutex);
        if (got && mine == account) list = std::move(*got);
        due = clock() + (answered ? Every : Sooner);
    }

    void run() {
        const HANDLE waits[] = { stop, wake, login.net };
        Next told;
        for (due = clock();;) {
            std::string gone;
            bool opening;
            {
                std::lock_guard lock(mutex);
                gone.swap(revoke);
                opening = std::exchange(open, false) && line == KeyLine::Browser;
                if (std::exchange(awake, false)) due = clock();
            }
            if (!gone.empty()) {   // whether that is answered changes nothing
                wipe(access);
                post(kTokens, L"/revoke", { kForm }, "token=" + encoded(gone), Within, stop);
            }
            if (opening) signIn();
            const bool listened = login.listening();
            const auto back = login.serve("Google Calendar", "Right-click the island to try again.",
                                          [this](const std::string& form) { return traded(form); });
            if (listened && !login.listening()) {   // over, and not signed in: it failed, or it had no end in its time
                std::lock_guard lock(mutex);
                if (line == KeyLine::Browser) say(back ? KeyLine::Failed : before);
            }
            bool signedIn;
            {
                std::lock_guard lock(mutex);
                signedIn = !refresh.empty();
            }
            if (signedIn && clock() >= due) ask();
            bool tell;
            {
                // the offset is kept while it is about the same, so that the times given out do not tremble; after sleep
                // or a changed time of day it is not
                const double off = clock() - wall();
                std::lock_guard lock(mutex);
                if (std::abs(off - offset) > 1) offset = off;
                tell = std::exchange(news, false);
                signedIn = !refresh.empty();
            }
            const Next n = next();
            if (std::tie(n.id, n.title, n.start, n.end) != std::tie(told.id, told.title, told.start, told.end)) told = n, tell = true;
            if (tell) {
                std::lock_guard lock(gate);
                if (changed) changed();
            }
            double until = login.due() - steadyNow();   // s from now
            if (signedIn) until = std::min(until, due - clock());
            if (!n.id.empty()) until = std::min(until, n.start + Stays - clock());
            const DWORD ms = std::isinf(until) ? INFINITE : static_cast<DWORD>(std::ceil(std::max(0.0, until) * 1000));
            if (WaitForMultipleObjects(3, waits, FALSE, ms) == WAIT_OBJECT_0) break;
        }
    }
};

Meetings::Meetings(std::function<double()> clock, std::function<void()> changed, std::filesystem::path folder, double wait)
    : d(std::make_shared<Impl>(std::move(clock), std::move(changed), folder / L"calendar-login.bin", wait)) {
    const auto stored = unseal(d->file);
    if (stored && stored->empty()) DeleteFileW(d->file.c_str());   // it is there and is no sign-in
    // no sign-in, or no secret to renew it with: no thread, and nothing is asked
    if (!stored || stored->empty() || !*googleSecret) return;
    d->refresh = *stored, d->line = KeyLine::Works;
    Impl::start(d);
}
Meetings::~Meetings() {
    {
        std::lock_guard lock(d->gate);
        d->changed = nullptr;
    }
    SetEvent(d->stop);
}

Meetings::Next Meetings::now() const { return d->next(); }

void Meetings::resumed() {
    {
        std::lock_guard lock(d->mutex);
        d->awake = true;
    }
    SetEvent(d->wake);
}

void Meetings::open(const std::string& id) {
    std::wstring link;
    {
        std::lock_guard lock(d->mutex);
        for (const Event& e : d->list)
            if (e.id == id) link = e.link;
    }
    shellOpen(safe(link));
}

void Meetings::connect() {
    if (!*googleSecret) return shellOpen(kGuide);   // built without it: Google would refuse the sign-in
    {
        std::lock_guard lock(d->mutex);
        if (!d->refresh.empty()) return;
        if (d->line != KeyLine::Browser) d->before = d->line;
        d->line = KeyLine::Browser, d->open = true;
    }
    Impl::start(d);
    SetEvent(d->wake);
}

void Meetings::disconnect() {
    {
        std::lock_guard lock(d->mutex);
        if (d->refresh.empty()) return;
        d->revoke = d->refresh;
        d->forget(KeyLine::None);
    }
    SetEvent(d->wake);
}

KeyLine Meetings::line() const {
    std::lock_guard lock(d->mutex);
    return d->line;
}

bool Meetings::came() {
    std::lock_guard lock(d->mutex);
    return std::exchange(d->came, false);
}
