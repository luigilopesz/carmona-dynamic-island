// The weather and the place's name against small servers of our own on 127.0.0.1, and the settings' sixth line, as tests. Every place is made
// up: Windows is never asked where the PC is, and nothing goes off this PC. Its folder is under build\weather\.
#include "../src/prefs.h"
#include "../src/weather.h"
#include <winsock2.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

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
std::atomic<double> later{ 0 };   // added to the clock
double clock_() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + later; }

const char* const Good = R"({"latitude":52.5,"current":{"time":1798474500,"interval":900,"temperature_2m":8.3,"weather_code":3,"is_day":0}})";

const char* const Pantin = R"({"countryName":"France","principalSubdivision":"Ile-de-France","city":"Pantin","locality":"Pantin 9","localityInfo":{}})";

struct Answer { std::string body = Good; int status = 200; double wait = 0; };

struct Server {
    std::mutex mutex;                        // over the next two
    std::vector<std::string> log;            // each request's first line
    std::deque<Answer> answers;              // one each; then the good one
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    unsigned short port = 0;
    std::atomic<int> busy{ 0 };
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread acceptor;

    Server() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 16);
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
        until([this] { return !busy; });
        CloseHandle(quit);
    }
    void serve(SOCKET s) {
        std::string in;
        char buffer[4096];
        while (in.find("\r\n\r\n") == std::string::npos) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
        }
        Answer a;
        {
            const std::lock_guard lock(mutex);
            log.push_back(in.substr(0, in.find("\r\n")));
            if (!answers.empty()) a = answers.front(), answers.pop_front();
        }
        if (a.wait > 0 && WaitForSingleObject(quit, static_cast<DWORD>(a.wait * 1000)) == WAIT_OBJECT_0) return;
        const std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\nContent-Length: " + std::to_string(a.body.size()) +
                                "\r\nConnection: close\r\n\r\n" + a.body;
        send(s, out.data(), static_cast<int>(out.size()), 0);
        shutdown(s, SD_SEND);
    }
    size_t count() {
        const std::lock_guard lock(mutex);
        return log.size();
    }
    std::string line(size_t i) {
        const std::lock_guard lock(mutex);
        return i < log.size() ? log[i] : std::string();
    }
    std::wstring url() const { return L"http://127.0.0.1:" + std::to_wstring(port); }
};

// The weather of a made-up place, asked of the stand-in.
struct Rig {
    Server server, names, places;            // names, unless told: an answer without a country, so no name
    std::atomic<int> changes{ 0 }, located{ 0 };
    std::unique_ptr<Weather> w;
    explicit Rig(Weather::Place at = { 52.5218, 13.4132 }, bool fahrenheit = false) {
        w = std::make_unique<Weather>(clock_, [this] { ++changes; }, [this, at] { ++located; return std::optional(at); }, fahrenheit, server.url(), names.url(), places.url());
    }
};

void theQuestion() {
    const std::string start = "GET /v1/forecast?", end = "&current=temperature_2m,weather_code,is_day&timeformat=unixtime";
    std::setlocale(LC_ALL, "German");   // a region that writes its decimals with a comma
    {
        Rig r;
        r.w->use(true);
        until([&] { return r.server.count() == 1; });
        check(r.server.line(0) == start + "latitude=52.5&longitude=13.4" + end + " HTTP/1.1", "the place leaves rounded to one decimal, with a dot");
    }
    {
        Rig r({ -33.8651, -151.2093 }, true);
        r.w->use(true);
        until([&] { return r.server.count() == 1; });
        check(r.server.line(0) == start + "latitude=-33.9&longitude=-151.2" + end + "&temperature_unit=fahrenheit HTTP/1.1",
              "  below zero too, and Fahrenheit where the region measures as the US does");
    }
    std::setlocale(LC_ALL, "C");
}

