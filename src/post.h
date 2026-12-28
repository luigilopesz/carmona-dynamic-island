// What dictation, the assistant and the calendar share: the owner's keys, one POST, and the reading of an answer that cannot
// be trusted.
#pragma once
#include <windows.h>
#include <unknwn.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <initializer_list>
#include <string>
#include <string_view>

// Where Windows' Credential Manager holds what is pasted on the menu's page (keys.h): each under this and its name. Null
// until the real program says so: a test and --demo never look there.
inline const wchar_t* keyStore = nullptr;
// What Remove on that page leaves there, and no key can be: the island is to use none, not Windows' either.
inline constexpr const wchar_t* kNoKey = L"-";

// The owner's key, wiped when it goes.
struct Key {
    enum class Is { Fine, Missing, Unfit };   // Unfit: it goes into a header, and cannot
    wchar_t text[512]{};
    ~Key() { SecureZeroMemory(text, sizeof text); }
    // Read anew each time, so that a new one works at once: the Credential Manager's, else what is set for the user, else
    // this program's environment. Missing also where the Credential Manager says none is to be used (kNoKey).
    Is read(const wchar_t* name);
    bool kept(const wchar_t* name);   // the Credential Manager has an entry, and it is read
};

struct Reply {
    DWORD status = 0;   // 0: no answer
    std::string body;
};

// One POST, or with an empty body a GET, the whole of it within `within` seconds, given up once `quit` is set. TLS where the address says https, as the
// real ones do, and no redirect is followed. `headers`: the header lines in pieces, put together in one place only, so that
// wiping it wipes the key. most: of an answer; a larger one is none.
Reply post(const std::wstring& api, const wchar_t* path, std::initializer_list<std::wstring_view> headers, std::string body,
           double within, HANDLE quit, size_t most = 256 * 1024);

// An answer is untrusted: any of it may be missing or of another kind, and Windows' parser throws for some.
winrt::Windows::Data::Json::IJsonValue parsed(const std::string& body);
winrt::Windows::Data::Json::IJsonValue member(const winrt::Windows::Data::Json::IJsonValue& v, const wchar_t* name);
std::wstring text(const winrt::Windows::Data::Json::IJsonValue& v);   // a string, trimmed; anything else is empty
