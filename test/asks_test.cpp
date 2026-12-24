// Claude's questions on their way to the island (src/asks.*), as tests. This program is the island, and started with
// --ask it is the helper the add-on starts; a copy of it elsewhere is a stranger. Exit code 1 on any failure. Nothing
// is shown, and its pipe is not the island's (build_asks.cmd), so an island that runs is left out of it.
//   asks_test            the checks
//   asks_test --serve    a stand-in island for test/addon: a line of JSON for every change, "allow 1", "deny 1", "quit"
//   asks_test --raw      sends what it is given down the pipe without asking who serves it
#include "../src/asks.h"
#include "../src/window.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#pragma comment(lib, "windowsapp.lib")

namespace fs = std::filesystem;
namespace json = winrt::Windows::Data::Json;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    failures += !ok;
    fflush(stdout);
}

std::wstring pipeName() {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return L"\\\\.\\pipe\\dynamic-island-test-" + std::to_wstring(session);
}

fs::path self() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return exe;
}

// this program or its copy, given `input`
struct Child {
    PROCESS_INFORMATION p{};
    HANDLE in = nullptr, out = nullptr;
    std::string read;
    Child(const fs::path& exe, const wchar_t* mode, const std::string& input = "", bool hold = false) {
        static const HANDLE job = [] {   // none of them outlives the test
            const HANDLE j = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
            limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(j, JobObjectExtendedLimitInformation, &limit, sizeof limit);
            return j;
        }();
        SECURITY_ATTRIBUTES inherit{ sizeof inherit, nullptr, TRUE };
        HANDLE childIn, childOut;
        CreatePipe(&childIn, &in, &inherit, 0);
        CreatePipe(&out, &childOut, &inherit, 1 << 16);
        SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0);
        std::wstring line = L"\"" + exe.wstring() + L"\" " + mode;
        STARTUPINFOW s{ .cb = sizeof s };
        s.dwFlags = STARTF_USESTDHANDLES;
        s.hStdInput = childIn, s.hStdOutput = childOut, s.hStdError = childOut;
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &s, &p))
            check(false, "the test could not start a program");
        AssignProcessToJobObject(job, p.hProcess);
        CloseHandle(childIn), CloseHandle(childOut);
        say(input);
        if (!hold) CloseHandle(in), in = nullptr;
    }
    ~Child() {
        kill();
        for (const HANDLE h : { in, out, p.hThread, p.hProcess })
            if (h) CloseHandle(h);
    }
    void say(const std::string& text) {
        DWORD n = 0;
        if (in && !text.empty()) WriteFile(in, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
    }
    bool ends(DWORD ms = 3000) { return WaitForSingleObject(p.hProcess, ms) == WAIT_OBJECT_0; }
    void kill() {
        TerminateProcess(p.hProcess, 9);
        ends(5000);
    }
    // what it has written so far, or in all once it has ended
    const std::string& output() {
        char buffer[4096];
        DWORD n = 0;
        while (PeekNamedPipe(out, nullptr, 0, nullptr, &n, nullptr) && n && ReadFile(out, buffer, sizeof buffer, &n, nullptr)) read.append(buffer, n);
        return read;
    }
    bool says(const char* what, int ms = 3000) {
        for (int i = 0; i < ms / 10; ++i) {
            if (output().find(what) != std::string::npos) return true;
            Sleep(10);
        }
        return false;
    }
};

struct Island {
    std::atomic<int> calls = 0;
    std::unique_ptr<Asks> asks = std::make_unique<Asks>([this] { ++calls; });
    // the requests, once there are `n` of them
    std::vector<Asks::Request> waiting(size_t n, int ms = 3000) {
        for (int i = 0;; ++i) {
            auto all = asks->now();
            if (all.size() == n || i >= ms / 10) return all;
            Sleep(10);
        }
    }
};

std::string request(const std::string& text, const std::string& session = "s-1") {
    return "{\"v\":1,\"session\":\"" + session + "\",\"text\":\"" + text + "\"}";
}

