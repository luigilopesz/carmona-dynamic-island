// What is remembered from one run to the next: <folder>\settings.txt, a line each. Missing or rubbish: 100 %, wave,
// Windows' main monitor, no talk key, no assistant key and no weather. The third line, the chosen monitor's name, is there
// once one was chosen; it is empty where only a later one is: the dictation's talk key, its virtual keys with spaces
// between, in the fifth the assistant's likewise, and in the sixth "weather" while that is on. A chosen town follows that
// word: its latitude and longitude in hundredths of a degree, then its name, as in "weather 5568 1257 Copenhagen".
#pragma once
#include "files.h"
#include "weather.h"   // Town
#include <winrt/base.h>
#include <algorithm>
#include <charconv>
#include <cwctype>
#include <string>
#include <vector>

struct Prefs { int size = 100; bool lyrics = false; std::wstring monitor; std::vector<int> keys, askKeys; bool weather = false; std::optional<Town> town; };

inline Prefs readPrefs(const std::filesystem::path& folder) {
    Prefs p;
    if (folder.empty()) return p;
    const std::string all = slurp(folder / L"settings.txt", 4096).value_or("");
    std::string_view rest = all;
    const auto line = [&rest] {   // the next line, without its end
        const size_t end = rest.find('\n');
        std::string_view one = rest.substr(0, end);
        rest.remove_prefix(end == rest.npos ? rest.size() : end + 1);
        if (one.ends_with('\r')) one.remove_suffix(1);
        return one;
    };
    const std::string_view size = line(), look = line(), monitor = line();
    // one to three virtual keys with a space between; anything else: none
    const auto read = [](std::string_view keys) {
        std::vector<int> out;
        while (!keys.empty()) {
            int key = 0;
            const auto [end, error] = std::from_chars(keys.data(), keys.data() + keys.size(), key);
            keys.remove_prefix(end - keys.data());
            if (error != std::errc() || key < 1 || key > 254 || out.size() == 3 || (!keys.empty() && keys.front() != ' ')) return std::vector<int>();
            out.push_back(key);
            if (!keys.empty()) keys.remove_prefix(1);
        }
        return out;
    };
    p.keys = read(line());
    p.askKeys = read(line());
    const std::string_view sky = line();
    p.weather = sky == "weather" || sky.starts_with("weather ");
    if (sky.starts_with("weather ")) {   // a town's place and name; anything else: none
        std::string_view tail = sky.substr(8);
        const auto number = [&tail](int most) -> std::optional<int> {   // and the space after it
            int n = 0;
            const char* const last = tail.data() + tail.size();
            const auto [end, error] = std::from_chars(tail.data(), last, n);
            if (error != std::errc() || n < -most || n > most || end == last || *end != ' ') return {};
            tail.remove_prefix(end + 1 - tail.data());
            return n;
        };
        const auto latitude = number(9000), longitude = number(18000);
        const std::wstring name(winrt::to_hstring(tail));
        if (latitude && longitude && !name.empty() && name.size() <= 80 && std::none_of(name.begin(), name.end(), std::iswcntrl))
            p.town = Town{ *latitude, *longitude, name };
    }
    for (const int percent : { 80, 90, 110 })
        if (size == std::to_string(percent)) p.size = percent;
    p.lyrics = look == "lyrics";
    // Windows' names are shorter than 128; what is longer is rubbish. A name no monitor has is the main one's.
    if (monitor.size() < 128) p.monitor = winrt::to_hstring(monitor);
    return p;
}

// The file as it is written. A line that says nothing is there only where a later one does: never chosen, two lines.
inline std::string prefsText(int size, bool lyrics, const std::string& monitor, const std::string& keys, const std::string& askKeys, bool weather,
                             const std::optional<Town>& town = {}) {
    std::string out = std::to_string(size) + (lyrics ? "\r\nlyrics\r\n" : "\r\nwave\r\n");
    if (!monitor.empty() || !keys.empty() || !askKeys.empty() || weather) out += monitor + "\r\n";
    if (!keys.empty() || !askKeys.empty() || weather) out += keys + "\r\n";
    if (!askKeys.empty() || weather) out += askKeys + "\r\n";
    if (weather) {
        out += "weather";
        if (town) out += ' ' + std::to_string(town->latitude) + ' ' + std::to_string(town->longitude) + ' ' + winrt::to_string(town->name);
        out += "\r\n";
    }
    return out;
}
