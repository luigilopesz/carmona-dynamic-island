#include "keys.h"
#include "files.h"
#include <wincred.h>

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
                           : i == 2 && text.size() == 32 && all(text, L"0123456789abcdef");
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

namespace {
// The one question, and nothing is stored.
KeyLine ask(bool claude, const Key& key, const std::wstring& api, HANDLE quit) {
    // the list of models: asking for it costs nothing. anthropic-version as assistant.cpp sends it
    const Reply r = claude ? post(api, L"/v1/models?limit=1", { L"x-api-key: ", key.text, L"\r\nanthropic-version: 2026-10-21" }, {}, 10, quit)
                           : post(api, L"/openai/v1/models", { L"Authorization: Bearer ", key.text }, {}, 10, quit);
    if (WaitForSingleObject(quit, 0) == WAIT_OBJECT_0) return KeyLine::None;
    if (r.status == 401 || r.status == 403) return KeyLine::Refused;
    if (claude && r.status == 400) return KeyLine::Workspace;
    return r.status == 200 ? KeyLine::Works : KeyLine::Saved;
}
}  // namespace

KeyLine tryKey(const wchar_t* name, bool claude, const Key& key, const std::wstring& api, HANDLE quit) {
    const KeyLine got = ask(claude, key, api, quit);
    if (got == KeyLine::Works || got == KeyLine::Saved) keep(name, key);
    return got;
}

Keys::Keys(std::filesystem::path folder, std::function<void()> changed, KeysSetup setup)
    : folder_(std::move(folder)), changed_(std::move(changed)), setup_(std::move(setup)) {}

Keys::~Keys() {
    for (int i = 0; i < 2; ++i) halt(i), CloseHandle(stop_[i]);
}

void Keys::halt(int i) {
    SetEvent(stop_[i]);
    if (tries_[i].joinable()) tries_[i].join();   // it gives up at once
    ResetEvent(stop_[i]);
    trying_[i] = false;
    came_[i] = KeyLine::None;
}

// pasted: a new key, kept unless it is turned down. Else it is the one that is there, and nothing is stored.
void Keys::begin(int i, const Key& key, bool pasted) {
    halt(i);
    trying_[i] = true;
    tries_[i] = std::thread([this, i, key, pasted] {
        const KeyLine got = pasted ? tryKey(setup_.names[i], i == 1, key, setup_.apis[i], stop_[i])
                                   : ask(i == 1, key, setup_.apis[i], stop_[i]);
        // only of a key that is in use: a refused one that was pasted leaves the one before as it was
        if (got == KeyLine::Works || got == KeyLine::Saved) works_[i] = got == KeyLine::Works;
        trying_[i] = false;
        came_[i] = got;
        changed_();
    });
}

KeyLine Keys::line(int i) const {
    if (trying_[i]) return KeyLine::Checking;
    Key key;
    if (key.read(setup_.names[i]) == Key::Is::Missing) return KeyLine::None;
    return works_[i] ? KeyLine::Works : KeyLine::Saved;
}

void Keys::look() {
    for (int i = 0; i < 2; ++i) {
        Key key;
        const Key::Is is = key.read(setup_.names[i]);
        if (trying_[i] || works_[i] || is == Key::Is::Missing) continue;
        if (is == Key::Is::Fine) begin(i, key, false);
        else came_[i] = KeyLine::Refused, changed_();   // it cannot even be sent
    }
}

KeyLine Keys::paste(int i, HWND owner) {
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
        begin(i, key, true);
        return KeyLine::Checking;
    }
    std::error_code ignored;
    std::filesystem::create_directories(folder_, ignored);
    char bytes[512];   // asKey() takes hexadecimal only here
    size_t n = 0;
    for (; key.text[n]; ++n) bytes[n] = static_cast<char>(key.text[n]);
    const bool kept = spill(folder_ / L"spotify-client-id.txt", { bytes, n });   // as library reads it
    SecureZeroMemory(bytes, sizeof bytes);
    return kept ? KeyLine::Saved : KeyLine::None;
}

KeyLine Keys::remove(int i) {
    halt(i);
    Key none;
    wcscpy_s(none.text, kNoKey);
    keep(setup_.names[i], none), works_[i] = false;
    return line(i);
}

KeyLine Keys::came(int i) { return came_[i].exchange(KeyLine::None); }
