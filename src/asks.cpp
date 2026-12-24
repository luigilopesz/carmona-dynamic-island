#include "asks.h"
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <mutex>
#include <optional>
#include <thread>

#pragma comment(lib, "windowsapp.lib")

namespace {

namespace json = winrt::Windows::Data::Json;

#ifdef ISLAND_TEST   // the tests' island has a pipe of its own: one that runs is left out of them
constexpr wchar_t kPipe[] = L"\\\\.\\pipe\\dynamic-island-test-";
#else
constexpr wchar_t kPipe[] = L"\\\\.\\pipe\\dynamic-island-ask-";
#endif
constexpr size_t kLargest = 256 * 1024;   // a request
constexpr size_t kMost = 32;              // helpers at once

std::wstring pipeName() {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return kPipe + std::to_wstring(session);
}

// a process's program file; empty: it cannot be said
std::wstring programOf(DWORD pid) {
    wchar_t path[1024];
    DWORD n = 1024;
    const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    if (!QueryFullProcessImageNameW(h, 0, path, &n)) n = 0;
    CloseHandle(h);
    return std::wstring(path, n);
}

// Whether the other end of the pipe is this same program. Nothing else is heard, and nothing else is told.
bool ourselves(DWORD pid) {
    const std::wstring mine = programOf(GetCurrentProcessId()), theirs = programOf(pid);
    return !mine.empty() && CompareStringOrdinal(mine.c_str(), -1, theirs.c_str(), -1, TRUE) == CSTR_EQUAL;
}

// Whether a text reads as it is written. A list of what is allowed, so that what nobody has thought of gets no buttons:
// the printable ASCII, line breaks and the Latin letters U+00C0 to U+00FF. Further up, letters pass for others: a
// dotless i (U+0131) for an i, a long s (U+017F) for an f.
bool readable(std::wstring_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](wchar_t c) {
        return c == L'\n' || (c >= 0x20 && c < 0x7f) || (c >= 0xc0 && c <= 0xff && c != 0xd7 && c != 0xf7);
    });
}

// {"v":1,"session":…,"text":…}. Nothing: not one, or one that may have no buttons.
std::optional<Asks::Request> parse(const std::string& line) {
    try {   // a value of another kind, or a nest too deep, throws
        json::JsonObject o{ nullptr };
        if (!json::JsonObject::TryParse(winrt::to_hstring(line), o) || o.GetNamedNumber(L"v") != 1) return {};
        Asks::Request r{ 0, winrt::to_string(o.GetNamedString(L"session")), std::wstring(o.GetNamedString(L"text")) };
        if (r.session.empty() || r.session.size() > 100 || !readable(r.text)) return {};
        return r;
    } catch (const winrt::hresult_error&) {
        return {};
    }
}

}  // namespace

struct Asks::Impl {
    struct Link {              // one instance of the pipe
        HANDLE pipe = INVALID_HANDLE_VALUE;
        OVERLAPPED io{};       // one thing at a time: a helper to come, then what it sends
        char buffer[4096];
        std::string in;
        bool connected = false;
        bool early = false;    // the helper came before it was waited for
        unsigned id = 0;       // of its request; 0: none has come

        ~Link() {
            DWORD n = 0;       // a pending read writes into buffer and io until it has ended
            if (CancelIoEx(pipe, &io)) GetOverlappedResult(pipe, &io, &n, TRUE);
            CloseHandle(pipe);
            CloseHandle(io.hEvent);
        }
    };

    const std::function<void()> changed;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    mutable std::mutex mutex;                        // over the next two
    std::vector<Request> requests;                   // the oldest first
    std::vector<std::pair<unsigned, bool>> answers;  // clicked, not yet sent
    std::vector<std::unique_ptr<Link>> links;        // the worker's alone, as is the next
    unsigned last = 0;
    std::thread worker;

    Impl(std::function<void()> ch) : changed(std::move(ch)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
        CloseHandle(wake);
    }

    void listen() {
        auto l = std::make_unique<Link>();
        // the first instance takes the name or nothing: a stranger that has it is never joined
        l->pipe = CreateNamedPipeW(pipeName().c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (links.empty() ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                   PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr);
        if (l->pipe == INVALID_HANDLE_VALUE) return;
        l->io.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ConnectNamedPipe(l->pipe, &l->io)) {
            const DWORD error = GetLastError();
            // a helper that was quicker than this: nothing is pending then, and io says nothing of it. The same for one that
            // has left again, which hear() drops, so that the next one is waited for
            if (error == ERROR_PIPE_CONNECTED || error == ERROR_NO_DATA) l->early = true, SetEvent(l->io.hEvent);
            else if (error != ERROR_IO_PENDING) return;
        }
        links.push_back(std::move(l));
    }

    static bool read(Link& l) {
        return ReadFile(l.pipe, l.buffer, sizeof l.buffer, nullptr, &l.io) || GetLastError() == ERROR_IO_PENDING;
    }

