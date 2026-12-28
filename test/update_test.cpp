// Updating, as tests: a made-up GitHub on 127.0.0.1, and small made-up programs and copies of this one in a temp
// folder. The real GitHub is never asked: WinHttpConnect refuses every other host. Windows is never asked for an
// administrator: ShellExecuteExW is the test's own. One line per check, exit code 1 on any failure.
#include "../src/update.h"
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include <winrt/base.h>   // to_string, for the lines of the report
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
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
double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}
template <class F> bool until(F&& true_, double most = 5) {
    for (const double end = seconds() + most; !true_(); Sleep(2))
        if (seconds() > end) return false;
    return true;
}
bool has(const std::string& in, const std::string& what) { return in.find(what) != std::string::npos; }

// ====================================================================== Windows, put aside

// Points this program's imports of a function somewhere else and returns where they pointed before, as whatsapp_test does.
void* redirect(const char* function, void* to) {
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    void* first = nullptr;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++) {
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); name->u1.AddressOfData; name++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ||
                strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, function)) continue;
            void* const before = reinterpret_cast<void*>(slot->u1.Function);
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            if (!first) first = before;
        }
    }
    return first;
}

std::atomic<int> strayHosts{ 0 };
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"127.0.0.1")) return ++strayHosts, nullptr;
    return realConnect(session, host, port, reserved);
}

// the third rename of a swap, the new one to the name, fails while this is set
std::atomic<bool> failSwap{ false };
decltype(&MoveFileExW) realMove;
BOOL WINAPI moveStub(LPCWSTR from, LPCWSTR to, DWORD flags) {
    if (failSwap && std::wstring_view(from).ends_with(L"-new.exe")) return SetLastError(ERROR_SHARING_VIOLATION), FALSE;
    return realMove(from, to, flags);
}

// Windows' question for an administrator: noted, never asked. The answer is No (-1), or a program that ends with this.
struct Question { std::wstring verb, file, arguments; int times = 0; } question;
std::atomic<int> answer{ -1 };
std::atomic<double> thinking{ 0 };   // so long the question stays open
HANDLE helper(int code);
BOOL WINAPI shellStub(SHELLEXECUTEINFOW* e) {
    question = { e->lpVerb, e->lpFile, e->lpParameters, question.times + 1 };
    Sleep(static_cast<DWORD>(thinking * 1000));
    if (answer < 0) return SetLastError(ERROR_CANCELLED), FALSE;
    e->hProcess = helper(answer);
    return TRUE;
}

// ====================================================================== a made-up GitHub

struct Answer {
    std::string body;
    int status = 200;
    std::string headers;
    size_t stall = SIZE_MAX;   // no more of the body than this, then nothing until the server goes
};

struct Server {
    std::mutex mutex;                     // over the next two
    std::map<std::string, Answer> at;     // by path; anything else is a 404
    std::vector<std::string> heads;       // every request
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    unsigned short port = 0;
    std::atomic<int> busy{ 0 }, stalled{ 0 };
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread acceptor;

    Server() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        bind(listener, reinterpret_cast<sockaddr*>(&a), n);
        listen(listener, 16);
        getsockname(listener, reinterpret_cast<sockaddr*>(&a), &n);
        port = ntohs(a.sin_port);
        acceptor = std::thread([this] {
            for (;;) {
                const SOCKET s = accept(listener, nullptr, nullptr);
                if (s == INVALID_SOCKET) return;
                ++busy;
                std::thread([this, s] {
                    serve(s);
                    closesocket(s);
                    --busy;
                }).detach();
            }
        });
    }
    ~Server() {
        SetEvent(quit);
        closesocket(listener);
        acceptor.join();
        until([this] { return !busy; });
        CloseHandle(quit);
    }
    std::wstring url() const { return L"http://127.0.0.1:" + std::to_wstring(port); }
    void serve(SOCKET s) {
        std::string in;
        char buffer[4096];
        while (in.find("\r\n\r\n") == std::string::npos) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
        }
        const size_t from = in.find(' ') + 1;
        Answer a{ "", 404 };
        {
            const std::lock_guard lock(mutex);
            heads.push_back(in);
            const auto found = at.find(in.substr(from, in.find(' ', from) - from));
            if (found != at.end()) a = found->second;
        }
        std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\n" + a.headers + "Content-Length: " + std::to_string(a.body.size()) +
                          "\r\nConnection: close\r\n\r\n" + a.body.substr(0, a.stall);
        send(s, out.data(), static_cast<int>(out.size()), 0);
        if (a.stall < a.body.size()) {
            ++stalled;
            WaitForSingleObject(quit, INFINITE);
        }
        shutdown(s, SD_SEND);
    }
    void set(const std::string& path, Answer a) {
        const std::lock_guard lock(mutex);
        at[path] = std::move(a);
    }
    std::vector<std::string> asked() {
        const std::lock_guard lock(mutex);
        return heads;
    }
};