void theAnswer() {
    Rig r;
    r.w->use(true);
    until([&] { return r.changes > 0; });
    const auto sky = r.w->now();
    check(sky && *sky == Sky{ 8, 3, false }, "a good answer: whole degrees, the code, the night");
    later = 7100;
    const bool young = r.w->now().has_value();
    later = 7300;
    check(young && !r.w->now(), "  older than 2 hours it is none");
    later = 0;
    r.server.answers.push_back({ R"({"current":{"temperature_2m":-0.4,"weather_code":0,"is_day":1}})" });
    r.w->resumed();
    check(until([&] { return r.changes > 1; }) && r.w->now() == Sky{ 0, 0, true } && r.located == 2, "  after waking: the place and the weather anew, 0 and never -0");

    const Answer bad[] = {
        { "<html>a sign-in page</html>" },
        { R"({"current":{"weather_code":3,"is_day":0}})" },
        { R"({"current":{"temperature_2m":"8.3","weather_code":3,"is_day":0}})" },
        { R"({"current":{"temperature_2m":1e999,"weather_code":3,"is_day":0}})" },
        { R"({"current":{"temperature_2m":61,"weather_code":3,"is_day":0}})" },
        { Good, 500 },
    };
    for (const Answer& a : bad) {
        Rig b;
        b.server.answers.push_back(a);
        b.w->use(true);
        const bool asked = until([&] { return b.server.count() == 1; });
        Sleep(200);
        check(asked && !b.w->now() && b.changes == 0, "no answer: " + std::to_string(a.status) + " " + a.body);
    }
}

void theName() {
    const auto town = [](Rig& r) { const auto sky = r.w->now(); return sky ? sky->town : L"(no weather)"; };
    {
        Rig r;
        r.names.answers.push_back({ Pantin, 200, 1 });
        r.w->use(true);
        until([&] { return r.changes > 0; });
        check(r.w->now() == Sky{ 8, 3, false } && r.changes == 1, "the weather is there before a slow name");
        check(until([&] { return r.changes > 1; }) && town(r) == L"Pantin", "  and then the city's name");
        check(r.names.line(0) == "GET /data/reverse-geocode-client?latitude=52.5&longitude=13.4&localityLanguage=en HTTP/1.1",
              "  asked with the rounded place");
        const std::string said = r.server.line(0) + r.names.line(0);
        check(r.server.count() == 1 && r.names.count() == 1 && said.find("52.5218") == std::string::npos && said.find("13.4132") == std::string::npos,
              "  the exact place is in neither server's log");
        r.w->resumed();
        until([&] { return r.changes > 2; });
        Sleep(200);
        check(r.server.count() == 2 && r.names.count() == 1 && town(r) == L"Pantin", "  a good name is not asked for again, and the next weather has it");
    }
    {
        Rig r;
        r.names.answers.push_back({ R"({"countryName":"France","city":"","locality":"Les Lilas"})" });
        r.w->use(true);
        check(until([&] { return town(r) == L"Les Lilas"; }), "no city: the locality");
    }
    {
        Rig r;
        r.names.answers.push_back({ R"({"city":"","locality":"North Atlantic Ocean"})" });
        r.w->use(true);
        until([&] { return r.names.count() == 1; });
        Sleep(200);
        const bool none = town(r).empty() && r.changes == 1;
        r.w->resumed();
        until([&] { return r.changes > 1; });
        Sleep(200);
        check(none && r.server.count() == 2 && r.names.count() == 1, "no country: no name, and not asked for again");
    }
    {
        Rig r;
        r.names.answers.push_back({ Pantin, 500 });
        r.names.answers.push_back({ Pantin });
        r.w->use(true);
        until([&] { return r.names.count() == 1; });
        Sleep(200);
        const bool none = town(r).empty();
        r.w->resumed();
        check(until([&] { return town(r) == L"Pantin"; }) && none && r.names.count() == 2, "a 500: asked again with the next weather");
    }
}

