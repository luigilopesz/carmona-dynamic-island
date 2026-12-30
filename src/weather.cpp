#include "weather.h"
#include "post.h"
#include <winrt/Windows.Devices.Geolocation.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>

namespace geo = winrt::Windows::Devices::Geolocation;
namespace json = winrt::Windows::Data::Json;

namespace {

// s: how often the weather is asked for and, after a failure, again; how often the place; how old an answer may be shown;
// how long a question may take
constexpr double Every = 1800, Sooner = 300, PlaceEvery = 6 * 3600, Old = 2 * 3600, Within = 20;

// A coordinate of one decimal as the address writes it: with a dot, whatever the region. By hand: std::format's numbers
// would add some 200 KB to the program.
std::wstring written(double x) {
    const long tenths = std::lround(x * 10), whole = std::labs(tenths);
    return (tenths < 0 ? L"-" : L"") + std::to_wstring(whole / 10) + L'.' + std::to_wstring(whole % 10);
}

// The answer is untrusted: anything missing, of another kind or beyond what the earth has is no answer.
std::optional<Sky> read(const std::string& body, bool fahrenheit) {
    const auto current = member(parsed(body), L"current");
    const auto number = [&](const wchar_t* name) -> std::optional<double> {
        const auto v = member(current, name);
        if (!v || v.ValueType() != json::JsonValueType::Number || !std::isfinite(v.GetNumber())) return {};
        return v.GetNumber();
    };
    const auto degrees = number(L"temperature_2m"), code = number(L"weather_code"), day = number(L"is_day");
    if (!degrees || !code || !day || *code < 0 || *code > 99 || *degrees < (fahrenheit ? -130 : -90) || *degrees > (fahrenheit ? 140 : 60)) return {};
    return Sky{ static_cast<int>(std::lround(*degrees)), static_cast<int>(*code), *day != 0 };
}

// The place's name, as untrusted: its city, else its locality. None out at sea, where there is no country.
std::wstring townIn(const std::string& body) {
    const auto answer = parsed(body);
    if (text(member(answer, L"countryName")).empty()) return {};
    std::wstring name = text(member(answer, L"city"));
    if (name.empty()) name = text(member(answer, L"locality"));
    if (name.size() > 80) name.resize(80 - IS_HIGH_SURROGATE(name[79]));
    return name;
}

}  // namespace

struct Weather::Impl {
    const std::function<double()> clock;
    const std::function<std::optional<Place>()> locate;
    const bool fahrenheit;
    const std::wstring api, names;
    std::mutex gate;
    std::function<void()> changed;           // over `gate`; none once the Weather is gone
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool started = false;                    // the thread; the island's thread's alone

    mutable std::mutex mutex;                // over what follows; never held during a request
    bool on = false, paused = false, again = false;   // again: everything anew
    std::optional<Sky> sky;
    double heard = 0;

    // the thread's alone
    std::optional<Place> place;              // rounded, and nowhere but here
    std::optional<std::wstring> town;        // what `place` is called, once heard; empty: it has no name
    double placeDue = 0, due = 0;

    Impl(std::function<double()> c, std::function<void()> ch, std::function<std::optional<Place>()> l, bool f, std::wstring a, std::wstring n)
        : clock(std::move(c)), locate(std::move(l)), fahrenheit(f), api(std::move(a)), names(std::move(n)), changed(std::move(ch)) {}
    ~Impl() {
        CloseHandle(stop);
        CloseHandle(wake);
    }

    void look() {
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
        const std::wstring where = L"latitude=" + written(place->latitude) + L"&longitude=" + written(place->longitude);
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
            if (!on) return;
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

    // One thing at a time, and asleep until the next one is due
    void run() {
        winrt::init_apartment();
        const HANDLE waits[] = { stop, wake };
        for (;;) {
            bool active;
            {
                std::lock_guard lock(mutex);
                active = on && !paused;
                if (std::exchange(again, false)) placeDue = due = 0;
                if (!on) place.reset(), town.reset();
            }
            DWORD ms = INFINITE;
            if (active) {
                ms = 0;
                if (clock() >= placeDue) look();
                else if (place && clock() >= due) ask();
                else ms = static_cast<DWORD>(std::ceil(std::max(0.0, (place ? std::min(placeDue, due) : placeDue) - clock()) * 1000));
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
                 std::wstring api, std::wstring names)
    : d(std::make_shared<Impl>(std::move(clock), std::move(changed), std::move(locate), fahrenheit, std::move(api), std::move(names))) {}
Weather::~Weather() {
    {
        std::lock_guard lock(d->gate);
        d->changed = nullptr;
    }
    SetEvent(d->stop);
}

void Weather::use(bool on) {
    Impl::tell(d, [on](Impl& i) {
        i.on = on;
        if (on) i.again = true;
        else i.sky.reset();
    });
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