    bool forget(unsigned id) {   // under the mutex
        return std::erase_if(requests, [&](const Request& r) { return r.id == id; }) != 0;
    }

    // What has come down one pipe. False: nothing more is wanted of it.
    bool take(Link& l, DWORD n) {
        if (l.id) return true;   // what follows a request is nobody's
        l.in.append(l.buffer, n);
        const size_t end = l.in.find('\n');
        if (end == std::string::npos) return l.in.size() <= kLargest;
        auto r = end <= kLargest ? parse(l.in.substr(0, end)) : std::nullopt;
        if (!r) return false;
        l.id = r->id = ++last;
        l.in = {};
        {
            std::lock_guard lock(mutex);
            requests.push_back(std::move(*r));
        }
        changed();
        return true;
    }

    void hear(size_t i) {
        Link& l = *links[i];
        DWORD n = 0;
        const bool good = (!l.connected && l.early) || GetOverlappedResult(l.pipe, &l.io, &n, FALSE);
        if (good && !l.connected) {   // a helper has come: who is it?
            DWORD pid = 0;
            l.connected = true;
            if (GetNamedPipeClientProcessId(l.pipe, &pid) && ourselves(pid) && read(l)) return;
        } else if (good && take(l, n) && read(l)) return;
        // gone, or not to be heard: its question goes with it
        const unsigned id = l.id;
        links.erase(links.begin() + i);
        std::unique_lock lock(mutex);
        if (!forget(id)) return;
        lock.unlock();
        changed();
    }

    void send() {
        std::vector<std::pair<unsigned, bool>> clicked;
        {
            std::lock_guard lock(mutex);
            clicked.swap(answers);
        }
        for (const auto& [id, allow] : clicked)
            for (const auto& l : links) {
                if (l->id != id) continue;
                const std::string line = allow ? "{\"behavior\":\"allow\"}\n" : "{\"behavior\":\"deny\"}\n";
                OVERLAPPED out{};
                out.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                DWORD n = 0;
                if (WriteFile(l->pipe, line.data(), static_cast<DWORD>(line.size()), nullptr, &out) || GetLastError() == ERROR_IO_PENDING)
                    GetOverlappedResult(l->pipe, &out, &n, TRUE);   // it fits the pipe's buffer: no wait for the helper
                CloseHandle(out.hEvent);
            }
        if (!clicked.empty()) changed();
    }

    void run() {
        for (;;) {
            if (links.size() < kMost && std::all_of(links.begin(), links.end(), [](const auto& l) { return l->connected; })) listen();
            HANDLE waits[kMost + 2] = { stop, wake };
            DWORD count = 2;
            for (const auto& l : links) waits[count++] = l->io.hEvent;
            // none at all: somebody else has the name. Tried again, as nothing says when it is free.
            const DWORD woke = WaitForMultipleObjects(count, waits, FALSE, links.empty() ? 5000 : INFINITE);
            if (woke == WAIT_OBJECT_0) break;
            if (woke == WAIT_OBJECT_0 + 1) send();
            else if (woke < WAIT_OBJECT_0 + count) hear(woke - WAIT_OBJECT_0 - 2);
        }
        links.clear();   // the helpers hear the pipe break, and Claude's own prompt stands
    }
};

Asks::Asks(std::function<void()> changed) : d(std::make_unique<Impl>(std::move(changed))) {}
Asks::~Asks() = default;

std::vector<Asks::Request> Asks::now() const {
    std::lock_guard lock(d->mutex);
    return d->requests;
}

void Asks::answer(unsigned id, bool allow) {
    {
        std::lock_guard lock(d->mutex);
        if (!d->forget(id)) return;
        d->answers.emplace_back(id, allow);
    }
    SetEvent(d->wake);
}

int askMain() {
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    std::string request, answer;
    char buffer[4096];
    DWORD n = 0;
    while (request.size() <= kLargest && ReadFile(in, buffer, sizeof buffer, &n, nullptr) && n) request.append(buffer, n);
    if (request.empty() || request.size() > kLargest) return 0;
    request += '\n';
    const std::wstring name = pipeName();
    HANDLE pipe;
    // anonymous: whoever serves the pipe cannot act as this program
    while ((pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr)) == INVALID_HANDLE_VALUE)
        // every instance taken: the island makes the next one at once
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeW(name.c_str(), 2000)) return 0;
    DWORD pid = 0;
    if (GetNamedPipeServerProcessId(pipe, &pid) && ourselves(pid) && WriteFile(pipe, request.data(), static_cast<DWORD>(request.size()), &n, nullptr)) {
        while (answer.find('\n') == std::string::npos && ReadFile(pipe, buffer, sizeof buffer, &n, nullptr) && n) answer.append(buffer, n);
        if (answer.find('\n') != std::string::npos) WriteFile(out, answer.data(), static_cast<DWORD>(answer.size()), &n, nullptr);
    }
    CloseHandle(pipe);
    return 0;
}