// Made up, both of them; the second is below zero, to the south and to the west
void aTown() {
    const std::string start = "GET /v1/forecast?", end = "&current=temperature_2m,weather_code,is_day&timeformat=unixtime HTTP/1.1";
    const Town first{ 5568, 1257, L"Copenhagen" }, second{ -505, -7, L"Århus" };
    const char* const Warm = R"({"current":{"temperature_2m":20,"weather_code":0,"is_day":1}})";
    Rig r;
    const auto name = [&r] { const auto sky = r.w->now(); return sky ? sky->town : L"(no weather)"; };
    r.server.answers.push_back({ Good });
    r.w->use(true, first);
    until([&] { return r.changes > 0; });
    check(r.changes == 1 && name() == L"Copenhagen", "a chosen town: its name is there with the first weather");
    check(r.server.line(0) == start + "latitude=55.68&longitude=12.57" + end, "  asked about with its own place, two decimals");

    r.server.answers.push_back({ Warm, 200, .5 });
    r.w->use(true, second);
    check(!r.w->now(), "another town: the old sky is gone at once");
    check(until([&] { return name() == second.name; }) && r.w->now() == Sky{ 20, 0, true, second.name }, "  and then its own weather");
    check(r.server.line(1) == start + "latitude=-5.05&longitude=-0.07" + end, "  below zero too");

    r.server.answers.push_back({ Good, 200, .5 });   // the first one's, still on its way when the second is chosen again
    r.server.answers.push_back({ Warm, 200, .5 });
    r.w->use(true, first);
    until([&] { return r.server.count() == 3; });
    r.w->use(true, second);
    bool mixed = false;
    const bool there = until([&] {
        const auto sky = r.w->now();
        mixed |= sky && !(*sky == Sky{ 20, 0, true, second.name });
        return sky && sky->town == second.name && sky->degrees == 20;
    });
    check(there && !mixed, "  and the old one's answer, coming late, is not shown");
    check(r.located == 0 && r.names.count() == 0, "with a town: Windows is not asked for the place, nor anyone for a name");

    r.w->use(true);
    check(until([&] { return r.server.count() == 5; }) && r.server.line(4) == start + "latitude=52.5&longitude=13.4" + end && r.located == 1,
          "back to none: Windows' place, one decimal");
    check(until([&] { return r.names.count() == 1; }), "  and its name is asked for");
}

// The towns of a name, as typed on the card: made up or far away
void theSearch() {
    Rig r;
    r.w->use(true);
    std::optional<Weather::Matches> got;
    const auto come = [&] { got.reset(); return until([&] { return (got = r.w->found()).has_value(); }); };
    r.places.answers.push_back({ R"({"results":[{"name":"Spring\u0007field","latitude":37.21533,"longitude":-93.29824,"admin1":"Missouri","country":"United States"},{"name":"Halfway","latitude":1},{"name":"\u00C5rhus","latitude":56.15674,"longitude":10.21076}]})" });
    r.w->search(L"S\u00E3o P");
    check(come() && r.places.line(0) == "GET /v1/search?name=S%C3%A3o%20P&count=3&language=en&format=json HTTP/1.1", "a search: the name, percent-encoded as UTF-8");
    check(got && !got->failed && got->towns.size() == 2 && got->towns[0].town == Town{ 3722, -9330, L"Springfield" } &&
              got->towns[0].where == L"Missouri, United States" && got->towns[1].town == Town{ 5616, 1021, L"\u00C5rhus" } && got->towns[1].where.empty(),
          "  its rows: a control character gone, the one without a longitude left out, region and country not needed");
    check(!r.w->found(), "  and handed over once");

    r.places.answers.push_back({ R"({"results":[{"name":"Old","latitude":1,"longitude":1}]})", 200, .5 });
    r.w->search(L"Cop");
    r.w->search(L"Cope");
    until([&] { return r.places.count() == 2; });
    check(r.places.line(1).find("name=Cope&") != std::string::npos, "of two quick ones only the last is asked");
    r.places.answers.push_back({ R"({"generationtime_ms":0.5})" });
    r.w->search(L"Zzzz");   // while the one before is still on its way
    check(come() && !got->failed && got->towns.empty() && r.places.count() == 3, "  an answer to what is no longer typed is dropped; no results: no town");
    r.places.answers.push_back({ Good, 500 });
    r.w->search(L"Zzzzz");
    check(come() && got->failed, "  a 500: no connection, not no town");
}

void offAndGone() {
    {
        Rig r;
        r.w->pause(false), r.w->resumed();
        Sleep(200);
        const bool never = r.server.count() == 0 && r.located == 0;
        r.w->pause(true), r.w->use(true), r.w->resumed();
        Sleep(200);
        check(never && r.server.count() == 0 && r.located == 0, "off, or the island paused: the place is not looked for and nothing is asked");
        r.w->pause(false);
        check(until([&] { return r.changes > 0; }) && r.server.count() == 1, "  and on again it is");
        r.w->use(false);
        const bool forgotten = !r.w->now();
        r.w->resumed();
        Sleep(200);
        check(forgotten && r.server.count() == 1, "  off again: what was heard is forgotten, and nothing is asked");
    }
    {
        Rig r;
        r.server.answers.push_back({ Good, 200, 5 });
        r.w->use(true);
        until([&] { return r.server.count() == 1; });
        const ULONGLONG from = GetTickCount64();
        r.w.reset();
        check(GetTickCount64() - from < 1000, "quitting while it waits for the net takes no second");
    }
    {
        std::atomic<bool> looking{ false }, gone{ false };
        const HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const ULONGLONG from = GetTickCount64();
        {
            Weather w(clock_, [] {}, [&, release]() -> std::optional<Weather::Place> {
                looking = true;
                WaitForSingleObject(release, 5000);
                gone = true;
                return {};
            }, false, L"http://127.0.0.1:1", L"http://127.0.0.1:1", L"http://127.0.0.1:1");
            w.use(true);
            until([&] { return looking.load(); });
        }
        check(looking && GetTickCount64() - from < 1000, "  nor while Windows looks for the place");
        SetEvent(release);
        until([&] { return gone.load(); });
    }
}