// every unit as \uXXXX, so that any text goes into the JSON
std::string escaped(const std::wstring& text) {
    std::string out;
    char unit[8];
    for (const wchar_t c : text) sprintf_s(unit, "\\u%04x", static_cast<unsigned>(c)), out += unit;
    return out;
}

// Nothing comes of it: no request at the island, and the helper says nothing and goes.
void refused(Island& island, const std::string& input, const char* what) {
    Child ask(self(), L"--ask", input);
    const bool gone = ask.ends();
    check(gone && ask.output().empty() && island.waiting(0, 100).empty(), what);
}

// the island's pipe, opened as askMain opens it
std::atomic<DWORD> turnedAway{ 0 };   // the last reason a helper of the two checks below was given
HANDLE connected() {
    const std::wstring name = pipeName();
    HANDLE pipe;
    while ((pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr)) == INVALID_HANDLE_VALUE)
        if (const DWORD e = GetLastError(); e != ERROR_PIPE_BUSY || !WaitNamedPipeW(name.c_str(), 2000)) {
            turnedAway = e;
            break;
        }
    return pipe;
}

// until the island has made its pipe: a helper that comes before that finds no island, and goes, as it should
void up() {
    while (!WaitNamedPipeW(pipeName().c_str(), 10)) SwitchToThread();
}

// 500 islands, four helpers at each at once: every question is at its island. A helper that is quicker than the island's
// waiting for it must be heard too.
void crowd() {
    int lost = 0, round = 0;
    for (; round < 500 && !lost; ++round) {   // a bad round is enough: each lost helper costs two seconds
        auto asks = std::make_unique<Asks>([] {});
        up();
        std::thread helpers[4];
        for (std::thread& helper : helpers)
            helper = std::thread([] {
                const HANDLE pipe = connected();
                if (pipe == INVALID_HANDLE_VALUE) return;
                const std::string line = request("ls") + "\n";
                DWORD n = 0;
                WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
                char buffer[64];
                ReadFile(pipe, buffer, sizeof buffer, &n, nullptr);   // until the island goes
                CloseHandle(pipe);
            });
        // a lost one never comes, so a slow PC is given long
        for (const ULONGLONG end = GetTickCount64() + 5000; asks->now().size() < 4 && GetTickCount64() < end;) SwitchToThread();
        lost += 4 - static_cast<int>(asks->now().size());
        asks.reset();
        for (std::thread& helper : helpers) helper.join();
    }
    char what[96];
    sprintf_s(what, "questions four at once: %d of %d did not reach the island (error %lu)", lost, 4 * round, turnedAway.load());
    check(!lost, what);
}

// Helpers that have left again before the island waited for them: it goes on to wait for the next.
void leavers() {
    int deaf = 0, round = 0;
    for (; round < 500 && !deaf; ++round) {
        auto asks = std::make_unique<Asks>([] {});
        up();
        std::thread gone[4];
        for (std::thread& helper : gone) helper = std::thread([] { CloseHandle(connected()); });
        for (std::thread& helper : gone) helper.join();
        Sleep(5);
        const HANDLE pipe = connected();
        const std::string line = request("ls") + "\n";
        DWORD n = 0;
        WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
        for (const ULONGLONG end = GetTickCount64() + 5000; asks->now().empty() && GetTickCount64() < end;) SwitchToThread();
        deaf += asks->now().empty();
        CloseHandle(pipe);
    }
    char what[96];
    sprintf_s(what, "a question after helpers that left: unheard %d times in %d", deaf, round);
    check(!deaf, what);
}