// ====================================================================== made-up programs, and what is on the disk

const std::string Old = "MZ old island";
const std::string New = "MZ new island " + std::string(20000, 'x');   // more than one read's worth
const std::string NewDigest = "sha256:b86d700325fd0cac2fbb3f19c91919ee480a93d26a84d1e1317b8f6fd3350a6a";   // by sha256sum

const std::string Newest = "MZ newest island";
const std::string NewestDigest = "sha256:4a36f1142a9c4f5c9ee197e1077990df3120fc39a48ca9d7240e0fc651edb730";

std::string release(const std::string& tag, size_t size = New.size(), const std::string& digest = NewDigest, const std::string& name = "island.exe") {
    return "{\"tag_name\":\"" + tag + "\",\"name\":\"Island\",\"assets\":[{\"name\":\"notes.txt\",\"size\":5},{\"name\":\"" + name +
           "\",\"size\":" + std::to_string(size) + ",\"digest\":\"" + digest + "\"}]}";
}

fs::path root;   // the run's own temp folder

void write(const fs::path& to, const std::string& bytes) { std::ofstream(to, std::ios::binary) << bytes; }
std::string read(const fs::path& from) {
    std::ifstream in(from, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}
std::string names(const fs::path& folder) {   // what lies there, in order
    std::vector<std::string> all;
    for (const auto& one : fs::directory_iterator(folder)) all.push_back(one.path().filename().string());
    std::sort(all.begin(), all.end());
    std::string out;
    for (const std::string& one : all) out += one + ";";
    return out;
}

// this program again, unseen: "wait" stays, "exit N" goes with that
PROCESS_INFORMATION another(const fs::path& program, const std::wstring& arguments) {
    std::wstring line = L"\"" + program.wstring() + L"\" " + arguments;
    STARTUPINFOW s{ sizeof s };
    PROCESS_INFORMATION p{};
    // its working folder is its own, so that a file written by a bare name never lands in the repository
    CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, program.parent_path().c_str(), &s, &p);
    CloseHandle(p.hThread);
    return p;
}
fs::path ownPath() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

HANDLE helper(int code) { return another(ownPath(), L"exit " + std::to_wstring(code)).hProcess; }

// A folder of its own with a program in it, a made-up GitHub, and updates run against them.
struct Rig {
    Server server;
    fs::path folder, self;
    std::atomic<int> news{ 0 };
    Rig() {
        static int n = 0;
        folder = root / std::to_wstring(++n);
        fs::create_directories(folder);
        self = folder / L"island.exe";
        write(self, Old);
    }
    UpdateSetup setup(const std::wstring& version = L"0.1.0") {
        UpdateSetup s;
        s.latest = server.url() + L"/latest";
        s.downloads = server.url() + L"/download/";
        s.version = version;
        s.self = self;
        return s;
    }
    // GitHub's newest is `tag`, and its island.exe is `file`
    void publish(const std::string& tag, const std::string& file = New, const std::string& digest = NewDigest) {
        server.set("/latest", { release(tag, file.size(), digest) });
        server.set("/download/" + tag + "/island.exe", { file });
    }
    // one click, to its end
    Update::Now run(const std::wstring& version = L"0.1.0") {
        Update u([this] { ++news; }, setup(version));
        u.start();
        until([&] { return u.now().state != Updating::Checking && u.now().state != Updating::Getting; });
        return u.now();
    }
    bool untouched() const { return names(folder) == "island.exe;" && read(self) == Old; }
};

// ====================================================================== the tests

