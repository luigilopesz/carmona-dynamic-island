// The meeting source, as tests, against a small server of our own on 127.0.0.1. Every address, title and link is made
// up. Google is never asked: this program's WinHttpConnect takes script.google.com to our server and refuses every
// other host. Nothing is opened: its ShellExecuteExW only takes notes.
#include "../src/meetings.h"
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    fflush(stdout);
    failures += !ok;
}
template <class F> bool until(F&& true_, double most = 3) {
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(most * 1000); !true_(); Sleep(5))
        if (GetTickCount64() > end) return false;
    return true;
}
double clock_() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double wall() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// ---------------------------------------------------------------- the guard

// Points this program's imports of a function somewhere else; false: it has none.
bool redirect(void* real, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    bool found = false;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++)
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); slot->u1.Function; slot++) {
            if (slot->u1.Function != reinterpret_cast<ULONGLONG>(real)) continue;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            found = true;
        }
    return found;
}

std::atomic<int> connects{ 0 }, strays{ 0 }, unsecured{ 0 };
std::atomic<unsigned short> serverPort{ 0 };
std::atomic<DWORD> waited{ 0 };   // how long the source last set out to sleep, ms
decltype(&WinHttpConnect) realConnect;
decltype(&WinHttpOpenRequest) realRequest;
decltype(&WaitForMultipleObjects) realWait;

HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"script.google.com") || port != 443) { ++strays; return nullptr; }
    ++connects;
    return realConnect(session, L"127.0.0.1", serverPort, reserved);
}
HINTERNET WINAPI requestStub(HINTERNET connect, LPCWSTR verb, LPCWSTR path, LPCWSTR version, LPCWSTR referrer, LPCWSTR* types, DWORD flags) {
    unsecured += !(flags & WINHTTP_FLAG_SECURE);
    return realRequest(connect, verb, path, version, referrer, types, flags & ~WINHTTP_FLAG_SECURE);
}
DWORD WINAPI waitStub(DWORD count, const HANDLE* handles, BOOL all, DWORD ms) {
    if (count == 2) waited = ms;
    return realWait(count, handles, all, ms);
}

std::mutex openedMutex;
std::wstring opened;
BOOL WINAPI shellStub(SHELLEXECUTEINFOW* go) {
    std::lock_guard lock(openedMutex);
    opened = go->lpFile;
    return TRUE;
}

// ---------------------------------------------------------------- a small server

// What an Apps Script does: the address it was deployed at answers with another, and that one with the text.
struct Server {
    std::mutex mutex;   // over the next five
    int status = 200;
    std::string body = "[]";
    DWORD delay = 0;
    int answered = 0;
    std::vector<std::string> asked;   // the request heads
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    std::thread thread;

    Server() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 16);
        getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n);
        serverPort = ntohs(a.sin_port);
        thread = std::thread([this] {
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                serve(s);
                closesocket(s);
            }
        });
    }
    ~Server() {
        closesocket(listener);
        thread.join();
    }
    void serve(SOCKET s) {
        const DWORD patience = 3000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&patience), sizeof patience);
        std::string in;
        char buffer[4096];
        while (in.find("\r\n\r\n") == std::string::npos) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
        }
        std::string out;
        DWORD wait = 0;
        {
            std::lock_guard lock(mutex);
            asked.push_back(in);
            if (in.starts_with("GET /echo ")) {
                out = "HTTP/1.1 " + std::to_string(status) + " X\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
                wait = delay;
                ++answered;
            } else {
                out = "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:" + std::to_string(serverPort.load()) +
                      "/echo\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
            }
        }
        Sleep(wait);
        send(s, out.data(), static_cast<int>(out.size()), 0);
        shutdown(s, SD_SEND);
    }
    void answer(std::string text, int code = 200) {
        std::lock_guard lock(mutex);
        body = std::move(text), status = code;
    }
    int count() {
        std::lock_guard lock(mutex);
        return answered;
    }
};