void checks() {
    {
        Child ask(self(), L"--ask", request("echo nobody"));
        check(ask.ends() && ask.output().empty(), "no island: the helper says nothing and goes at once");
    }
    crowd();
    leavers();
    Island island;
    Sleep(100);
    {
        Child ask(self(), L"--ask", request("echo one\\necho \\u00e9 \\u00ff"));
        auto all = island.waiting(1);
        check(all.size() == 1 && all[0].session == "s-1" && all[0].text == L"echo one\necho \u00e9 \u00ff" && all[0].id,
              "a question reaches the island whole, line breaks kept, with its session");
        check(island.calls > 0, "and the island is told");
        check(!ask.ends(300) && ask.output().empty(), "the helper waits for the click");
        if (all.size() == 1) island.asks->answer(all[0].id, true);
        check(island.asks->now().empty(), "answered, it is gone from the list at once");
        check(ask.ends() && ask.output() == "{\"behavior\":\"allow\"}\n", "Allow goes down the helper that asked");
    }
    {
        Child one(self(), L"--ask", request("echo first", "s-1"));
        island.waiting(1);
        Child two(self(), L"--ask", request("echo second", "s-2"));
        auto all = island.waiting(2);
        check(all.size() == 2 && all[0].text == L"echo first" && all[1].text == L"echo second" && all[0].id != all[1].id, "two at once, the older first");
        if (all.size() == 2) island.asks->answer(all[1].id, false);
        check(two.ends() && two.output() == "{\"behavior\":\"deny\"}\n", "Deny of the second is the second's");
        all = island.waiting(1);
        check(!one.ends(200) && one.output().empty() && all.size() == 1 && all[0].text == L"echo first", "and the first still waits");
        const int before = island.calls;
        one.kill();   // as the add-on does once the question was answered in Claude
        check(island.waiting(0).empty(), "a helper that is ended takes its question with it");
        Sleep(50);
        check(island.calls > before, "and the island is told");
        if (all.size() == 1) island.asks->answer(all[0].id, true);   // too late: nothing
        check(island.asks->now().empty(), "a click for a question that is gone does nothing");
    }

    refused(island, request("echo a\\u0007b"), "a control character in the text: no buttons");
    refused(island, request("echo a\\rb"), "a lone carriage return too");
    refused(island, request("cat \\u202egnp.exe"), "a direction-changing character: no buttons");
    refused(island, request("cat \\u2067x\\u2069"), "an isolate too");
    refused(island, request("a\\u2028b"), "and a line separator nobody sees");
    {   // what may have buttons is a list: the printable ASCII, the line break, the Latin letters U+00C0 to U+00FF
        std::wstring all = L"a\n";
        for (wchar_t c = 0x20; c < 0x7f; ++c) all += c;
        for (wchar_t c = 0xc0; c <= 0xff; ++c)
            if (c != 0xd7 && c != 0xf7) all += c;
        Child ask(self(), L"--ask", request(escaped(all)));
        const auto heard = island.waiting(1);
        check(heard.size() == 1 && heard[0].text == all, "every character of the list arrives");
    }
    island.waiting(0);
    const std::pair<const wchar_t*, const char*> unlisted[] = {
        { L"\u00a0", "a no-break space" }, { L"\u00bf", "what is just below the letters" }, { L"\u00d7", "the times sign" },
        { L"\u00f7", "the division sign" }, { L"\u0100", "what is just above the letters" }, { L"\u007f", "DEL" },
        { L"\u0131", "the i without its dot" }, { L"\u017f", "the long s" }, { L"\u0180", "what is further above" },
        { L"\u05d0 > \u05d1", "Hebrew" }, { L"\u200b", "a space of no width" }, { L"\ufeff", "a byte order mark" },
        { L"e\u0301", "a combining mark" }, { L"\u2026", "dots in one" }, { L"\U0001F600", "an emoji" },
        { L"\U000E0041", "a tag character" },
    };
    for (const auto& [text, what] : unlisted)
        refused(island, request(escaped(std::wstring(L"sort ") + text)), (std::string(what) + " is not on the list: no buttons").c_str());
    refused(island, request(escaped(L"Fetch https://example.com/c?d=\U000E0073\U000E0065\U000E0063")), "an address with tag characters behind it: no buttons");
    refused(island, request(""), "nothing to show: no buttons");
    refused(island, request("x", ""), "no session: refused");
    refused(island, "{\"v\":2,\"session\":\"s-1\",\"text\":\"x\"}", "another version: refused");
    refused(island, "not json", "not JSON: refused");
    refused(island, request(std::string(300 * 1024, 'x')), "more than 256 KB: refused");
    {
        Child ask(self(), L"--ask", request(std::string(200 * 1024, 'x')));
        const auto all = island.waiting(1);
        check(all.size() == 1 && all[0].text.size() == 200 * 1024, "200 KB arrives whole");
    }
    island.waiting(0);

    // a program of another kind, here a copy of this one elsewhere
    const fs::path stranger = self().parent_path() / L"stranger" / L"stranger.exe";
    fs::create_directories(stranger.parent_path());
    fs::copy_file(self(), stranger, fs::copy_options::overwrite_existing);
    {
        Sleep(100);
        const int before = island.calls;
        Child ask(stranger, L"--raw", request("echo stranger"));
        check(ask.ends() && island.waiting(0, 100).empty() && island.calls == before, "a stranger that asks is turned away unheard");
    }
    {
        Child ask(self(), L"--ask", request("echo closing"));
        island.waiting(1);
        island.asks.reset();
        check(ask.ends() && ask.output().empty(), "the island closes: the helper says nothing and goes");
    }
    {
        Child serve(stranger, L"--serve", "", true);
        check(serve.says("\"asks\":[]"), "a stranger serves the pipe");
        Child ask(self(), L"--ask", request("echo for-a-stranger"));
        check(ask.ends() && ask.output().empty(), "the helper says nothing to it and goes");
        Sleep(100);
        check(serve.output().find("for-a-stranger") == std::string::npos, "and has told it nothing");
        serve.say("quit\n");
        serve.ends();
    }
}