void versions() {
    static_assert(std::string_view(ISLAND_VERSION) == "0.1.0");
    const UpdateSetup real;
    check(real.latest == L"https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/latest.json" &&
              real.downloads == L"https://github.com/luigilopesz/carmona-dynamic-island/releases/download/" && real.version == L"0.1.0" &&
              real.self.empty(),
          "as they stand: GitHub over HTTPS, this version, this program");
    struct Case { const wchar_t* ours; const char* tag; bool newer; };
    for (const Case c : { Case{ L"0.1.0", "v0.2.0", true }, { L"0.1.0", "v0.1.1", true }, { L"0.1.0", "v1.0.0", true }, { L"0.1.0", "v0.1.0", false },
                          { L"0.1.0", "v0.0.9", false }, { L"0.9.0", "v0.10.0", true }, { L"0.10.0", "v0.9.0", false } }) {
        Rig r;
        r.publish(c.tag);
        const Update::Now now = r.run(c.ours);
        const std::wstring theirs = c.newer ? std::wstring(c.tag + 1, c.tag + strlen(c.tag)) : L"";
        check(now.version == theirs && (now.state == Updating::UpToDate) == !c.newer && r.news > 0 && (c.newer || r.untouched()),
              std::string(c.tag) + " against " + winrt::to_string(c.ours) + (c.newer ? ": there is one" : ": up to date"));
    }
    Rig r;
    r.publish("v0.1.0");
    r.run();
    const auto asked = r.server.asked();
    check(asked.size() == 1 && asked[0].starts_with("GET /latest ") && has(asked[0], "\r\nUser-Agent: DynamicIslandForWindows/1.0\r\n"),
          "one question, with our name, and nothing else when up to date");
    // the request line, our header, Host and Connection, and the empty line's two ends
    check(asked.size() == 1 && std::count(asked[0].begin(), asked[0].end(), '\n') == 5 && has(asked[0], "\r\nHost: 127.0.0.1:") &&
              has(asked[0], "\r\nConnection: Keep-Alive\r\n"),
          "  and with nothing more: no cookie, nothing about the PC");
}

void notReached() {
    struct Case { const char* what; Answer answer; Updating state; };
    for (const Case& c : { Case{ "404, none published: up to date", { "", 404 }, Updating::UpToDate }, { "500: not reached", { "", 500 }, Updating::Offline },
                           { "403: not reached", { "", 403 }, Updating::Offline } }) {
        Rig r;
        r.server.set("/latest", c.answer);
        check(r.run().state == c.state && r.server.asked().size() == 1 && r.untouched(), c.what);
    }
    Rig sent;
    sent.publish("v0.2.0");
    sent.server.set("/latest", { "", 302, "Location: /elsewhere\r\n" });
    sent.server.set("/elsewhere", { release("v0.2.0") });
    const Update::Now now = sent.run();
    check(now.state == Updating::Ready && now.version == L"0.2.0" && sent.server.asked().size() == 3,
          "the question follows where it is sent, and that answer counts");
    Rig r;
    UpdateSetup nobody = r.setup();
    {
        const Server gone;
        nobody.latest = gone.url() + L"/latest";
    }
    Update u([] {}, nobody);
    u.start();
    check(until([&] { return u.now().state == Updating::Offline; }, 12) && r.untouched(), "no answer: not reached");
}

void takesItsPlace() {
    Rig r;
    r.publish("v0.2.0");
    r.server.set("/download/v0.2.0/island.exe", { "", 302, "Location: /far/away\r\n" });
    r.server.set("/far/away", { New });
    {
        Update u([&] { ++r.news; }, r.setup());
        u.start();
        until([&] { return u.now().state == Updating::Ready; });
        check(u.now().state == Updating::Ready && u.now().version == L"0.2.0" && r.news >= 3, "there is a newer one: said, fetched and in place");
        u.start();
        Sleep(100);
        check(u.now().state == Updating::Ready && r.server.asked().size() == 3, "  and another click then asks nothing");
    }
    const auto asked = r.server.asked();
    check(asked.size() == 3 && asked[1].starts_with("GET /download/v0.2.0/island.exe ") && asked[2].starts_with("GET /far/away ") &&
              has(asked[2], "\r\nUser-Agent: DynamicIslandForWindows/1.0\r\n"),
          "from the address we put together, on to where GitHub sends it");
    check(names(r.folder) == "island-old.exe;island.exe;" && read(r.self) == New && read(r.folder / L"island-old.exe") == Old,
          "the new one has the name, the old one is -old with its own bytes, no -new is left");
    r.publish("v0.3.0", Newest, NewestDigest);
    check(r.run(L"0.2.0").state == Updating::Ready && names(r.folder) == "island-old.exe;island.exe;" && read(r.self) == Newest &&
              read(r.folder / L"island-old.exe") == New,
          "a second update goes over the first -old");
}