// the settings: the sixth line is the weather's
void settings() {
    const fs::path folder = fs::current_path() / L"build" / L"weather" / L"settings";
    fs::create_directories(folder);
    const auto read = [&](const std::string& text) {
        spill(folder / L"settings.txt", text);
        return readPrefs(folder);
    };
    const Prefs five = read("90\r\nlyrics\r\n\r\n163\r\n119\r\n"), six = read("90\r\nlyrics\r\n\r\n163\r\n119\r\nweather\r\n");
    check(!five.weather && five.size == 90 && five.keys == std::vector<int>{ 163 } && five.askKeys == std::vector<int>{ 119 }, "without a sixth line: as before, and no weather");
    check(six.weather && six.size == 90 && six.keys == five.keys && six.askKeys == five.askKeys, "with it: the weather is on");
    check(!read("100\r\nwave\r\n").weather && !read("100\r\nwave\r\n\r\n\r\n\r\nsunshine\r\n").weather, "  anything else there: off");
    check(prefsText(100, false, "", "", "", false) == "100\r\nwave\r\n" && prefsText(80, true, "DP-1", "", "", false) == "80\r\nlyrics\r\nDP-1\r\n" &&
          prefsText(100, false, "", "163", "", false) == "100\r\nwave\r\n\r\n163\r\n" && prefsText(100, false, "", "", "119", false) == "100\r\nwave\r\n\r\n\r\n119\r\n",
          "written without the weather as before");
    check(prefsText(100, false, "", "", "", true) == "100\r\nwave\r\n\r\n\r\n\r\nweather\r\n" && read(prefsText(110, true, "DP-1", "163", "119", true)).weather,
          "and with it in the sixth line, after all the others");

    const Town town{ -505, -7, L"Nyt \u00C5rhus" };
    const std::string written = prefsText(100, false, "", "", "", true, town);
    const Prefs back = read(written);
    check(written == "100\r\nwave\r\n\r\n\r\n\r\nweather -505 -7 Nyt \u00C5rhus\r\n" && back.weather && back.town == town,
          "a town: in the same line, and read back");
    check(prefsText(100, false, "", "", "", false, town) == "100\r\nwave\r\n", "  not written while the weather is off");
    const std::string head = "100\r\nwave\r\n\r\n\r\n\r\n", longest(80, 'a');
    const auto edge = read(head + "weather 9000 -18000 " + longest + "\r\n").town;
    check(edge && *edge == Town{ 9000, -18000, std::wstring(80, L'a') }, "  the furthest places and the longest name");
    for (const std::string& rubbish : { std::string("weather "), std::string("weather 5568 Copenhagen"), std::string("weather 5568 1257"),
                                        std::string("weather 5568 1257 "), std::string("weather 55.68 12.57 Copenhagen"),
                                        std::string("weather 9001 1257 Copenhagen"), std::string("weather -9001 1257 Copenhagen"),
                                        std::string("weather 5568 18001 Copenhagen"), std::string("weather 5568 -18001 Copenhagen"),
                                        "weather 5568 1257 a" + longest, std::string("weather 5568 1257 Copen\thagen") }) {
        const Prefs p = read(head + rubbish + "\r\n");
        check(p.weather && !p.town, "  no town, weather on: " + rubbish);
    }
    check(!read(head + "weathered 5568 1257 Copenhagen\r\n").weather, "  another word: off");
}

void bounded() {   // this run and everything it starts: 500 MB, and nothing outlives it
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limit.JobMemoryLimit = 500u << 20;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) check(false, "the run is bounded");
    std::thread([] {
        Sleep(60000);
        puts("FAIL the run took too long");
        fflush(stdout);
        ExitProcess(1);
    }).detach();
}

}  // namespace

int main() {
    bounded();
    winrt::init_apartment();
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    theQuestion();
    theAnswer();
    theName();
    aTown();
    theSearch();
    offAndGone();
    settings();
    printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
