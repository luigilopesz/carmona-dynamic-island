// The charger and the battery, Bluetooth headphones, the microphone and the camera, from Windows' own messages.
#pragma once
#include "frame.h"   // Power
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

class Signals {
public:
    // `changed` comes from another thread and may only post a message.
    explicit Signals(std::function<void()> changed);
    ~Signals();                              // afterwards `changed` is never called again
    void resumed();                          // the PC woke up
    // plugged, low, connected: count up with each piece of news
    struct News { unsigned plugged = 0, low = 0, connected = 0; Power power; std::wstring device; int devicePercent = -1; bool mic = false, camera = false; };
    News now() const;                        // from any thread, never waits for Windows
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

// What counts as news, with no Windows in it, so that a test can feed it what Windows would say. ms: any clock.
// What is there at the start is no news, and neither is what changes in the 10 s after waking.
class SignalRules {
public:
    // an active sound output: Windows' id of the physical device, its name, what its driver says of the way to it
    struct Output { std::wstring device, name, bus; };
    Signals::News news;                      // mic, camera and devicePercent are set from outside
    void resumed(uint64_t ms);
    void mains(bool on, uint64_t ms);        // the charger is in
    void percent(int p, uint64_t ms);        // of the battery
    // Every sound output there is now. The Bluetooth device that has just come, to ask for its battery; else empty.
    std::wstring outputs(const std::vector<Output>& there, uint64_t ms);
private:
    uint64_t quiet_ = 0;                     // no news before this
    int mains_ = -1;                         // -1: not said yet
    int floor_ = -1;                         // the lowest percent since the charger was last in
    std::set<std::wstring> devices_;         // the Bluetooth ones of the last look
    bool looked_ = false;
};