void whileItRuns() {
    Rig r;
    fs::copy_file(ownPath(), r.self, fs::copy_options::overwrite_existing);
    const std::string program = read(r.self);
    const PROCESS_INFORMATION p = another(r.self, L"wait");
    r.publish("v0.2.0");
    check(r.run().state == Updating::Ready && read(r.self) == New && read(r.folder / L"island-old.exe") == program &&
              WaitForSingleObject(p.hProcess, 0) == WAIT_TIMEOUT,
          "a program that runs is renamed and the new one takes its name, and it goes on running");
    TerminateProcess(p.hProcess, 0);
    WaitForSingleObject(p.hProcess, 5000);
    CloseHandle(p.hProcess);

    Rig own;
    fs::copy_file(ownPath(), own.self, fs::copy_options::overwrite_existing);
    own.publish("v0.2.0");
    const PROCESS_INFORMATION it = another(own.self, L"itself " + own.server.url());
    DWORD code = 0;
    WaitForSingleObject(it.hProcess, 20000);
    GetExitCodeProcess(it.hProcess, &code);
    TerminateProcess(it.hProcess, 0);
    CloseHandle(it.hProcess);
    check(code == static_cast<DWORD>(Updating::Ready) && read(own.self) == New && read(own.folder / L"island-old.exe") == program,
          "with no path given, a program puts the new one in its own place");
}

