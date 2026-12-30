#include "weather.h"
#include "post.h"
#include <winrt/Windows.Devices.Geolocation.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <limits>
#include <mutex>
#include <thread>

namespace geo = winrt::Windows::Devices::Geolocation;
namespace json = winrt::Windows::Data::Json;

namespace {

// s: how often the weather is asked for and, after a failure, again; how often the place; how old an answer may be shown;
// how long a question may take
constexpr double Every = 1800, Sooner = 300, PlaceEvery = 6 * 3600, Old = 2 * 3600, Within = 20;
// how long after the last search() its towns are asked for
constexpr double Typed = .3, Never = std::numeric_limits<double>::infinity();

// A coordinate as the address writes it, to the tenth (one = 10) or the hundredth (100): with a dot, whatever the region.
// By hand: std::format's numbers would add some 200 KB to the program.
std::wstring written(double x, int one) {
    const long parts = std::lround(x * one), whole = std::labs(parts);
    return (parts < 0 ? L"-" : L"") + std::to_wstring(whole / one) + L'.' + std::to_wstring(one + whole % one).substr(1);
}

std::optional<double> number(const json::IJsonValue& of, const wchar_t* name) {
    const auto v = member(of, name);
    if (!v || v.ValueType() != json::JsonValueType::Number || !std::isfinite(v.GetNumber())) return {};
    return v.GetNumber();
}

// A name from outside as it is shown and kept: no control character, 80 characters at most
std::wstring tidy(std::wstring name) {
    std::erase_if(name, [](wchar_t c) { return std::iswcntrl(c) != 0; });
    if (name.size() > 80) name.resize(80 - IS_HIGH_SURROGATE(name[79]));
    return name;
}

// The answer is untrusted: anything missing, of another kind or beyond what the earth has is no answer.
std::optional<Sky> read(const std::string& body, bool fahrenheit) {
    const auto current = member(parsed(body), L"current");
    const auto degrees = number(current, L"temperature_2m"), code = number(current, L"weather_code"), day = number(current, L"is_day");
    if (!degrees || !code || !day || *code < 0 || *code > 99 || *degrees < (fahrenheit ? -130 : -90) || *degrees > (fahrenheit ? 140 : 60)) return {};
    return Sky{ static_cast<int>(std::lround(*degrees)), static_cast<int>(*code), *day != 0 };
}

// The place's name, as untrusted: its city, else its locality. None out at sea, where there is no country.
std::wstring townIn(const std::string& body) {
    const auto answer = parsed(body);
    if (text(member(answer, L"countryName")).empty()) return {};
    std::wstring name = text(member(answer, L"city"));
    if (name.empty()) name = text(member(answer, L"locality"));
    return tidy(name);
}

// The letters as an address takes them: UTF-8, all but the plain ones as %XX
std::wstring encoded(const std::wstring& name) {
    std::wstring out;
    for (const unsigned char c : winrt::to_string(name))
        if (c < 128 && (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~')) out += c;
        else out += { L'%', L"0123456789ABCDEF"[c >> 4], L"0123456789ABCDEF"[c & 15] };
    return out;
}

// The search's answer, as untrusted: a row needs a name and both coordinates within the earth
Weather::Matches matches(const Reply& r) {
    const auto answer = parsed(r.body);
    if (r.status != 200 || !answer || answer.ValueType() != json::JsonValueType::Object) return { true };
    Weather::Matches out;
    const auto results = member(answer, L"results");
    if (!results || results.ValueType() != json::JsonValueType::Array) return out;
    for (const auto& one : results.GetArray()) {
        const std::wstring name = tidy(text(member(one, L"name"))), country = tidy(text(member(one, L"country")));
        const auto latitude = number(one, L"latitude"), longitude = number(one, L"longitude");
        if (name.empty() || !latitude || !longitude || std::abs(*latitude) > 90 || std::abs(*longitude) > 180) continue;
        std::wstring where = tidy(text(member(one, L"admin1")));
        if (!country.empty()) where += (where.empty() ? L"" : L", ") + country;
        out.towns.push_back({ { static_cast<int>(std::lround(*latitude * 100)), static_cast<int>(std::lround(*longitude * 100)), name }, where });
        if (out.towns.size() == 3) break;
    }
    return out;
}

}  // namespace

struct Weather::Impl {
    const std::function<double()> clock;
    const std::function<std::optional<Place>()> locate;
    const bool fahrenheit;
    const std::wstring api, names, towns;
    std::mutex gate;
    std::function<void()> changed;           // over `gate`; none once the Weather is gone
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool started = false;                    // the thread; the island's thread's alone

    mutable std::mutex mutex;                // over what follows; never held during a request
    bool on = false, paused = false, again = false;   // again: everything anew
    std::optional<Town> chosen;              // goes before Windows' place
    std::optional<Sky> sky;
    double heard = 0;
    std::wstring sought;                     // what was last searched for
    double soughtDue = Never;                // when it is asked about; Never: nothing to ask
    std::optional<Matches> matched;          // what that came to, until it is handed over

    // the thread's alone
    std::optional<Town> mine;                // `chosen`, as what follows was made for it
    std::optional<Place> place;              // the town's, else Windows' rounded one, which is nowhere but here
    std::optional<std::wstring> town;        // what `place` is called, once heard; empty: it has no name
    double placeDue = 0, due = 0;

    Impl(std::function<double()> c, std::function<void()> ch, std::function<std::optional<Place>()> l, bool f, std::wstring a, std::wstring n,
         std::wstring t)
        : clock(std::move(c)), locate(std::move(l)), fahrenheit(f), api(std::move(a)), names(std::move(n)), towns(std::move(t)), changed(std::move(ch)) {}
    ~Impl() {
        CloseHandle(stop);
        CloseHandle(wake);
    }

    void look() {
        if (mine) {
            place = Place{ mine->latitude / 100.0, mine->longitude / 100.0 };
            town = mine->name;
            placeDue = clock() + PlaceEvery;
            return;
        }
        const auto at = locate();
        if (at) {
            const Place to{ std::round(at->latitude * 10) / 10, std::round(at->longitude * 10) / 10 };
            if (!place || to.latitude != place->latitude || to.longitude != place->longitude) town.reset();
            place = to;
        }
        placeDue = clock() + (at ? PlaceEvery : Sooner);
    }

    void news() {
        std::lock_guard lock(gate);
        if (changed) changed();
    }

    void ask() {
        const int one = mine ? 100 : 10;
        const std::wstring where = L"latitude=" + written(place->latitude, one) + L"&longitude=" + written(place->longitude, one);
        const std::wstring path = L"/v1/forecast?" + where +
                                  L"&current=temperature_2m,weather_code,is_day&timeformat=unixtime" + (fahrenheit ? L"&temperature_unit=fahrenheit" : L"");
        const Reply r = post(api, path.c_str(), {}, {}, Within, stop);
        auto got = r.status == 200 ? read(r.body, fahrenheit) : std::nullopt;
        due = clock() + (got ? Every : Sooner);
        if (!got) return;
        if (town) got->town = *town;
        bool unnamed;
        {
            std::lock_guard lock(mutex);
            if (!on || mine != chosen) return;   // another town meanwhile: this is the old one's
            sky = got, heard = clock();
            unnamed = !town && !paused;
        }
        news();
        if (unnamed) askName(where);
    }

    // After the weather, which does not wait for it
    void askName(const std::wstring& where) {
        const Reply r = post(names, (L"/data/reverse-geocode-client?" + where + L"&localityLanguage=en").c_str(), {}, {}, Within, stop);
        if (r.status != 200) return;   // again with the next weather
        town = townIn(r.body);
        if (town->empty()) return;
        {
            std::lock_guard lock(mutex);
            if (!sky) return;          // switched off meanwhile
            sky->town = *town;
        }
        news();
    }

    void lookUp(const std::wstring& name) {
        const Reply r = post(towns, (L"/v1/search?name=" + encoded(name) + L"&count=3&language=en&format=json").c_str(), {}, {}, Within, stop);
        {
            std::lock_guard lock(mutex);
            if (name != sought) return;   // no longer what is typed
            matched = matches(r);
        }
        news();
    }

    // One thing at a time, and asleep until the next one is due
    void run() {
        winrt::init_apartment();
        const HANDLE waits[] = { stop, wake };
        for (;;) {
            bool active;
            std::wstring name;   // to be looked up now
            double nameDue;
            {
                std::lock_guard lock(mutex);
                nameDue = soughtDue;
                if (clock() >= nameDue) name = sought, soughtDue = Never;
                active = on && !paused;
                if (std::exchange(again, false)) placeDue = due = 0;
                if (!on || mine != chosen) place.reset(), town.reset();
                mine = chosen;
            }
            DWORD ms = INFINITE;
            const auto wait = [this](double until) { return static_cast<DWORD>(std::ceil(std::max(0.0, until - clock()) * 1000)); };
            if (!name.empty()) lookUp(name), ms = 0;   // before anything else that is due: somebody is waiting for it
            else {
                if (active) {
                    ms = 0;
                    if (clock() >= placeDue) look();
                    else if (place && clock() >= due) ask();
                    else ms = wait(place ? std::min(placeDue, due) : placeDue);
                }
                if (nameDue < Never) ms = std::min(ms, wait(nameDue));
            }
            if (WaitForMultipleObjects(2, waits, FALSE, ms) == WAIT_OBJECT_0) break;
        }
        winrt::uninit_apartment();
    }

    // what the island's thread changes; the thread is there from the first time it is on
    template <class F> static void tell(const std::shared_ptr<Impl>& self, F change) {
        {
            std::lock_guard lock(self->mutex);
            change(*self);
            if (self->on && !std::exchange(self->started, true)) std::thread([d = self] { d->run(); }).detach();
        }
        SetEvent(self->wake);
    }
};

Weather::Weather(std::function<double()> clock, std::function<void()> changed, std::function<std::optional<Place>()> locate, bool fahrenheit,
                 std::wstring api, std::wstring names, std::wstring towns)
    : d(std::make_shared<Impl>(std::move(clock), std::move(changed), std::move(locate), fahrenheit, std::move(api), std::move(names),
                               std::move(towns))) {}
Weather::~Weather() {
    {
        std::lock_guard lock(d->gate);
        d->changed = nullptr;
    }
    SetEvent(d->stop);
}

void Weather::use(bool on, std::optional<Town> town) {
    Impl::tell(d, [&](Impl& i) {
        if (!on || i.chosen != town) i.sky.reset();
        i.on = on, i.chosen = std::move(town);
        if (on) i.again = true;
    });
}
void Weather::search(std::wstring name) {
    Impl::tell(d, [&](Impl& i) {
        i.sought = std::move(name), i.matched.reset();
        i.soughtDue = i.sought.empty() ? Never : i.clock() + Typed;
    });
}
std::optional<Weather::Matches> Weather::found() {
    std::lock_guard lock(d->mutex);
    return std::exchange(d->matched, {});
}
void Weather::pause(bool on) { Impl::tell(d, [on](Impl& i) { i.paused = on; }); }
void Weather::resumed() { Impl::tell(d, [](Impl& i) { i.again = true; }); }

std::optional<Sky> Weather::now() const {
    std::lock_guard lock(d->mutex);
    if (d->sky && d->clock() - d->heard < Old) return d->sky;
    return {};
}

std::optional<Weather::Place> windowsPlace() {
    try {
        const geo::Geolocator finder;   // let go again as this returns
        const auto at = finder.GetGeopositionAsync(std::chrono::hours(1), std::chrono::seconds(30)).get().Coordinate().Point().Position();
        return Weather::Place{ at.Latitude, at.Longitude };
    } catch (const winrt::hresult_error&) {
        return {};
    }
}

void askForPlace(std::function<void(bool)> done) {
    try {
        geo::Geolocator::RequestAccessAsync().Completed([done](const auto& asked, auto status) {
            done(status == winrt::Windows::Foundation::AsyncStatus::Completed && asked.GetResults() == geo::GeolocationAccessStatus::Allowed);
        });
    } catch (const winrt::hresult_error&) {
        done(false);
    }
}

bool usMeasures() {
    DWORD measure = 0;
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&measure),
                           sizeof measure / sizeof(wchar_t)) && measure == 1;
}
