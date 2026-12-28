#include "login.h"
#include "files.h"
#include <bcrypt.h>
#include <wincrypt.h>
#include <dpapi.h>
#include <algorithm>
#include <chrono>
#include <limits>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

constexpr size_t MostVisit = 4096, MostVisitors = 16;

bool alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

// The value of `name` in a query, as it is written there.
std::string parameter(std::string_view query, std::string_view name) {
    for (size_t at = 0; at < query.size();) {
        const size_t end = std::min(query.find('&', at), query.size());
        const std::string_view one = query.substr(at, end - at);
        if (one.size() > name.size() && one.starts_with(name) && one[name.size()] == '=') return std::string(one.substr(name.size() + 1));
        at = end + 1;
    }
    return {};
}

std::string base64url(const BYTE* data, DWORD bytes) {
    DWORD n = 0;
    CryptBinaryToStringA(data, bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &n);
    std::string out(n, '\0');
    CryptBinaryToStringA(data, bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &n);
    out.resize(n);
    std::erase(out, '=');
    std::replace(out.begin(), out.end(), '+', '-');
    std::replace(out.begin(), out.end(), '/', '_');
    return out;
}
// empty if Windows has none to give
std::string random(ULONG bytes) {
    BYTE b[64];
    if (BCryptGenRandom(nullptr, b, bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    return base64url(b, bytes);
}
std::string sha256(std::string_view s) {
    BYTE hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())), static_cast<ULONG>(s.size()), hash,
               sizeof hash);
    return base64url(hash, sizeof hash);
}

SOCKET listenOn(unsigned short port, unsigned short& got) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const BOOL mine = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&mine), sizeof mine);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this PC only
    a.sin_port = htons(port);
    int n = sizeof a;
    if (bind(s, reinterpret_cast<sockaddr*>(&a), n) || listen(s, 16) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &n)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    got = ntohs(a.sin_port);
    return s;
}

// Nothing of the request goes into it.
void reply(SOCKET s, const char* status, const char* type, std::string_view body) {
    const std::string out = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type +
                            "; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) +
                            "\r\n\r\n" + std::string(body);
    send(s, out.data(), static_cast<int>(out.size()), 0);
    shutdown(s, SD_SEND);
}

// What the browser shows at the end, in the island's look: a black pill on dark grey, a small grey line under it. Nothing
// is loaded from anywhere and there is no script.
std::string shown(bool in, const char* name, const char* again) {
    const std::string words = in ? std::string(name) + " is connected" : "Not connected";
    return "<!doctype html><meta charset=utf-8><meta name=viewport content=\"width=device-width\"><title>" + words +
           "</title><body style=\"margin:0;height:100vh;display:flex;flex-direction:column;justify-content:center;align-items:center;"
           "gap:16px;background:#1c1c1e;color:#8e8e93;font:14px system-ui,sans-serif\">"
           "<div style=\"background:#000;color:#fff;border-radius:99px;padding:14px 28px;font-size:17px\">" +
           words + "</div><div>" + (in ? "You can close this tab." : again) + "</div>";
}

}  // namespace

double steadyNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::string encoded(std::string_view s) {
    std::string out;
    for (const unsigned char c : s) {
        if (alnum(c) || c == '-' || c == '.' || c == '_' || c == '~') out += static_cast<char>(c);
        else out += '%', out += "0123456789ABCDEF"[c >> 4], out += "0123456789ABCDEF"[c & 15];
    }
    return out;
}

std::string asToken(std::wstring_view s) {
    if (!std::all_of(s.begin(), s.end(), [](wchar_t c) { return c > L' ' && c <= L'~'; })) return {};
    std::string out;
    for (const wchar_t c : s) out += static_cast<char>(c);
    return out;
}

void seal(const std::filesystem::path& to, const std::string& token) {
    DATA_BLOB in{ static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data())) }, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    std::error_code ignored;
    std::filesystem::create_directories(to.parent_path(), ignored);
    std::filesystem::path beside = to;
    beside += L".new";
    const HANDLE h = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD n = 0;
        const bool whole = WriteFile(h, out.pbData, out.cbData, &n, nullptr) && n == out.cbData && FlushFileBuffers(h);
        CloseHandle(h);
        if (whole) MoveFileExW(beside.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    LocalFree(out.pbData);
}

