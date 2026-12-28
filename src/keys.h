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
// Claude key or a Groq one. Returns what the page says of it; None: given up, as `quit` was set.
KeyLine tryKey(const wchar_t* name, bool claude, const Key& key, const std::wstring& api, HANDLE quit);

// What is read and who is asked for the two keys; the tests' are made up, and their service is on 127.0.0.1.
struct KeysSetup {
    const wchar_t* names[2] = { L"GROQ_API_KEY", L"ISLAND_CLAUDE_KEY" };   // as dictation and assistant read them
    std::wstring apis[2] = { L"https://api.groq.com", L"https://api.anthropic.com" };
};

// Groq's and Claude's key, in the Credential Manager or set in Windows, and the pasting of Spotify's Client ID into its
// file of `folder`. Only the real program's.
class Keys {
public:
    // `changed` comes from another thread and may only post a message.
    Keys(std::filesystem::path folder, std::function<void()> changed, KeysSetup setup = {});
    ~Keys();                             // a try under way is given up
    KeyLine line(int i) const;           // what Groq's or Claude's entry says of its key
    KeyLine paste(int i, HWND owner);    // the owner's click: the clipboard is read, and what it holds is tried or kept
    KeyLine remove(int i);               // Groq's or Claude's: the island uses no key any more, and Windows' stays where it is
    // The page has opened: each of the two keys that is there, and has not been accepted since the start, is tried.
    // Nothing is stored by that.
    void look();
    KeyLine came(int i);                 // of Groq's or Claude's try, once; None: nothing has ended

private:
    void halt(int i);                                    // the try under way is given up, and nothing comes of it
    void begin(int i, const Key& key, bool pasted);      // a try on a thread of its own
    const std::filesystem::path folder_;
    const std::function<void()> changed_;
    const KeysSetup setup_;
    const HANDLE stop_[2] = { CreateEventW(nullptr, TRUE, FALSE, nullptr), CreateEventW(nullptr, TRUE, FALSE, nullptr) };
    std::atomic<bool> trying_[2]{}, works_[2]{};   // works_: the key in use was tried and accepted since the start
    std::atomic<KeyLine> came_[2]{};
    std::thread tries_[2];
};
