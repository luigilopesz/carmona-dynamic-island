// The weather where the PC is, for the empty island's pill and card (docs/plan.md). Off until the menu's row is ticked.
// Then Windows is asked for the place, roughly, Open-Meteo for the weather there and, once for each place, BigDataCloud for
// its name, on a thread of its own. The place is rounded to one decimal (about 10 km) before anything leaves the PC; it and
// its name are kept in memory only and are written nowhere. A chosen town goes before all of that: Open-Meteo alone is
// asked, with the town's own place. What is typed to choose one goes to Open-Meteo's search.
#pragma once
#include "frame.h"   // Sky, Town
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Weather {
public:
    struct Place { double latitude, longitude; };
    // What a search for a town came to. failed: no answer to be had; else its towns, none of that name where empty.
    struct Matches { bool failed = false; std::vector<Found> towns; };
    // clock: seconds, the island's one clock. changed: from another thread, may only post a message. locate: the PC's
    // place, on the weather's own thread; nothing: not to be had. api, names: a test's stand-ins.
    Weather(std::function<double()> clock, std::function<void()> changed, std::function<std::optional<Place>()> locate,
            bool fahrenheit, std::wstring api = L"https://api.open-meteo.com", std::wstring names = L"https://api.bigdatacloud.net",
            std::wstring towns = L"https://geocoding-api.open-meteo.com");
    ~Weather();                          // at once; afterwards `changed` is never called again
    // off: nothing is asked, and what was heard is forgotten. With a town Windows is not asked for the place, nor
    // BigDataCloud for its name; another town than before is asked about at once.
    void use(bool on, std::optional<Town> town = {});
    // The towns of that name, three at most, asked .3 s later so that only the last of quick ones is; empty: none wanted.
    void search(std::wstring name);
    std::optional<Matches> found();      // what the last search() came to, once; nothing: not there yet
    void pause(bool on);                 // the island's: nothing is asked meanwhile
    void resumed();                      // the PC woke up
    std::optional<Sky> now() const;      // from any thread; none that is older than 2 hours
private:
    struct Impl;
    std::shared_ptr<Impl> d;             // the thread holds it too: it is not waited for
};

// Windows' own. The PC's place: one up to an hour old will do, 30 s at most.
std::optional<Weather::Place> windowsPlace();
// Whether it may be had: asked on the window's thread; `done` comes from another.
void askForPlace(std::function<void(bool)> done);
bool usMeasures();   // this region's measures are the US ones