std::optional<std::string> unseal(const std::filesystem::path& from) {
    const auto sealed = slurp(from, 65536);
    if (!sealed) return {};
    DATA_BLOB in{ static_cast<DWORD>(sealed->size()), reinterpret_cast<BYTE*>(const_cast<char*>(sealed->data())) }, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return "";
    const std::string token(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return std::all_of(token.begin(), token.end(), [](char c) { return c > ' ' && c <= '~'; }) ? token : "";
}

Login::~Login() {
    end();
    for (const Visitor& v : visitors_) closesocket(v.socket);
    if (winsock_) WSACleanup();
    CloseHandle(net);
}

std::string Login::page(const std::string& page, unsigned short port, double wait) {
    if (!winsock_) {
        WSADATA wsa;
        winsock_ = !WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    if (listener_ == INVALID_SOCKET) {
        verifier_ = random(64);
        state_ = random(16);
        if (verifier_.empty() || state_.empty()) return {};
        unsigned short got = 0;
        listener_ = listenOn(port, got);
        if (listener_ == INVALID_SOCKET) listener_ = listenOn(0, got);
        if (listener_ == INVALID_SOCKET) return {};
        WSAEventSelect(listener_, net, FD_ACCEPT);
        redirect_ = "http://127.0.0.1:" + std::to_string(got) + "/callback";
        until_ = steadyNow() + wait;
    }
    return page + "&response_type=code&redirect_uri=" + encoded(redirect_) + "&state=" + state_ +
           "&code_challenge_method=S256&code_challenge=" + sha256(verifier_);
}

void Login::end() {
    if (listener_ != INVALID_SOCKET) closesocket(listener_);
    listener_ = INVALID_SOCKET;
    std::erase_if(visitors_, [](const Visitor& v) {
        if (!v.answered) closesocket(v.socket);
        return !v.answered;
    });
}

double Login::due() const {
    double next = listening() ? until_ : std::numeric_limits<double>::infinity();
    for (const Visitor& v : visitors_) next = std::min(next, v.until);
    return next;
}

std::optional<bool> Login::serve(const char* name, const char* again, const std::function<bool(const std::string&)>& trade) {
    ResetEvent(net);
    const double now = steadyNow();
    if (listener_ != INVALID_SOCKET)
        for (SOCKET s; (s = accept(listener_, nullptr, nullptr)) != INVALID_SOCKET;) {
            WSAEventSelect(s, net, FD_READ | FD_CLOSE);
            if (visitors_.size() >= MostVisitors) {   // the oldest makes room
                closesocket(visitors_.front().socket);
                visitors_.erase(visitors_.begin());
            }
            visitors_.push_back({ s, now + visit_ });
        }
    SOCKET back = INVALID_SOCKET;
    std::string query;
    for (size_t i = 0; i < visitors_.size();) {
        Visitor& v = visitors_[i];
        bool gone = now >= v.until;
        if (!gone && !v.answered) {
            char buffer[MostVisit];
            const int n = recv(v.socket, buffer, static_cast<int>(MostVisit - v.in.size()), 0);
            if (n > 0) v.in.append(buffer, n);
            else gone = n == 0 || WSAGetLastError() != WSAEWOULDBLOCK;
            if (!gone && (v.in.find("\r\n\r\n") != std::string::npos || v.in.size() >= MostVisit)) {
                // only the first line counts: GET /callback?... with the state this sign-in was given
                const std::string_view line = std::string_view(v.in).substr(0, v.in.find("\r\n"));
                const size_t end = line.find(' ', 4);
                const std::string_view asked = line.starts_with("GET /callback?") && end != std::string_view::npos
                                                   ? line.substr(14, end - 14)
                                                   : std::string_view();
                if (back == INVALID_SOCKET && listener_ != INVALID_SOCKET && parameter(asked, "state") == state_) {
                    back = v.socket;
                    query = asked;
                    visitors_.erase(visitors_.begin() + i);
                    continue;
                }
                reply(v.socket, "404 Not Found", "text/plain", "Not found.");
                v.answered = true;
            }
        }
        if (gone) {
            closesocket(v.socket);
            visitors_.erase(visitors_.begin() + i);
        } else ++i;
    }
    std::optional<bool> worked;
    if (back != INVALID_SOCKET) {   // the browser is back: the listening ends, the code is traded, the page says how that went
        const std::string code = parameter(query, "code");
        const bool clean = std::all_of(code.begin(), code.end(), [](char c) { return alnum(c) || strchr("-._~%+/", c); });   // Google's have a slash
        end();
        const bool in = !code.empty() && clean &&   // no code: the owner said no
                        trade("grant_type=authorization_code&code=" + code + "&redirect_uri=" + encoded(redirect_) + "&code_verifier=" + verifier_);
        reply(back, "200 OK", "text/html", shown(in, name, again));
        visitors_.push_back({ back, steadyNow() + visit_, {}, true });
        worked = in;
    }
    if (now >= until_) end();
    return worked;
}
