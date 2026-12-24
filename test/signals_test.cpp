// The rules are fed what Windows would say; then the real thing listens for 20 s. Prints no name and no number of this PC.
#include "../src/signals.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#pragma comment(lib, "user32.lib")

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    fflush(stdout);
    failures += !ok;
}

void charger() {
    SignalRules r;
    r.mains(true, 0);
    check(r.news.plugged == 0 && r.news.power.plugged, "the charger already in at the start is no news");
    r.mains(false, 1);
    check(r.news.plugged == 0 && !r.news.power.plugged, "unplugging is no news");
    r.mains(true, 2);
    r.mains(true, 3);
    check(r.news.plugged == 1 && r.news.power.plugged, "plugging in is news, once");
}

void low() {
    SignalRules r;
    r.mains(false, 0);
    r.percent(21, 0);
    check(r.news.low == 0 && r.news.power.percent == 21, "the first percent is no news");
    r.percent(20, 1);
    check(r.news.low == 1, "down to 20 % on the battery is news");
    r.percent(19, 2);
    r.percent(21, 3);
    r.percent(20, 4);
    check(r.news.low == 1, "once per crossing: not again below, nor after wobbling back over");
    r.percent(9, 5);
    check(r.news.low == 2, "down to 10 % is news too, also when jumped past");
    r.mains(true, 6);
    r.percent(30, 7);
    r.percent(8, 8);
    check(r.news.low == 2, "nothing is low with the charger in");
    r.percent(40, 9);
    r.mains(false, 10);
    r.percent(20, 11);
    check(r.news.low == 3, "after a charge it is news again");

    SignalRules already;
    already.mains(false, 0);
    already.percent(15, 0);
    already.percent(14, 1);
    check(already.news.low == 0, "below 20 % already at the start is no news");
    already.percent(10, 2);
    check(already.news.low == 1, "but 10 % after that is");
}

void waking() {
    SignalRules r;
    r.mains(false, 0);
    r.percent(50, 0);
    r.resumed(100000);
    r.mains(true, 101000);
    r.mains(false, 102000);
    r.percent(9, 103000);
    check(r.news.plugged == 0 && r.news.low == 0 && r.news.power.percent == 9, "for 10 s after waking, changes are taken silently");
    r.mains(true, 110000);
    check(r.news.plugged == 1, "afterwards they are news again");
}

void headphones() {
    const SignalRules::Output speakers{ L"{pc}", L"Speakers", L"HDAUDIO" };
    const SignalRules::Output screen{ L"{hdmi}", L"Screen", L"INTELAUDIO{hdaudio path}" };
    const SignalRules::Output buds{ L"{a}", L"Buds", L"BTHENUM" };
    const SignalRules::Output offload{ L"{a}", L"Buds", L"INTELAUDIO{2}.\\\\?\\intelaudio#BTH" };   // the same device, a second endpoint

    SignalRules already;
    check(already.outputs({ speakers, buds }, 0).empty() && already.news.connected == 0, "headphones already on at the start are no news");

    SignalRules r;
    r.outputs({ speakers }, 0);
    r.outputs({ speakers, screen }, 1);
    check(r.news.connected == 0, "an output that is not Bluetooth is no news");
    const std::wstring came = r.outputs({ speakers, screen, buds, offload }, 2);
    check(came == L"{a}" && r.news.connected == 1 && r.news.device == L"Buds", "Bluetooth headphones connecting are news, once, with their name");
    check(r.outputs({ speakers, offload }, 3).empty() && r.news.connected == 1, "another endpoint of the same device is no news");
    r.outputs({ speakers }, 4);
    check(r.news.connected == 1, "disconnecting is no news");
    r.news.devicePercent = 60;
    r.outputs({ speakers, buds }, 5);
    check(r.news.connected == 2 && r.news.devicePercent == -1, "connecting again is, with no battery number from before");
    r.outputs({ speakers }, 6);
    r.resumed(100000);
    check(r.outputs({ speakers, buds }, 101000).empty() && r.news.connected == 2, "headphones back right after waking are no news");
    check(r.outputs({ speakers, buds }, 120000).empty(), "and do not become news later");
}

double processorMs() {
    FILETIME born, ended, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &born, &ended, &kernel, &user);
    const auto ms = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 1e4; };
    return ms(kernel) + ms(user);
}

// The real thing, on this PC as it is. Nobody is to plug, unplug or connect anything meanwhile.
void real() {
    SYSTEM_POWER_STATUS power{};
    GetSystemPowerStatus(&power);
    std::atomic<int> told = 0;
    Signals signals([&] { ++told; });
    Sleep(3000);   // the first values arrive, and everything is set up
    if (power.BatteryLifePercent <= 100) {   // 255: a PC with no battery
        const Signals::News n = signals.now();
        check(told > 0 && std::abs(n.power.percent - power.BatteryLifePercent) <= 1 && n.power.plugged == (power.ACLineStatus == 1),
            "Windows has said how the battery is and whether the charger is in");
    }
    signals.resumed();
    const double from = processorMs();
    Sleep(20000);
    const double used = processorMs() - from;
    const Signals::News n = signals.now();
    check(!n.plugged && !n.low && !n.connected, "no news in 20 s of nothing happening");
    printf("     processor time over those 20 s: %.0f ms\n", used);
    check(used <= 16, "no processor time at rest");
}

}  // namespace

int main() {
    charger();
    low();
    waking();
    headphones();
    real();
    printf("%d failure(s)\n", failures);
    return failures != 0;
}
