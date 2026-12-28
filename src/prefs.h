// What is remembered from one run to the next: <folder>\settings.txt, a line each. Missing or rubbish: 100 %, wave,
// Windows' main monitor, no talk key, no assistant key and no weather. The third line, the chosen monitor's name, is there
// once one was chosen; it is empty where only a later one is: the dictation's talk key, its virtual keys with spaces
// between, in the fifth the assistant's likewise, and in the sixth "weather" while that is on.
#pragma once
#include "files.h"
#include <winrt/base.h>
#include <charconv>
#include <string>
#include <vector>

struct Prefs { int size = 100; bool lyrics = false; std::wstring monitor; std::vector<int> keys, askKeys; bool weather = false; };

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
    p.weather = line() == "weather";
    for (const int percent : { 80, 90, 110 })
        if (size == std::to_string(percent)) p.size = percent;
    p.lyrics = look == "lyrics";
    // Windows' names are shorter than 128; what is longer is rubbish. A name no monitor has is the main one's.
    if (monitor.size() < 128) p.monitor = winrt::to_hstring(monitor);
    return p;
}

// The file as it is written. A line that says nothing is there only where a later one does: never chosen, two lines.
inline std::string prefsText(int size, bool lyrics, const std::string& monitor, const std::string& keys, const std::string& askKeys, bool weather) {
    std::string out = std::to_string(size) + (lyrics ? "\r\nlyrics\r\n" : "\r\nwave\r\n");
    if (!monitor.empty() || !keys.empty() || !askKeys.empty() || weather) out += monitor + "\r\n";
    if (!keys.empty() || !askKeys.empty() || weather) out += keys + "\r\n";
    if (!askKeys.empty() || weather) out += askKeys + "\r\n";
    if (weather) out += "weather\r\n";
    return out;
}