// Allow counts only for a click of the mouse's own. The island's window says so of every move, press and release, and
// of what a program posts or sends it says no. The window is never shown.
void origin() {
    std::string heard;
    std::unique_ptr<Window> window;
    const auto say = [&](const char* what) { heard += what, heard += window->real() ? "(real) " : " "; };
    Events events;
    events.move = [&](float, float) { say("move"); };
    events.press = [&](float, float) { say("press"); };
    events.release = [&](float, float) { say("release"); };
    window = std::make_unique<Window>(events);
    const HWND input = window->input();
    for (const UINT m : { WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP }) PostMessageW(input, m, 0, 0);
    for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
    for (const UINT m : { WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP }) SendMessageW(input, m, 0, 0);
    check(heard == "move press release move press release " && !IsWindowVisible(input),
          "a click that a program posts or sends is not taken for the mouse's own");
}

void print(const Asks& asks) {
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    json::JsonArray all;
    for (const auto& r : asks.now()) {
        json::JsonObject o;
        o.Insert(L"id", json::JsonValue::CreateNumberValue(r.id));
        o.Insert(L"session", json::JsonValue::CreateStringValue(winrt::to_hstring(r.session)));
        o.Insert(L"text", json::JsonValue::CreateStringValue(r.text));
        all.Append(o);
    }
    printf("{\"asks\":%s}\n", winrt::to_string(all.Stringify()).c_str());
    fflush(stdout);
}

void serve() {
    std::atomic<Asks*> self_{ nullptr };
    Asks asks([&] { if (const auto a = self_.load()) print(*a); });
    self_ = &asks;
    Sleep(100);
    print(asks);
    std::string verb;
    unsigned id = 0;
    while (std::cin >> verb && verb != "quit")
        if (std::cin >> id) asks.answer(id, verb == "allow");
    self_ = nullptr;
}

// no look at who serves: what a program that only wants to be heard would do
void raw() {
    const HANDLE pipe = CreateFileW(pipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return;
    std::string line;
    std::getline(std::cin, line);
    line += '\n';
    DWORD n = 0;
    WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
    char buffer[256];
    while (ReadFile(pipe, buffer, sizeof buffer, &n, nullptr) && n) fwrite(buffer, 1, n, stdout);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    if (mode == L"--ask") return askMain();
    if (mode == L"--serve") return serve(), 0;
    if (mode == L"--raw") return raw(), 0;
    std::thread([] {   // a hang is a failure, not a wait
        Sleep(60000);
        check(false, "the test hung");
        TerminateProcess(GetCurrentProcess(), 2);
    }).detach();
    checks();
    origin();
    printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures != 0;
}
