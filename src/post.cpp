#include "post.h"
#include <wincred.h>
#include <winhttp.h>
#include <algorithm>
#include <cwctype>
#include <memory>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")

namespace json = winrt::Windows::Data::Json;

namespace {

double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// What WinHTTP's callbacks touch. They may still come when nobody waits any more, so it goes with the handle.
struct Exchange {
    const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD read = 0;
    bool failed = false;
    std::string sent;
    char buffer[8192];
    ~Exchange() { CloseHandle(done); }
};

void CALLBACK answered(HINTERNET, DWORD_PTR context, DWORD what, void*, DWORD length) {
    auto* const held = reinterpret_cast<std::shared_ptr<Exchange>*>(context);
    if (!held) return;
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) return delete held;
    Exchange& x = **held;
    if (what != WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE && what != WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE &&
        what != WINHTTP_CALLBACK_STATUS_READ_COMPLETE && what != WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
        return;
    x.failed = what == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR;
    x.read = length;
    SetEvent(x.done);
}

}  // namespace


bool Key::kept(const wchar_t* name) {
    text[0] = 0;
    PCREDENTIALW c = nullptr;
    if (!keyStore || !CredReadW((keyStore + std::wstring(name)).c_str(), CRED_TYPE_GENERIC, 0, &c)) return false;
    if (const DWORD n = c->CredentialBlobSize; n < sizeof text) {
        memcpy(text, c->CredentialBlob, n);
        text[n / sizeof(wchar_t)] = 0;
    }
    SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
    CredFree(c);
    return text[0] != 0;
}

Key::Is Key::read(const wchar_t* name) {
    DWORD size = sizeof text;
    if (!kept(name) && RegGetValueW(HKEY_CURRENT_USER, L"Environment", name, RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS) {
        const DWORD n = GetEnvironmentVariableW(name, text, 512);
        if (!n || n >= 512) text[0] = 0;
    }
    if (!text[0] || !wcscmp(text, kNoKey)) return text[0] = 0, Is::Missing;
    for (const wchar_t* c = text; *c; ++c)
        if (*c <= L' ' || *c > L'~') return Is::Unfit;
    return Is::Fine;
}

Reply post(const std::wstring& api, const wchar_t* path, std::initializer_list<std::wstring_view> headers, std::string body,
           double within, HANDLE quit, size_t most) {
    Reply out;
    URL_COMPONENTS u{ sizeof u };
    u.dwHostNameLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(api.c_str(), 0, 0, &u)) return out;
    const HINTERNET session = WinHttpOpen(L"DynamicIslandForWindows/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                          WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session) return out;
    WinHttpSetStatusCallback(session, answered, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    const HINTERNET connect = WinHttpConnect(session, std::wstring(u.lpszHostName, u.dwHostNameLength).c_str(), u.nPort, 0);
    const HINTERNET request = connect ? WinHttpOpenRequest(connect, body.empty() ? L"GET" : L"POST", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                                      : nullptr;
    const auto x = std::make_shared<Exchange>();
    x->sent = std::move(body);
    auto* const held = new std::shared_ptr<Exchange>(x);
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(held);
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
        delete held;
    } else {
        std::wstring lines;
        size_t length = 0;
        for (const auto piece : headers) length += piece.size();
        lines.reserve(length);   // made in one place, so that wiping it wipes the key
        for (const auto piece : headers) lines.append(piece);
        const double deadline = seconds() + within;
        const auto done = [&] {   // waits for the callback; false: it failed, took too long, or nobody wants it any more
            const HANDLE waits[] = { x->done, quit };
            const DWORD left = static_cast<DWORD>(std::max(0.0, deadline - seconds()) * 1000);
            return WaitForMultipleObjects(2, waits, FALSE, left) == WAIT_OBJECT_0 && !x->failed;
        };
        const DWORD bytes = static_cast<DWORD>(x->sent.size());
        DWORD status = 0, size = sizeof status;
        if (WinHttpSendRequest(request, lines.c_str(), static_cast<DWORD>(-1), x->sent.data(), bytes, bytes, 0) && done() &&
            WinHttpReceiveResponse(request, nullptr) && done() &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                WINHTTP_NO_HEADER_INDEX))
            while (WinHttpReadData(request, x->buffer, sizeof x->buffer, nullptr) && done()) {
                if (!x->read) {
                    out.status = status;
                    break;
                }
                if (out.body.size() + x->read > most) break;   // too much to be an answer
                out.body.append(x->buffer, x->read);
            }
        SecureZeroMemory(lines.data(), lines.size() * sizeof(wchar_t));
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return out;
}

json::IJsonValue parsed(const std::string& body) {
    try {
        json::JsonValue v{ nullptr };
        if (json::JsonValue::TryParse(winrt::to_hstring(body), v)) return v;
    } catch (const winrt::hresult_error&) {}
    return nullptr;
}
json::IJsonValue member(const json::IJsonValue& v, const wchar_t* name) {
    if (!v || v.ValueType() != json::JsonValueType::Object) return nullptr;
    return v.GetObject().TryLookup(name);
}
std::wstring text(const json::IJsonValue& v) {
    if (!v || v.ValueType() != json::JsonValueType::String) return {};
    const winrt::hstring s = v.GetString();
    std::wstring_view t = s;
    while (!t.empty() && iswspace(t.front())) t.remove_prefix(1);
    while (!t.empty() && iswspace(t.back())) t.remove_suffix(1);
    return std::wstring(t);
}