void badAnswers() {
    const auto digest = [](const std::string& d) { return release("v0.2.0", New.size(), d); };
    const std::pair<const char*, std::string> bad[] = {
        { "a tag without v", release("0.2.0") }, { "two numbers", release("v0.2") }, { "four", release("v0.2.0.1") },
        { "something after them", release("v0.2.0-rc1") }, { "five digits", release("v00002.0.0") }, { "an empty number", release("v0..2") },
        { "a space before", release(" v0.2.0") }, { "no tag", "{\"assets\":[]}" }, { "no JSON", "<html>" },
        { "more than 256 KB", release("v0.2.0") + std::string(300'000, ' ') },
        { "no asset of that very name", release("v0.2.0", New.size(), NewDigest, "Island.exe") },
        { "no digest", "{\"tag_name\":\"v0.2.0\",\"assets\":[{\"name\":\"island.exe\",\"size\":5}]}" },
        { "a digest one short", digest(NewDigest.substr(0, NewDigest.size() - 1)) }, { "one long", digest(NewDigest + "0") },
        { "not hex", digest(NewDigest.substr(0, NewDigest.size() - 1) + "g") }, { "another kind", digest("sha512:" + NewDigest.substr(7)) },
        { "size 0", release("v0.2.0", 0) }, { "a size over 32 MB", release("v0.2.0", (32u << 20) + 1) },
        { "no size", "{\"tag_name\":\"v0.2.0\",\"assets\":[{\"name\":\"island.exe\",\"digest\":\"" + NewDigest + "\"}]}" } };
    for (const auto& [what, body] : bad) {
        Rig r;
        r.server.set("/latest", { body });
        r.server.set("/download/v0.2.0/island.exe", { New });
        check(r.run().state == Updating::Failed && r.server.asked().size() == 1 && r.untouched(), std::string(what) + ": failed, and nothing fetched");
    }
    Rig r;
    r.server.set("/latest", { "{\"tag_name\":\"v0.1.0\",\"assets\":[]}" });
    check(r.run().state == Updating::UpToDate, "what is not newer needs no file");
}

void badFiles() {
    std::string wrong = New;
    wrong.back() = 'y';
    const std::string notProgram = "PK not a program";
    struct Case { const char* what; Answer file; size_t size; std::string digest; Updating state; };
    for (const Case& c : { Case{ "a wrong byte", { wrong }, New.size(), NewDigest, Updating::Failed },
                           { "a short file", { New.substr(0, New.size() - 1) }, New.size(), NewDigest, Updating::Failed },
                           { "a longer one", { New + "x" }, New.size(), NewDigest, Updating::Failed },
                           { "no program", { notProgram }, notProgram.size(), "sha256:de3ad0f301e1a25c074012798aa6b0a367019e02d9d55031bed4823070d4342a", Updating::Failed },
                           { "the file is not there", { "", 404 }, New.size(), NewDigest, Updating::Offline } }) {
        Rig r;
        r.server.set("/latest", { release("v0.2.0", c.size, c.digest) });
        r.server.set("/download/v0.2.0/island.exe", c.file);
        check(r.run().state == c.state && r.server.asked().size() == 2 && r.untouched(), std::string(c.what) + ": nothing changes on the disk");
    }
}

void placeNotTaken() {
    {
        Rig r;
        r.publish("v0.2.0");
        failSwap = true;
        check(r.run().state == Updating::Failed && r.untouched(), "the new one cannot be given the name: the old one is back, no -new is left");
        failSwap = false;
    }
    // A folder that only an administrator may write to: the -new file cannot be made. A folder of that name does that.
    Rig r;
    fs::create_directory(r.folder / L"island-new.exe");
    r.publish("v0.2.0");
    struct Case { int answers; Updating state; const char* what; };
    int times = 0;
    for (const Case c : { Case{ -1, Updating::NotAllowed, "a folder we may not write to: Windows asks, No is not allowed" },
                          { static_cast<int>(Updating::Ready), Updating::Ready, "  Yes: the administrator's one says it is in place" },
                          { static_cast<int>(Updating::Offline), Updating::Offline, "  or that GitHub was not reached" },
                          { 99, Updating::Failed, "  anything else it ends with is a failure" } }) {
        answer = c.answers;
        check(r.run().state == c.state && question.times == ++times && question.verb == L"runas" && question.file == r.self.wstring() &&
                  question.arguments == L"--update" && read(r.self) == Old,
              c.what);
    }
}

void ending() {
    // one click, quit once `there`: how long quitting takes, and that nothing comes or changes after it
    const auto quit = [](Rig& r, const std::function<bool()>& there, const char* during) {
        auto u = std::make_unique<Update>([&r] { ++r.news; }, r.setup());
        u->start();
        const bool was = until(there);
        Sleep(50);
        const double from = seconds();
        u.reset();
        const double took = seconds() - from;
        const int news = r.news;
        Sleep(100);
        check(was && took < 1 && r.news == news && read(r.self) == Old,
              std::string("quitting ") + during + " takes " + std::to_string(static_cast<int>(took * 1000)) + " ms");
    };
    Rig download;
    download.publish("v0.2.0");
    download.server.set("/download/v0.2.0/island.exe", { New, 200, "", 100 });   // 100 bytes, then nothing
    quit(download, [&] { return download.server.stalled > 0; }, "in the middle of a download");
    check(download.untouched(), "  of which nothing is on the disk");
    Rig locked;
    fs::create_directory(locked.folder / L"island-new.exe");
    locked.publish("v0.2.0");
    answer = -1, thinking = 3;
    const int times = question.times;
    quit(locked, [&] { return question.times > times; }, "while Windows' question is open");
}

void bounded() {   // this run and everything it starts: 500 MB, and nothing outlives it
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limit.JobMemoryLimit = 500u << 20;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) check(false, "the run is bounded");
    std::thread([] {
        Sleep(60000);
        puts("FAIL the run took too long");
        fflush(stdout);
        ExitProcess(1);
    }).detach();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && std::wstring(argv[1]) == L"wait") return Sleep(60000), 0;
    if (argc > 2 && std::wstring(argv[1]) == L"exit") return _wtoi(argv[2]);
    bounded();
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    // the call the engine makes must exist here for it to be put aside, with whatever engine is linked
    static const void* volatile calls[] = { reinterpret_cast<void*>(&WinHttpConnect), reinterpret_cast<void*>(&ShellExecuteExW),
                                            reinterpret_cast<void*>(&MoveFileExW) };
    realConnect = reinterpret_cast<decltype(realConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));
    realMove = reinterpret_cast<decltype(realMove)>(redirect("MoveFileExW", reinterpret_cast<void*>(moveStub)));
    // without these the real GitHub, or Windows' question on the owner's screen, would be next
    if (!calls[0] || !realConnect || !realMove || !redirect("ShellExecuteExW", reinterpret_cast<void*>(shellStub))) {
        check(false, "Windows' calls are put aside");
        return 1;
    }
    if (argc > 2 && std::wstring(argv[1]) == L"itself") {   // a copy of this program, updating: no path given
        UpdateSetup s;
        s.latest = std::wstring(argv[2]) + L"/latest";
        s.downloads = std::wstring(argv[2]) + L"/download/";
        s.version = L"0.1.0";
        Update u([] {}, s);
        u.start();
        until([&] { return u.now().state != Updating::Checking && u.now().state != Updating::Getting; });
        return static_cast<int>(u.now().state);
    }
    root = fs::temp_directory_path() / (L"island-update-test-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root);

    versions();
    notReached();
    badAnswers();
    badFiles();
    takesItsPlace();
    whileItRuns();
    placeNotTaken();
    ending();

    check(strayHosts == 0, "nothing was asked of another host");
    std::error_code ignored;
    fs::remove_all(root, ignored);
    printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures != 0;
}