// ---------------------------------------------------------------- what the script sends

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}
std::string event(const std::string& id, const std::string& title, double in, const std::string& link = "") {
    const long long s = static_cast<long long>((wall() + in) * 1000);
    return "{\"i\":" + quoted(id) + ",\"s\":" + std::to_string(s) + ",\"e\":" + std::to_string(s + 1800000) + ",\"t\":" + quoted(title) +
           ",\"l\":" + quoted(link) + "}";
}
std::string list(const std::vector<std::string>& events) {
    std::string out = "[";
    for (const auto& e : events) out += (out.size() > 1 ? "," : "") + e;
    return out + "]";
}

}  // namespace

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    realConnect = &WinHttpConnect, realRequest = &WinHttpOpenRequest, realWait = &WaitForMultipleObjects;
    const bool mine = redirect(reinterpret_cast<void*>(realConnect), reinterpret_cast<void*>(&connectStub)) &&
                      redirect(reinterpret_cast<void*>(realRequest), reinterpret_cast<void*>(&requestStub)) &&
                      redirect(reinterpret_cast<void*>(&ShellExecuteExW), reinterpret_cast<void*>(&shellStub)) &&
                      redirect(reinterpret_cast<void*>(realWait), reinterpret_cast<void*>(&waitStub));
    check(mine, "the network and the shell are the test's own");
    if (!mine) return 1;   // else Google would be asked

    const fs::path base = fs::absolute(L"build/meetings/run");
    fs::remove_all(base);
    const auto folder = [&](const char* name, const std::string& address) {
        const fs::path at = base / name;
        fs::create_directories(at);
        if (!address.empty()) std::ofstream(at / L"calendar-address.txt", std::ios::binary) << address;
        return at;
    };
    Server server;
    std::atomic<int> changes{ 0 };
    const auto changed = [&] { ++changes; };

    {
        const Meetings none(clock_, changed, folder("none", ""));
        const Meetings other(clock_, changed, folder("other", "https://example.com/macros/s/made-up/exec"));
        const Meetings plain(clock_, changed, folder("plain", "http://script.google.com/macros/s/made-up/exec"));
        const Meetings longer(clock_, changed, folder("longer", "https://script.google.com.example.com/macros/s/made-up/exec"));
        Sleep(500);
        check(!connects && !strays && changes == 0 && none.now().id.empty(), "no file, or an address that is not Google's script: nothing is asked");
    }

    // as Notepad may save it: a mark in front and a new line behind
    const fs::path good = folder("good", "\xEF\xBB\xBFhttps://script.google.com/macros/s/made-up/exec\r\n");
    server.answer(list({ event("b", "Later", 3600), event("a", "Standup", 600, "https://zoom.us/j/1") }));
    {
        Meetings meetings(clock_, changed, good);
        // asks again and waits until the answer is in and was taken
        const auto again = [&](const std::string& text, int code = 200) {
            server.answer(text, code);
            const int before = server.count();
            meetings.resumed();
            const bool asked = until([&] { return server.count() > before; });
            Sleep(150);
            return asked;
        };
        check(until([&] { return !meetings.now().id.empty(); }) && connects == 1, "asked at the start, and the answer's other address followed");
        const Meetings::Next next = meetings.now();
        check(next.title == L"Standup", "the soonest one, whatever the order");
        check(std::abs(next.start - clock_() - 600) < 3 && std::abs(next.end - next.start - 1800) < .01, "start and end in the island's clock");
        check(changes == 1, "and that was told once");
        check(until([&] { return waited > 298000 && waited <= 300001; }), "the next question in 5 minutes");
        {
            std::lock_guard lock(server.mutex);
            check(!server.asked.empty() && server.asked[0].starts_with("GET /macros/s/made-up/exec ") && server.asked[0].find("Cookie") == std::string::npos,
                  "the address as it is in the file, no cookie");
        }
        meetings.resumed();
        check(until([&] { return connects == 2; }, 1), "after waking it asks at once");
        Sleep(200);

        // ------------------------------------------------------------ the link
        const auto goes = [&](const std::string& link) {
            static int n = 0;
            const std::string title = "link " + std::to_string(++n);
            again(list({ event(title, title, 600, link) }));
            {
                std::lock_guard lock(openedMutex);
                opened.clear();
            }
            meetings.open(meetings.now().id);
            until([&] { std::lock_guard lock(openedMutex); return !opened.empty(); });
            std::lock_guard lock(openedMutex);
            return opened;
        };
        const auto wide = [](const std::string& t) { return std::wstring(t.begin(), t.end()); };   // all of them ASCII
        const std::wstring calendar = L"https://calendar.google.com/calendar/r/day";
        for (const char* link : { "https://meet.google.com/abc-defg-hij", "https://zoom.us/j/1?pwd=a%20b", "https://us02web.zoom.us/j/2",
                                  "https://teams.microsoft.com/l/meetup-join/19%3a", "https://teams.live.com/meet/1", "https://MEET.Google.com/x" })
            check(goes(link) == wide(link), std::string("opens ") + link);
        for (const char* link : { "", "http://meet.google.com/x", "file:///C:/x.exe", "https://example.com/zoom.us", "https://zoom.us.example.com/j",
                                  "https://notzoom.us/j", "https://zoom.us@example.com/j", "https://example.com\\@zoom.us/j",
                                  "https://zoom.us/j/1\" --flag", "https://example.com:1.zoom.us/j", "https://meet.google.com:444/x", "https://evil.teams.live.com.example.com/x" })
            check(goes(link) == calendar, std::string("the calendar instead of \"") + link + "\"");
        {
            std::lock_guard lock(openedMutex);
            opened.clear();
        }
        meetings.open("nobody");
        check(until([&] { std::lock_guard lock(openedMutex); return opened == calendar; }), "one that is gone: the calendar");

        // ------------------------------------------------------------ which one
        again(list({ event("series", "Daily", 600) }));
        const std::string first = meetings.now().id;
        again(list({ event("series", "Daily", 4200) }));
        check(!first.empty() && meetings.now().id != first, "each time of a repeated meeting has its own id");

        const std::string kept = meetings.now().id;
        check(again("Sorry, something went wrong", 500) && meetings.now().id == kept, "an error: the last good list stays");
        check(again("<!DOCTYPE html><title>Sign in</title>") && meetings.now().id == kept, "a page instead of a list: it stays");
        check(again("[{\"i\":1}]") && meetings.now().id == kept, "a list of something else: it stays");
        check(again("[]") && meetings.now().id.empty(), "an empty list: no meeting");

        again(list({ event("old", "Old", -310), event("soon", "Soon", 600) }));
        check(meetings.now().title == L"Soon", "one that began more than 5 minutes ago is over");
        again(list({ event("first", "First", -298), event("second", "Second", 900) }));
        const int before = changes;
        check(meetings.now().title == L"First", "one stays for 5 minutes after its start");
        check(until([&] { return meetings.now().title == L"Second" && changes > before; }, 5), "then the next one comes, and that is told");

        const unsigned short port = serverPort;
        serverPort = 1;   // nothing listens there: as with no network
        waited = 0;
        meetings.resumed();
        check(until([&] { return waited > 58000 && waited <= 60001; }, 20), "no answer at all: asked again in a minute");
        check(meetings.now().title == L"Second", "and the last good list stays");
        serverPort = port;

        std::lock_guard lock(server.mutex);
        server.delay = 1000, server.body = list({ event("late", "Late", 600) });
    }
    check(!unsecured, "every request was to be encrypted");

    {
        const int before = changes;
        ULONGLONG took;
        {
            auto meetings = std::make_unique<Meetings>(clock_, changed, good);
            Sleep(300);   // the answer is on its way
            const ULONGLONG start = GetTickCount64();
            meetings.reset();
            took = GetTickCount64() - start;
        }
        Sleep(1500);
        check(took < 100 && changes == before, "it ends at once, also in the middle of a question, and tells nothing afterwards");
    }

    check(!strays, "nobody but the script was asked");
    fs::remove_all(base);
    printf(failures ? "%d failures\n" : "OK: 0 failures\n", failures);
    return failures != 0;
}
