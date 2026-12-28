// The API keys page: what counts as a key, where it lies, and the try of one. The calendar's
// entry has none: it connects (meetings.h).
#pragma once
#include "frame.h"   // KeyLine, kKeys
#include "post.h"    // Key
#include <atomic>
#include <filesystem>
#include <functional>
#include <thread>

// where one gets each: the page's Get
inline constexpr const wchar_t* kGetPages[kCalendarKey] = { L"https://console.groq.com/keys", L"https://platform.claude.com/keys/api-keys",
    L"https://developer.spotify.com/dashboard" };

// The text as it would be kept for the page's i-th entry. False, and `out` empty: it is no such key or Client ID.
bool asKey(int i, std::wstring_view text, Key& out);
// In the Credential Manager under keyStore and this name, for this user of this PC; and gone from there.
bool keep(const wchar_t* name, const Key& key);
void drop(const wchar_t* name);
// One question with it that costs nothing, within 10 s, and it is kept unless it is turned down. api: who is asked, a
// Claude key or a Groq one. Returns what the page says of it; None: the program ends.
KeyLine tryKey(const wchar_t* name, bool claude, const Key& key, const std::wstring& api, HANDLE quit);

// The first three as they lie on this PC: Groq's and Claude's key in the Credential Manager, Spotify's Client ID in its
// file of `folder`. Only the real program's.
class Keys {
public:
    // `changed` comes from another thread and may only post a message.
    Keys(std::filesystem::path folder, std::function<void()> changed);
    ~Keys();                             // a try under way is given up
    KeyLine line(int i) const;           // what the i-th entry says of what lies there
    KeyLine paste(int i, HWND owner);    // the owner's click: the clipboard is read, and what it holds is tried or kept
    KeyLine remove(int i);
    KeyLine came(int i);                 // of Groq's or Claude's try, once; None: nothing has ended

private:
    const std::filesystem::path folder_;
    const std::function<void()> changed_;
    const HANDLE quit_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<bool> trying_[2]{}, works_[2]{};   // works_: tried and accepted since the start
    std::atomic<KeyLine> came_[2]{};
    std::thread tries_[2];
};
