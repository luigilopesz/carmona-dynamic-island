#include "keys.h"
#include "files.h"
#include <wincred.h>
#include <algorithm>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")

bool asKey(int i, std::wstring_view text, Key& out) {
    out.text[0] = 0;
    const auto trim = [&] {
        const size_t from = text.find_first_not_of(L" \t\r\n"), to = text.find_last_not_of(L" \t\r\n");
        text = from == text.npos ? std::wstring_view() : text.substr(from, to - from + 1);
    };
    trim();
    if (text.size() > 1 && (text.front() == L'"' || text.front() == L'\'') && text.back() == text.front()) {
        text = text.substr(1, text.size() - 2);
        trim();
    }
    if (text.size() > 500) return false;
    const auto all = [](std::wstring_view s, std::wstring_view of) { return s.find_first_not_of(of) == s.npos; };
    const auto keyed = [&](std::wstring_view start) {
        return text.starts_with(start) && text.size() >= start.size() + 20 &&
               all(text.substr(start.size()), L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-");
    };
    const bool is = i == 0 ? keyed(L"gsk_")
                  : i == 1 ? keyed(L"sk-ant-") && !text.starts_with(L"sk-ant-admin")
                  : i == 2 ? text.size() == 32 && all(text, L"0123456789abcdef")
                           : text.starts_with(L"https://script.google.com/") && text.ends_with(L"/exec") &&
                                 std::all_of(text.begin(), text.end(), [](wchar_t c) { return c > L' ' && c <= L'~'; });
    if (is) out.text[text.copy(out.text, text.size())] = 0;
    return is;
}

bool keep(const wchar_t* name, const Key& key) {
    if (!keyStore) return false;
    std::wstring target = keyStore + std::wstring(name);
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = target.data();
    c.CredentialBlob = reinterpret_cast<BYTE*>(const_cast<wchar_t*>(key.text));
    c.CredentialBlobSize = static_cast<DWORD>(wcslen(key.text) * sizeof(wchar_t));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&c, 0);
}

void drop(const wchar_t* name) {
    if (keyStore) CredDeleteW((keyStore + std::wstring(name)).c_str(), CRED_TYPE_GENERIC, 0);
}

KeyLine tryKey(const wchar_t* name, bool claude, const Key& key, const std::wstring& api, HANDLE quit) {
    // the list of models: asking for it costs nothing. anthropic-version as assistant.cpp sends it
    const Reply r = claude ? post(api, L"/v1/models?limit=1", { L"x-api-key: ", key.text, L"\r\nanthropic-version: 2026-10-21" }, {}, 10, quit)
                           : post(api, L"/openai/v1/models", { L"Authorization: Bearer ", key.text }, {}, 10, quit);
    if (WaitForSingleObject(quit, 0) == WAIT_OBJECT_0) return KeyLine::None;
    if (r.status == 401 || r.status == 403) return KeyLine::Refused;
    if (claude && r.status == 400) return KeyLine::Workspace;
    keep(name, key);
    return r.status == 200 ? KeyLine::Works : KeyLine::Saved;
}

namespace {
constexpr const wchar_t* kNames[2] = { L"GROQ_API_KEY", L"ISLAND_CLAUDE_KEY" };   // as dictation and assistant read them
constexpr const wchar_t* kApis[2] = { L"https://api.groq.com", L"https://api.anthropic.com" };
constexpr const wchar_t* kFiles[2] = { L"spotify-client-id.txt", L"calendar-address.txt" };   // as library and meetings do
}  // namespace

Keys::Keys(std::filesystem::path folder, std::function<void()> changed) : folder_(std::move(folder)), changed_(std::move(changed)) {}

Keys::~Keys() {
    SetEvent(quit_);
    for (std::thread& t : tries_)
        if (t.joinable()) t.join();
    CloseHandle(quit_);
}

KeyLine Keys::line(int i) const {
    if (i >= 2) return GetFileAttributesW((folder_ / kFiles[i - 2]).c_str()) != INVALID_FILE_ATTRIBUTES ? KeyLine::Saved : KeyLine::None;
    if (trying_[i]) return KeyLine::Checking;
    Key key;
    if (key.kept(kNames[i])) return works_[i] ? KeyLine::Works : KeyLine::Saved;
    return key.read(kNames[i]) == Key::Is::Missing ? KeyLine::None : KeyLine::Windows;
}

KeyLine Keys::paste(int i, HWND owner) {
    if (i < 2 && trying_[i]) return KeyLine::Checking;
    Key key;
    // the clipboard as it is at this click: never written, and copied nowhere but into `key`
    if (OpenClipboard(owner)) {
        if (const HANDLE h = GetClipboardData(CF_UNICODETEXT))
            if (const auto* const text = static_cast<const wchar_t*>(GlobalLock(h))) {
                asKey(i, { text, wcsnlen(text, GlobalSize(h) / sizeof(wchar_t)) }, key);
                GlobalUnlock(h);
            }
        CloseClipboard();
    }
    if (!key.text[0]) return KeyLine::Copy;
    if (i < 2) {
        if (tries_[i].joinable()) tries_[i].join();   // the one before has said what it had to
        trying_[i] = true;
        tries_[i] = std::thread([this, i, key] {
            const KeyLine got = tryKey(kNames[i], i == 1, key, kApis[i], quit_);
            // only of a key that was kept: a refused one leaves the one before as it was
            if (got == KeyLine::Works || got == KeyLine::Saved) works_[i] = got == KeyLine::Works;
            trying_[i] = false;
            came_[i] = got;
            changed_();
        });
        return KeyLine::Checking;
    }
    std::error_code ignored;
    std::filesystem::create_directories(folder_, ignored);
    char bytes[512];   // asKey() takes printable ASCII only
    size_t n = 0;
    for (; key.text[n]; ++n) bytes[n] = static_cast<char>(key.text[n]);
    spill(folder_ / kFiles[i - 2], { bytes, n });
    SecureZeroMemory(bytes, sizeof bytes);
    return line(i);
}

KeyLine Keys::remove(int i) {
    if (i < 2) drop(kNames[i]), works_[i] = false;
    else DeleteFileW((folder_ / kFiles[i - 2]).c_str());
    if (i == 2) DeleteFileW((folder_ / L"spotify-login.bin").c_str());
    return line(i);
}

KeyLine Keys::came(int i) { return came_[i].exchange(KeyLine::None); }
