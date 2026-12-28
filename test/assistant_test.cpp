// The assistant, as tests: Claude is a small server on 127.0.0.1,
// and Windows is made up (the picture, the controls, what is at a point and what has the keyboard, the windows, the mouse,
// the keys, the apps, the ring). One check takes the real screen into memory, looks at its size and that it is not one
// colour, and lets it go; one asks UI Automation about a window of the test's own, on a desktop that is never switched to.
// Nothing is clicked or typed, no real key read, nothing sent off this PC. One line per check, exit code 1 on any failure.
// assistant_test ring <file.png>: the ring alone, as a picture.
#include "../src/assistant.h"
#include "../src/post.h"
#include "../src/ring.h"
#include <winsock2.h>
#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>
#include <wincodec.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

namespace json = winrt::Windows::Data::Json;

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
template <class F> bool until(F&& true_, double most = 2) {
    for (const double end = seconds() + most; !true_(); Sleep(2))
        if (seconds() > end) return false;
    return true;
}
void pause(double s) { Sleep(static_cast<DWORD>(s * 1000)); }
bool has(const std::string& in, const std::string& what) { return in.find(what) != std::string::npos; }
bool same(const RECT& a, const RECT& b) { return EqualRect(&a, &b) != FALSE; }
using Acts = std::vector<std::wstring>;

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

// no input ever reaches Windows: this only counts what should not have been tried
std::atomic<int> sentToWindows{ 0 };
UINT WINAPI sendInput(UINT n, LPINPUT, int) { return ++sentToWindows, n; }

// the registry: a made-up ISLAND_CLAUDE_KEY and nothing else
std::atomic<bool> noKey{ false };
constexpr wchar_t MadeUp[] = L"sk-ant-made-up";
LSTATUS WINAPI registryGet(HKEY root, LPCWSTR sub, LPCWSTR name, DWORD, LPDWORD, PVOID data, LPDWORD size) {
    if (noKey || root != HKEY_CURRENT_USER || !sub || !name || wcscmp(sub, L"Environment") || wcscmp(name, L"ISLAND_CLAUDE_KEY") ||
        *size < sizeof MadeUp)
        return ERROR_FILE_NOT_FOUND;
    memcpy(data, MadeUp, sizeof MadeUp);
    *size = sizeof MadeUp;
    return ERROR_SUCCESS;
}

std::atomic<int> strayHosts{ 0 };
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"127.0.0.1")) return ++strayHosts, nullptr;
    return realConnect(session, host, port, reserved);
}

// ====================================================================== a made-up Claude

struct Request { std::string head, body; };
struct Answer {
    int status = 200;
    std::string body;
    double wait = 0;
};
std::string quoted(const std::wstring& s) { return winrt::to_string(json::JsonValue::CreateStringValue(s).Stringify()); }
std::string quoted(const std::string& s) { return quoted(std::wstring(winrt::to_hstring(s))); }
// a thinking block written as no serialiser would write it: it has to come back exactly so
const std::string Thinking = "{ \"type\":\"thinking\",  \"thinking\": \"a\\/b \\u00e9 } ] \\\"x\\\"\", \"signature\":\"c2ln+/==\" }";
Answer reply(const std::string& plan, const char* stop = "end_turn") {
    return { 200, "{\"id\":\"msg_1\",\"type\":\"message\",\"role\":\"assistant\",\"content\":[" + Thinking + ",{\"type\":\"text\",\"text\":" +
                      quoted(plan) + "}],\"stop_reason\":\"" + stop + "\",\"usage\":{}}" };
}
// one step of a reply: on the control with this number, or 0 and a box
std::string st(const char* does, int id = 1, const std::wstring& text = L"", const char* risk = "none", const std::wstring& name = L"Attach",
               RECT box = {}) {
    return std::string("{\"do\":\"") + does + "\",\"id\":" + std::to_string(id) + ",\"x1\":" + std::to_string(box.left) + ",\"y1\":" +
           std::to_string(box.top) + ",\"x2\":" + std::to_string(box.right) + ",\"y2\":" + std::to_string(box.bottom) + ",\"name\":" + quoted(name) +
           ",\"text\":" + quoted(text) + ",\"risk\":\"" + risk + "\"}";
}
std::string placed(const char* does, RECT box = { 940, 525, 980, 555 }) { return st(does, 0, L"", "none", L"Attach", box); }
std::string plan(const std::vector<std::string>& steps, bool more = false, int level = 1, const std::wstring& say = L"Click the plus.") {
    std::string all;
    for (const auto& s : steps) all += (all.empty() ? "" : ",") + s;
    return "{\"level\":" + std::to_string(level) + ",\"say\":" + quoted(say) + ",\"more\":" + (more ? "true" : "false") + ",\"steps\":[" + all + "]}";
}
const std::string Done = plan({}, false, 1, L"Done.");

struct Server {
    std::mutex mutex;                        // over the next two
    std::vector<Request> log;
    std::deque<Answer> answers;              // one each; then Done
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    unsigned short port = 0;
    std::atomic<int> busy{ 0 };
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
    void serve(SOCKET s) {
        std::string in;
        char buffer[65536];
        size_t end, wanted = SIZE_MAX;
        while ((end = in.find("\r\n\r\n")) == std::string::npos || in.size() < wanted) {
            if (end != std::string::npos && wanted == SIZE_MAX) {
                const size_t at = in.find("Content-Length:");
                wanted = end + 4 + (at < end ? atoi(in.c_str() + at + 15) : 0);
                continue;
            }
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) return;
            in.append(buffer, n);
        }
        Answer a;
        {
            const std::lock_guard lock(mutex);
            log.push_back({ in.substr(0, end + 2), in.substr(end + 4) });
            if (answers.empty()) a = reply(Done);
            else a = answers.front(), answers.pop_front();
        }
        if (a.wait > 0 && WaitForSingleObject(quit, static_cast<DWORD>(a.wait * 1000)) == WAIT_OBJECT_0) return;
        if (!a.status) return;   // no answer at all
        const std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\nContent-Length: " + std::to_string(a.body.size()) +
                                "\r\nConnection: close\r\n\r\n" + a.body;
        send(s, out.data(), static_cast<int>(out.size()), 0);
        shutdown(s, SD_SEND);
    }
    size_t count() {
        const std::lock_guard lock(mutex);
        return log.size();
    }
    Request at(size_t i) {
        const std::lock_guard lock(mutex);
        return i < log.size() ? log[i] : Request{};
    }
    void next(std::deque<Answer> these) {
        const std::lock_guard lock(mutex);
        log.clear();
        answers = std::move(these);
    }
};

// the text blocks of the i-th message of a request, the newest if i < 0: the list, the words, the level
std::vector<std::wstring> texts(const Request& q, int i = -1) {
    std::vector<std::wstring> out;
    const auto messages = member(parsed(q.body), L"messages");
    if (!messages || messages.ValueType() != json::JsonValueType::Array) return out;
    const auto all = messages.GetArray();
    const uint32_t at = i < 0 ? all.Size() - 1 : i;
    if (at >= all.Size()) return out;
    const auto content = member(all.GetAt(at), L"content");
    if (!content || content.ValueType() != json::JsonValueType::Array) return out;
    for (const auto& block : content.GetArray())
        if (text(member(block, L"type")) == L"text") out.push_back(std::wstring(member(block, L"text").GetString()));
    return out;
}
std::wstring line(const Request& q, int i = -1) {
    const auto t = texts(q, i);
    return t.size() < 2 ? L"" : t[t.size() - 2];
}
std::wstring level(const Request& q) {
    const auto t = texts(q);
    return t.empty() ? L"" : t.back();
}
std::wstring controls(const Request& q) {
    const auto t = texts(q);
    return t.size() == 3 ? t[0] : L"";
}
std::wstring model(const Request& q) { return text(member(parsed(q.body), L"model")); }
const std::wstring Haiku = L"claude-haiku-5-5", Sonnet = L"claude-sonnet-5-6", Opus = L"claude-opus-5-6";

// ====================================================================== the part, in a made-up Windows

HWND window(int n) { return reinterpret_cast<HWND>(static_cast<INT_PTR>(n)); }
const HWND Island = window(0x99), Front = window(0x11), Other = window(0x33);   // Other: of another program

Thing control(const wchar_t* name, RECT box = { 935, 520, 985, 560 }, Role role = Role::Button) {
    Thing t;
    t.box = box, t.name = name, t.role = role, t.window = Front;
    return t;
}
Now again(const Thing& t) { return { t.box, t.name, t.off }; }

struct World {
    std::mutex mutex;                        // over all of it
    Shot shot{ { 0, 0, 1920, 1080 }, 1920, 1080, "QUJD" };
    std::vector<Thing> list{ control(L"Attach"), control(L"Reply to Claude", { 480, 900, 1400, 960 }, Role::Edit),
                             control(L"Send", { 1500, 900, 1560, 960 }), control(L"Emoji", { 1440, 900, 1490, 960 }),
                             control(L"Settings", { 20, 20, 60, 60 }) };
    Thing thing = control(L"Attach");        // what Windows has at a point
    Thing focus = control(L"Reply to Claude", { 480, 900, 1400, 960 }, Role::Edit);
    HWND front = Front, under = Front, raises = nullptr;
    About about{ 1, L"claude.exe", L"Claude", L"Chrome_WidgetWin_1" };   // of every window but Other
    bool admin = false, down = false;
    POINT where{};
    std::vector<Listed> apps{ { L"Spotify", L"Spotify.App" }, { L"Spotify Lyrics Viewer", L"Lyrics.App" }, { L"Uninstall Tool", L"Tool.App" } };
    Acts did;                                // every click, key, letter and opening, in order
    RECT ring{};
    int looks = 0, opened = 0;
    std::function<void()> then;              // after each of them, on the assistant's thread; set before the question
};

struct Rig {
    World w;
    Server server;
    std::unique_ptr<Assistant> a;
    explicit Rig(double reading = 30) {
        AssistantSetup s;
        s.api = L"http://127.0.0.1:" + std::to_wstring(server.port);
        s.timeout = 1, s.reading = reading, s.glide = s.between = s.again = .01;
        s.look = [this] { const std::lock_guard lock(w.mutex); return ++w.looks, w.shot; };
        s.list = [this](HWND) {
            const std::lock_guard lock(w.mutex);
            std::vector<Thing> out = w.list;
            for (size_t i = 0; i < out.size(); ++i) out[i].now = [this, i] { const std::lock_guard held(w.mutex); return again(w.list[i]); };
            return out;
        };
        s.at = [this](POINT) {
            const std::lock_guard lock(w.mutex);
            Thing t = w.thing;
            t.now = [this] { const std::lock_guard held(w.mutex); return again(w.thing); };
            return t;
        };
        s.focus = [this] {
            const std::lock_guard lock(w.mutex);
            Thing t = w.focus;
            t.now = [this] { const std::lock_guard held(w.mutex); return again(w.focus); };
            return t;
        };
        s.about = [this](HWND h) { const std::lock_guard lock(w.mutex); return h == Other ? About{ 2, L"notes.exe", L"Notes", L"Notes" } : w.about; };
        s.front = [this] { const std::lock_guard lock(w.mutex); return w.front; };
        s.under = [this](POINT) { const std::lock_guard lock(w.mutex); return w.under; };
        s.admins = [this](HWND) { const std::lock_guard lock(w.mutex); return w.admin; };
        s.pressed = [this](POINT& p) { const std::lock_guard lock(w.mutex); p = w.where; return std::exchange(w.down, false); };
        s.press = [this](POINT p, Press how) {
            const wchar_t* const names[] = { L"click", L"double", L"right", L"down", L"up" };
            did(std::wstring(names[static_cast<int>(how)]) + L" " + std::to_wstring(p.x) + L"," + std::to_wstring(p.y));
        };
        s.held = [] { return false; };
        s.type = [this](const std::wstring& t) { did(L"type " + t); };
        s.key = [this](const std::wstring& k) { did(L"key " + k); };
        s.apps = [this] { const std::lock_guard lock(w.mutex); return w.apps; };
        s.raise = [this](const Listed& app) {
            HWND to{};
            { const std::lock_guard lock(w.mutex); if ((to = w.raises)) w.front = to; }
            if (to) did(L"raise " + app.name);
            return to;
        };
        s.start = [this](const std::wstring& what) {
            { const std::lock_guard lock(w.mutex); w.front = window(0x100 + ++w.opened); }   // what comes of it
            did(L"start " + what);
        };
        s.ring = [this](const RECT& r) { const std::lock_guard lock(w.mutex); w.ring = r; };
        a = std::make_unique<Assistant>([] {}, std::vector<HWND>{ Island }, s);
    }
    void did(std::wstring what) {
        std::function<void()> then;
        { const std::lock_guard lock(w.mutex); w.did.push_back(std::move(what)); then = w.then; }
        if (then) then();
    }
    Acts acts() {
        const std::lock_guard lock(w.mutex);
        return w.did;
    }
    RECT ring() {
        const std::lock_guard lock(w.mutex);
        return w.ring;
    }
    int looks() {
        const std::lock_guard lock(w.mutex);
        return w.looks;
    }
    void change(const std::function<void(World&)>& how) {
        const std::lock_guard lock(w.mutex);
        how(w);
    }
    // nothing done yet, and the windows as they were
    void fresh() {
        change([](World& world) { world.did.clear(), world.front = world.under = Front, world.admin = false; });
    }
    void clickAt(int x, int y) {
        change([&](World& world) { world.where = { x, y }, world.down = true; });
    }
    bool is(Helping s, double most = 2) {
        return until([&] { return a->now().state == s; }, most);
    }
    bool asked(size_t n) {
        return until([&] { return server.count() == n; });
    }
    // a new question, answered like this
    bool question(std::deque<Answer> answers, Helping then) {
        a->stop();
        server.next(std::move(answers));
        a->ask(L"do it");
        return is(then);
    }
};

void theRequest() {
    Rig r;
    r.change([](World& w) {
        w.list[1].value = L"hello", w.list[1].focus = true;
        w.list[3].off = true, w.list[3].selected = true, w.list[4].on = w.list[4].open = true;
    });
    r.a->ask(L"attach a picture for me");
    const bool came = r.asked(1) && r.is(Helping::Showing);
    const Request q = r.server.at(0);
    check(came && q.head.starts_with("POST /v1/messages ") && has(q.head, "\r\nx-api-key: sk-ant-made-up\r\n") &&
              has(q.head, "\r\nanthropic-version: 2026-10-21\r\n") && has(q.head, "Content-Type: application/json") &&
              has(q.head, "User-Agent: DynamicIslandForWindows/1.0\r\n") && !has(q.head, "never") && !has(q.head, "Authorization"),
          "one POST to /v1/messages with ISLAND_CLAUDE_KEY's key, not ANTHROPIC_API_KEY's");
    bool right = false;
    if (const auto body = parsed(q.body)) {
        const auto o = body.GetObject();
        const auto messages = o.GetNamedArray(L"messages");
        const auto content = messages.GetObjectAt(0).GetNamedArray(L"content");
        const auto source = content.GetObjectAt(0).GetNamedObject(L"source");
        const auto config = o.GetNamedObject(L"output_config");
        const std::wstring system{ o.GetNamedString(L"system") };
        right = model(q) == Haiku && o.GetNamedNumber(L"max_tokens") == 8192 &&
                o.GetNamedObject(L"cache_control").GetNamedString(L"type") == L"ephemeral" &&
                system.starts_with(L"You are the helper in a small bar") && system.find(L"\nlevel: how hard") < system.find(L"\nsay: one short") &&
                config.GetNamedString(L"effort") == L"medium" &&
                has(q.body, R"("required":["level","say","more","steps"],"properties":{"level":{"type":"integer","enum":[1,2,3]},)") &&
                !o.HasKey(L"thinking") && !o.HasKey(L"temperature") && !o.HasKey(L"tools") && messages.Size() == 1 && content.Size() == 4 &&
                content.GetObjectAt(0).GetNamedString(L"type") == L"image" && source.GetNamedString(L"data") == L"QUJD" &&
                source.GetNamedString(L"media_type") == L"image/jpeg" && line(q) == L"attach a picture for me" && level(q) == L"You are level 1.";
    }
    check(right && controls(q) == L"Window: \"Claude\" (claude.exe)\n"
                                  L"1 button \"Attach\" 935,520,985,560\n"
                                  L"2 edit \"Reply to Claude\" 480,900,1400,960 focus value \"hello\"\n"
                                  L"3 button \"Send\" 1500,900,1560,960\n"
                                  L"4 button \"Emoji\" 1440,900,1490,960 off selected\n"
                                  L"5 button \"Settings\" 20,20,60,60 on open",
          "  the picture, the list of controls, their words and the level: Haiku, medium, the schema with level first");
}

void theSteps() {
    Rig r;
    std::vector<RECT> rings;
    r.w.then = [&] { rings.push_back(r.ring()); };
    r.server.next({ reply(plan({ st("click"), st("type", 2, L"hi"), st("click", 4) }, true)) });
    r.a->ask(L"wave at them");
    const bool done = r.asked(2) && r.is(Helping::Showing);
    const Request second = r.server.at(1);
    check(done && r.acts() == Acts{ L"click 960,540", L"click 940,930", L"type hi", L"click 1465,930" } && r.looks() == 2 && rings.size() == 4 &&
              same(rings[0], r.w.list[0].box) && same(rings[1], r.w.list[1].box) && same(rings[3], r.w.list[3].box) &&
              line(second) == L"Done: 1, 2, 3." && line(second, 0) == L"wave at them" && has(second.body, Thinking),
          "three steps from one reply, by number, in order, the ring on each, one look; then Claude's content byte for byte");
    r.fresh();
    r.w.then = {};
    const Answer nine = reply(plan({ st("double_click"), st("right_click", 4), placed("scroll_down", { 0, 0, 1900, 1000 }), st("scroll_up", 2),
                                     st("click"), st("click"), st("click"), st("click"), st("click", 4) }));
    r.question({ nine, nine }, Helping::Showing);   // twice: the box sends it from Haiku to Sonnet
    r.asked(3);
    const Acts acts = r.acts();
    check(acts.size() == 8 && acts[0] == L"double 960,540" && acts[1] == L"right 1465,930" && acts[2] == L"down 950,500" && acts[3] == L"up 940,930",
          "  double, right, a whole pane scrolled; of nine steps the first eight, then a new look");
}

void theOk() {
    Rig r;
    r.server.next({ reply(plan({ st("click", 3, L"", "none", L"Send"), st("click", 4) })) });
    r.a->ask(L"send it");
    const bool asking = r.is(Helping::Asking);
    const auto n = r.a->now();
    check(asking && n.ask == L"Click \u201cSend\u201d?" && n.say == L"Click the plus." && n.name == L"Send" && !n.theirs &&
              same(n.target, r.w.list[2].box) && same(r.ring(), n.target) && (pause(.15), r.acts().empty()),
          "\"Send\" asks with the question and the ring, and nothing is done without an OK");
    r.a->ok(), r.a->ok();
    const bool done = r.is(Helping::No);
    r.a->ok();
    pause(.05);
    check(done && r.acts() == Acts{ L"click 1530,930", L"click 1465,930" } && r.server.count() == 1,
          "  one OK, said thrice: that step once, and the next one goes on by itself");
    r.fresh();
    std::wstring doing;
    r.w.then = [&] { doing = r.a->now().say; };
    r.change([](World& w) { w.list[2].name = L"Send to everyone in the whole company"; });
    r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
    const std::wstring ask = r.a->now().ask;
    r.a->ok();
    check(r.is(Helping::No) && ask == L"Click \u201cSend to everyone in\u2026\u201d?" && doing == L"Clicking \u201cSend to everyone in\u2026\u201d",
          "  a long name is cut inside the question, which still ends as one");
}

void never() {
    bool stopped, late;
    {
        Rig r;
        const bool asking = r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
        r.a->stop();
        r.a->ok();
        pause(.1);
        const RECT ring = r.ring();
        stopped = asking && r.is(Helping::No) && r.acts().empty() && IsRectEmpty(&ring);
    }
    {
        Rig r(.3);
        const bool asking = r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
        late = asking && r.is(Helping::No, 1);
        r.a->ok();
        pause(.1);
        late &= r.acts().empty();
    }
    check(stopped && late, "no click after stop(), nor after the time for the OK");

    // whatever changed between the question and the OK
    struct Row { const char* what; std::function<void(World&)> change; std::wstring told; Acts acts = {}; };
    const Row rows[] = {
        { "renamed", [](World& w) { w.list[2].name = L"Other"; }, L"That did not work: the screen has changed." },
        { "moved", [](World& w) { OffsetRect(&w.list[2].box, 30, 0); }, L"", { L"click 1560,930" } },
        { "covered", [](World& w) { w.under = Other; }, L"That did not work: something is in front of it." },
        { "the island stays", [](World& w) { w.under = Island; }, L"That did not work: something is in front of it." },
        { "switched off", [](World& w) { w.list[2].off = true; }, L"That did not work: it is switched off." },
        { "the island gets out of the way", [](World& w) { w.under = Island; }, L"", { L"click 1530,930" } } };
    bool every = true;
    for (const Row& row : rows) {
        Rig r;
        bool ok = r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
        r.change(row.change);
        r.a->ok();
        if (std::string(row.what) == "the island gets out of the way") pause(.15), r.change([](World& w) { w.under = Front; });
        ok &= row.told.empty() ? r.is(Helping::No) : r.asked(2) && line(r.server.at(1)) == row.told;
        if (!ok || r.acts() != row.acts) every = false, printf("     %s\n", row.what);
    }
    check(every, "  renamed, covered or switched off: no click, another look; moved: clicked where it is now");
}

void theirsAndFree() {
    Rig r;
    struct Case { const char* what; std::function<void(World&)> set; const char* risk = "none"; const wchar_t* claude = L"Attach"; };
    const World plain;
    const auto reset = [&] {
        r.fresh();
        r.change([&](World& w) { w.list = plain.list, w.focus = plain.focus, w.thing = plain.thing; });
    };
    const Case theirs[] = {
        { "Install now", [](World& w) { w.list[0].name = L"Install now"; } },
        { "Confirm and pay", [](World& w) { w.list[0].name = L"Confirm and pay"; } },
        { "Permitir", [](World& w) { w.list[0].name = L"Permitir"; } },
        { "accents", [](World& w) { w.list[0].name = L"TERMINAR SESS\u00c3O\u2026"; } },
        { "a password field", [](World& w) { w.list[0] = control(L"Senha", w.list[0].box, Role::Edit), w.list[0].password = true; } },
        { "our window", [](World& w) { w.front = w.under = Island; } },
        { "an administrator's", [](World& w) { w.admin = true; } },
        { "Claude's risk, no name", [](World& w) { w.list[0].name = L""; }, "theirs" },
        { "Claude's name, no other", [](World& w) { w.list[0].name = L""; }, "none", L"Buy now" },
        { "its button's", [](World& w) { w.list[0].name = L"cart", w.list[0].role = Role::Image, w.list[0].parent = L"Buy"; } } };
    bool every = true;
    for (const Case& c : theirs) {
        reset();
        r.change(c.set);
        const bool shown = r.question({ reply(plan({ st("click", 1, L"", c.risk, c.claude) })) }, Helping::Showing) && r.a->now().theirs &&
                           same(r.a->now().target, r.w.list[0].box);
        r.a->ok();
        pause(.03);
        if (!shown || !r.acts().empty()) every = false, printf("     not held back: %s\n", c.what);
    }
    reset();
    r.change([](World& w) { w.focus = {}; });
    every &= r.question({ reply(plan({ st("keys", 0, L"enter", "theirs") })) }, Helping::Showing) && r.a->now().theirs &&
             r.a->now().say == L"I leave that one to you: Click the plus." && r.acts().empty();
    check(every, "theirs: install, pay, permit, a password, our window, an administrator's, Claude's risk: ringed or said, never done");

    const Case free[] = {
        { "a conversation", [](World& w) { w.list[0].name = L"Install the update", w.list[0].role = Role::ListItem; } },
        { "a page", [](World& w) { w.list[0].name = L"How to install Python", w.list[0].role = Role::Link; } },
        { "Sender", [](World& w) { w.list[0].name = L"Sender"; } },
        { "Postal code", [](World& w) { w.list[0].name = L"Postal code"; } },
        { "Payments", [](World& w) { w.list[0].name = L"Payments"; } },
        { "a pane", [](World& w) { w.list.clear(), w.thing = control(L"Send \u2014 Mail", w.thing.box, Role::Other); } } };
    every = true;
    for (const Case& c : free) {
        reset();
        r.change(c.set);
        const std::string s = std::string(c.what) == "a pane" ? placed("click") : st("click");
        const bool done = r.question({ reply(plan({ s })) }, Helping::No);
        if (!done || r.acts() != Acts{ L"click 960,540" }) every = false, printf("     held back: %s\n", c.what);
    }
    check(every, "  and free: \"Install the update\" in a list, \"How to install Python\", Sender, a pane with \"Send\" in its title");
}

void keysAndTerminals() {
    Rig r;
    const World plain;
    // then: Asking with this question; Showing: theirs, or with words, refused and Claude told them
    struct Row { const char* what; std::function<void(World&)> set; std::string step; Helping then; std::wstring ask; Acts acts = {}; };
    const auto enter = st("keys", 0, L"enter");
    const auto focused = [](const wchar_t* name, Role role = Role::Edit) {
        return [name, role](World& w) { w.focus = control(name, w.focus.box, role); };
    };
    const Row rows[] = {
        { "Search", focused(L"Search"), enter, Helping::No, L"", { L"key enter" } },
        { "a message", focused(L"Message to Ana"), enter, Helping::Asking, L"Press Enter in \u201cMessage to Ana\u201d?" },
        { "an address bar", focused(L"Address and search bar"), enter, Helping::Asking, L"Press Enter in \u201cAddress and search b\u2026\u201d?" },
        { "Explorer", [](World& w) { w.focus.name = L"Search", w.about.exe = L"explorer.exe"; }, enter, Helping::Asking, L"Press Enter in \u201cSearch\u201d?" },
        { "Allow", focused(L"Allow", Role::Button), enter, Helping::Showing, L"" },
        { "space on Allow", focused(L"Allow", Role::Button), st("keys", 0, L"space"), Helping::Showing, L"" },
        { "typing on Send", focused(L"Send", Role::Button), st("type", 0, L"a b"), Helping::Showing, L"the cursor is not in a text field" },
        { "delete in a list", focused(L"Invoice", Role::ListItem), st("keys", 0, L"delete"), Helping::Asking, L"Press Delete?" },
        { "delete in a field", focused(L"Message to Ana"), st("keys", 0, L"delete"), Helping::No, L"", { L"key delete" } },
        { "a console", [](World& w) { w.about.kind = L"ConsoleWindowClass"; }, st("type", 0, L"dir"), Helping::Showing, L"" },
        { "a terminal", focused(L"Terminal 1, bash"), st("keys", 0, L"Ctrl+V"), Helping::Showing, L"" },
        { "a script", focused(L"Message to Ana"), st("type", 0, L" JavaScript:alert(1)"), Helping::Showing, L"a text that runs a script is not typed" } };
    bool every = true;
    for (const Row& row : rows) {
        r.fresh();
        r.change([&](World& w) { w.focus = plain.focus, w.about = plain.about; });
        r.change(row.set);
        bool ok = r.question({ reply(plan({ row.step })) }, row.then);
        if (row.then == Helping::Asking) ok &= r.a->now().ask == row.ask && r.acts().empty();
        else ok &= r.acts() == row.acts;
        if (row.then == Helping::Showing)
            ok &= row.ask.empty() ? r.a->now().theirs : !r.a->now().theirs && r.asked(2) && line(r.server.at(1)) == L"That did not work: " + row.ask + L".";
        if (!ok) every = false, printf("     %s\n", row.what);
    }
    r.fresh();
    r.change([&](World& w) { w.about = plain.about, w.focus = control(L"Message to Ana", w.focus.box, Role::Edit); });
    r.question({ reply(plan({ enter })) }, Helping::Asking);
    r.a->ok();
    every &= r.is(Helping::No) && r.acts() == Acts{ L"key enter" };
    check(every, "Enter is free in \"Search\", asks in a message and in Explorer, is theirs on \"Allow\"; nothing typed in a terminal");
}

void addresses() {
    Rig r;
    const auto open = [&](const wchar_t* what, Helping then, const wchar_t* words = L"do it") {
        r.a->stop();
        r.fresh();
        r.server.next({ reply(plan({ st("open", 0, what) })) });
        r.a->ask(words);
        return r.is(then);
    };
    bool free = open(L"https://www.google.com/search?q=a%20cat", Helping::No) && r.acts() == Acts{ L"start https://www.google.com/search?q=a%20cat" };
    free &= open(L"https://github.com/AliSharjeell", Helping::No, L"open github") && r.acts() == Acts{ L"start https://github.com/AliSharjeell" };
    bool asks = open(L"https://example.com/?seen=all", Helping::Asking) && r.a->now().ask == L"Open example.com?" && r.acts().empty();
    r.a->ok();
    asks &= r.is(Helping::No) && r.acts() == Acts{ L"start https://example.com/?seen=all" };
    asks &= open(L"https://google.com.evil.example/", Helping::Asking) && r.a->now().ask == L"Open \u2026gle.com.evil.example?";
    asks &= open(L"https://github.evil.example/", Helping::Asking, L"open github");
    check(free && asks, "an address: google.com and a host they named open, another one asks by its host");
    bool refused = true;
    for (const wchar_t* what : { L"file:///C:/Windows", L"http://google.com", L"C:\\Windows\\cmd.exe", L"https://google.com@evil.example/",
                                 L"https://evil.example\\@google.com", L"ms-settings:defaultapps" }) {
        const bool told = open(what, Helping::Showing) && r.asked(2) &&
                          line(r.server.at(1)) == L"That did not work: only an app, a folder or an https address can be opened.";
        if (!told || !r.acts().empty()) refused = false, printf("     %ls\n", what);
    }
    check(refused, "  file:, http:, a path and a disguised host are refused");
}

void stops() {
    Rig r;
    r.w.then = [&] { r.a->stop(); };
    r.server.next({ reply(plan({ st("click"), st("click", 4) }, true)) });
    r.a->ask(L"both");
    const bool between = r.is(Helping::No) && until([&] { return !r.acts().empty(); }) && (pause(.15), r.acts() == Acts{ L"click 960,540" }) &&
                         r.server.count() == 1;
    r.fresh();
    r.server.next({ reply(plan({ st("type", 0, std::wstring(200, L'x')), st("click", 4) }, true)) });
    r.a->ask(L"write");
    const bool within = until([&] { return !r.acts().empty(); }) && (pause(.2), r.acts() == Acts{ L"type " + std::wstring(50, L'x') }) &&
                        r.server.count() == 1;
    check(between && within, "stop() between two steps, or in the middle of a long text: nothing more");
}

void elsewhere() {
    Rig r;
    Answer slow = reply(plan({ st("click") }, true));
    slow.wait = .2;
    r.server.next({ slow });
    r.a->ask(L"do it");
    r.asked(1);
    r.change([](World& w) { w.front = Other; });
    const bool thinking = r.is(Helping::No) && (pause(.2), r.server.count() == 1) && r.looks() == 1 && r.acts().empty();
    r.fresh();
    const bool asking = r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
    r.change([](World& w) { w.front = Other; });
    const bool over = r.is(Helping::No, 1) && (pause(.2), r.server.count() == 1) && r.acts().empty();
    check(thinking && asking && over, "they went to another window, while it thinks or asks: over, and no further picture");
}

void newWords() {
    Rig r;
    r.w.then = [&] { r.change([](World& w) { w.then = {}; }), r.a->ask(L"no, the other one"); };
    r.server.next({ reply(plan({ st("click"), st("click", 4) }, true)) });
    r.a->ask(L"do it");
    const bool dropped = r.asked(2) && r.is(Helping::Showing) && r.acts() == Acts{ L"click 960,540" };
    check(dropped && line(r.server.at(1)) == L"Done so far: 1. no, the other one", "new words while it works: the rest is dropped and they arrive");
    r.fresh();
    const bool asking = r.question({ reply(plan({ st("click", 3) })) }, Helping::Asking);
    r.a->ask(L"Stop.");
    pause(.1);
    check(asking && r.is(Helping::No) && r.server.count() == 1 && r.acts().empty(), "  the word stop alone stops, and Claude hears nothing");
}

void theLastLook() {
    Rig r;
    r.server.next(std::deque<Answer>(25, reply(plan({ st("click") }, true))));
    r.a->ask(L"go on for ever");
    const bool told = until([&] { return r.a->now().say == L"That is as far as I go. Ask me again to go on."; }, 10);
    check(told && r.server.count() == 20 && r.acts().size() == 20, "the 20th look is the last");
    check(model(r.server.at(3)) == Haiku && model(r.server.at(4)) == Sonnet && model(r.server.at(9)) == Sonnet && model(r.server.at(10)) == Opus &&
              level(r.server.at(4)) == L"You are level 2." && level(r.server.at(19)) == L"You are level 3.",
          "  the 5th look is one level up, the 11th two, and never down again");
    r.question({ reply(Done) }, Helping::Showing);
    check(model(r.server.at(0)) == Haiku, "  the next question begins at Haiku again");
}

void secrets() {
    Rig r;
    r.change([](World& w) { w.list[1] = control(L"Senha", w.list[1].box, Role::Edit), w.list[1].password = true, w.list[1].value = L"hunter2"; });
    const bool came = r.question({ reply(Done) }, Helping::Showing);
    const Request q = r.server.at(0);
    const bool hidden = came && !has(q.body, "hunter2") && controls(q).find(L"2 edit \"Senha\" 480,900,1400,960 password\n") != std::wstring::npos;
    r.change([](World& w) { w.about.exe = L"1Password.exe"; });
    const int looks = r.looks();
    const bool not_ = r.question({}, Helping::Showing) && r.a->now().say == L"I don't look at your password manager." && r.server.count() == 0 &&
                      r.looks() == looks;
    check(hidden && not_, "a password's value and a password manager's window are in no request");
}

void opening() {
    Rig r;
    const auto say = [&](const wchar_t* words, const Acts& does) {
        r.a->stop();
        r.change([](World& w) { w.did.clear(); });
        r.a->ask(words);
        return r.is(Helping::No) && until([&] { return r.acts() == does; });
    };
    bool direct = say(L"Open Spotify.", { L"start shell:AppsFolder\\Spotify.App" }) && say(L"abre o Spotify", { L"start shell:AppsFolder\\Spotify.App" }) &&
                  say(L"open my downloads", { L"start shell:Downloads" });
    r.change([](World& w) { w.raises = window(0x44); });
    direct &= say(L"open the Spotify", { L"raise Spotify" }) && r.server.count() == 0 && r.looks() == 0;
    r.change([](World& w) { w.raises = nullptr; });
    r.a->stop();
    r.server.next({ reply(plan({ st("open", 0, L"lyrics") })) });
    r.a->ask(L"open Uninstall Tool");   // never at once: Claude is asked, and its step is checked as any
    const bool asked = r.is(Helping::No) && r.asked(1) && until([&] { return r.acts().back() == L"start shell:AppsFolder\\Lyrics.App"; });
    r.change([](World& w) { w.did.clear(); });
    const bool installer = r.question({ reply(plan({ st("open", 0, L"uninstall tool") })) }, Helping::Showing) && r.a->now().theirs && r.acts().empty();
    check(direct && asked && installer, "\"Open Spotify\" opens with no request; an app by the words of its name, never an uninstaller");
}

// UI Automation for real, about a window of the test's own on a desktop that is never switched to.
void theRealList() {
    const HDESK desk = CreateDesktopW(L"assistant_test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HWND top{}, button{}, edit{}, secret{}, listbox{};
    std::thread owner([&] {
        if (desk && SetThreadDesktop(desk)) {
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            top = CreateWindowExW(0, L"STATIC", L"The test's own", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 700, 500, nullptr, nullptr, nullptr, nullptr);
            const auto child = [&](const wchar_t* kind, const wchar_t* words, DWORD style, int y, int high) {
                return CreateWindowExW(0, kind, words, WS_CHILD | WS_VISIBLE | style, 20, y, 300, high, top, nullptr, nullptr, nullptr);
            };
            button = child(L"BUTTON", L"Attach", 0, 20, 40);
            edit = child(L"EDIT", L"hello", WS_BORDER, 80, 30);
            secret = child(L"EDIT", L"hunter2", WS_BORDER | ES_PASSWORD, 130, 30);
            listbox = child(L"LISTBOX", nullptr, WS_BORDER, 180, 120);
            SendMessageW(listbox, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Install the update"));
        }
        MSG m;
        PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
        SetEvent(ready);
        while (GetMessageW(&m, nullptr, 0, 0) > 0) TranslateMessage(&m), DispatchMessageW(&m);
    });
    WaitForSingleObject(ready, INFINITE);
    bool buttonThere = false, editThere = false, secretThere = false, itemThere = false;
    std::thread reader([&] {
        if (!top || !SetThreadDesktop(desk)) return;
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        winrt::init_apartment();
        winrt::com_ptr<IUIAutomation2> automation;
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation2), automation.put_void()))) return;
        const auto rect = [](HWND h) {
            RECT r{};
            GetWindowRect(h, &r);
            return r;
        };
        for (const Thing& t : hands::controls(automation.get(), top)) {
            buttonThere |= t.role == Role::Button && t.name == L"Attach" && same(t.box, rect(button)) && t.now && same(t.now().box, t.box);
            editThere |= t.role == Role::Edit && t.value == L"hello" && !t.password && same(t.box, rect(edit));
            secretThere |= t.role == Role::Edit && t.password && t.value.empty() && same(t.box, rect(secret));
            RECT inside{};
            const RECT list = rect(listbox);
            itemThere |= t.role == Role::ListItem && t.name == L"Install the update" && IntersectRect(&inside, &list, &t.box) && same(inside, t.box);
        }
    });
    reader.join();
    PostThreadMessageW(GetThreadId(owner.native_handle()), WM_QUIT, 0, 0);
    owner.join();
    CloseHandle(ready);
    if (desk) CloseDesktop(desk);
    if (!(buttonThere && editThere && secretThere && itemThere))
        printf("     button %d, edit %d, password %d, item %d\n", buttonThere, editThere, secretThere, itemThere);
    check(buttonThere && editThere && secretThere && itemThere,
          "UI Automation for real: a button, an edit, a password without its text and a list item, with their boxes");
}

void theRouter() {
    {
        Rig r;
        Answer slow = reply(plan({ st("click", 4) }, false, 3));
        slow.wait = .3;
        r.server.next({ reply(plan({ st("click") }, false, 3, L"")), slow });
        r.a->ask(L"add these up");
        const bool second = r.asked(2);
        const std::wstring shown = r.a->now().say;
        const bool done = r.is(Helping::No);
        std::string expected = r.server.at(0).body;
        for (const auto& [from, to] : { std::pair<std::string, std::string>{ "claude-haiku-5-5", "claude-opus-5-6" },
                                        { "You are level 1.", "You are level 3." } })
            if (const size_t at = expected.find(from); at != std::string::npos) expected.replace(at, from.size(), to);
        check(second && done && model(r.server.at(0)) == Haiku && r.server.at(1).body == expected && r.acts() == Acts{ L"click 1465,930" } &&
                  r.looks() == 1 && shown == L"Asking Opus",
              "level 3 from Haiku: the same messages to Opus, nothing of Haiku's answer in them and none of its steps done");
    }
    {
        Rig r;
        r.server.next({ reply(plan({ placed("click") })), reply(plan({ placed("click") })) });
        r.a->ask(L"click it");
        check(r.is(Helping::No) && r.server.count() == 2 && model(r.server.at(1)) == Sonnet && r.acts() == Acts{ L"click 960,540" },
              "a step without a number from Haiku: thrown away, Sonnet's is done");
    }
    {
        Rig r;
        r.change([](World& w) { w.list[3].off = true; });
        r.server.next({ reply(plan({ st("click", 4) })), reply(plan({ st("click") }, true)) });
        r.a->ask(L"press that");
        check(r.asked(3) && r.is(Helping::Showing) && model(r.server.at(1)) == Sonnet && model(r.server.at(2)) == Sonnet &&
                  line(r.server.at(1)) == L"That did not work: it is switched off.",
              "a step that did not work: one level up, and it stays there for a lower one");
    }
    Rig r;
    r.change([](World& w) { w.list.clear(); });
    Answer slow = reply(plan({ st("Click", 0, L"", "None", L"Attach", { 940, 525, 980, 555 }) }));
    slow.wait = .2;
    r.server.next({ slow });
    r.a->ask(L"click it");
    const bool asked = r.asked(1);
    const std::wstring shown = r.a->now().say;
    check(asked && r.is(Helping::No) && model(r.server.at(0)) == Sonnet && level(r.server.at(0)) == L"You are level 2." &&
              controls(r.server.at(0)).empty() && shown == L"Asking Sonnet" && r.acts() == Acts{ L"click 960,540" },
          "no list: Sonnet at once; \"Click\" counts as \"click\"");
}

void theBox() {
    const auto target = [](Rig& r, RECT box) {
        return r.question({ reply(plan({ placed("show", box) })) }, Helping::Showing) ? r.a->now().target : RECT{};
    };
    bool left;
    {
        Rig r;   // a monitor left of the first
        r.change([](World& w) {
            w.list.clear(), w.shot = { { -2560, 0, 0, 1440 }, 2560, 1440, "QUJD" }, w.thing.box = { -1625, 520, -1575, 560 };
        });
        const bool given = same(target(r, { 940, 525, 980, 555 }), { -1625, 520, -1575, 560 });
        r.change([](World& w) { w.thing.box = { -2000, 200, -1200, 900 }; });
        left = given && same(target(r, { 940, 525, 980, 555 }), { -1622, 523, -1578, 557 });
    }
    Rig r;   // a 4K one, made smaller, and a control on the monitor beside it
    r.change([](World& w) { w.list.clear(), w.shot = { { 0, 0, 3840, 2160 }, 2576, 1449, "QUJD" }, w.thing.box = {}; });
    const SIZE big = pictureSize(3840, 2160), wide = pictureSize(2560, 1440), full = pictureSize(1920, 1080);
    const bool back = same(target(r, { 1288, 720, 1328, 750 }), { 1918, 1071, 1982, 1120 }) && big.cx == 2576 && big.cy == 1449 &&
                      wide.cx == 2560 && wide.cy == 1440 && full.cx == 1920 && full.cy == 1080;
    r.change([](World& w) { w.list = { control(L"Attach", { 1918, 1071, 1982, 1120 }), control(L"Elsewhere", { -500, 0, -400, 50 }) }; });
    r.question({ reply(Done) }, Helping::Showing);
    check(left && back && controls(r.server.at(0)) == L"Window: \"Claude\" (claude.exe)\n1 button \"Attach\" 1287,718,1330,751",
          "boxes go to desk pixels and back: left of the first monitor, a 4K made smaller; another monitor's controls left out");
}

void showing() {
    bool next, over;
    {
        Rig r;
        r.question({ reply(plan({ st("show") }, true)), reply(plan({ st("show") })) }, Helping::Showing);
        r.clickAt(992, 540);   // 7 px beside it
        next = r.asked(2) && line(r.server.at(1)) == L"I clicked it." && r.is(Helping::Showing) && r.acts().empty();
        r.clickAt(960, 540);   // and no more to come
        over = r.is(Helping::No);
        r.question({ reply(plan({ st("show") }, true)) }, Helping::Showing);
        r.clickAt(100, 100);
        over &= r.is(Helping::No) && (pause(.05), r.server.count() == 1);
    }
    check(next && over, "shown: their click on it brings the next step; elsewhere, or with no more to come, it is over");
    Rig r;
    r.question({ reply(plan({ st("show") })) }, Helping::Showing);
    r.change([](World& w) { OffsetRect(&w.list[0].box, 200, 0); });
    const RECT moved{ 1135, 520, 1185, 560 };
    const bool followed = until([&] { return same(r.a->now().target, moved) && same(r.ring(), moved); });
    r.change([](World& w) { w.list[0].box = {}; });
    check(followed && r.is(Helping::No), "  what moves is followed; gone, it is over");
}

void theAnswers() {
    const auto error = [](int status, const std::string& message = "no", const char* type = "x") {
        return Answer{ status, std::string("{\"type\":\"error\",\"error\":{\"type\":\"") + type + "\",\"message\":\"" + message + "\"}}" };
    };
    const Answer fine = reply(plan({ st("show") })), third = reply(plan({ placed("show", { 0, 0, 1920, 500 }) })),
                 upside = reply(plan({ placed("show", { 980, 555, 940, 525 }) })), outside = reply(plan({ placed("show", { 940, 525, 1921, 555 }) })),
                 kind = reply(R"({"level":1,"say":"s","more":false,"steps":[{"do":"show","id":"1"}]})"), nothing = reply("not JSON"),
                 number = reply(plan({ st("click", 9) })), key = reply(plan({ st("keys", 0, L"ctrl+w") })),
                 empty = reply(plan({}, false, 1, L"")), refused = reply(Done, "refusal"), cut = reply(Done, "max_tokens"),
                 schema = reply(Done, "schema_enforcement_failed");
    const Answer silent{ 0, "" }, noContent{ 200, "{\"content\":\"x\",\"stop_reason\":\"end_turn\"}" };
    const std::wstring turned = L"Claude turned it down: ", busy = L"Claude is busy right now. Ask again in a moment.",
                       unusable = L"I didn't get a usable answer. Ask again.";
    // say: not a trouble but an answer card, with these words
    struct Row { const char* what; std::deque<Answer> answers; HelpTrouble trouble; size_t requests; std::wstring say = {}; };
    const Row rows[] = {
        { "401", { error(401) }, HelpTrouble::KeyRefused, 1 }, { "403", { error(403) }, HelpTrouble::KeyRefused, 1 },
        { "400 credit", { error(400, "Your credit balance is too low") }, HelpTrouble::NoCredit, 1 },
        { "402", { error(402) }, HelpTrouble::NoCredit, 1 },
        { "403 billing_error", { error(403, "no", "billing_error") }, HelpTrouble::NoCredit, 1 },
        { "400", { error(400) }, HelpTrouble::None, 1, turned + L"no" }, { "429", { error(429) }, HelpTrouble::Limit, 1 },
        { "404", { error(404, "model: nothing-5") }, HelpTrouble::None, 1, turned + L"model: nothing-5" },
        { "404 bare", { { 404, "<html>" } }, HelpTrouble::None, 1, L"Claude turned it down (error 404)." },
        { "400 long", { error(400, "first\\nsecond\\u0007third " + std::string(200, 'x')) }, HelpTrouble::None, 1,
          turned + L"first second third " + std::wstring(140, L'x') + L"\u2026" },
        { "no answer twice", { silent, silent }, HelpTrouble::Offline, 2 },
        { "529 twice", { error(529), error(529) }, HelpTrouble::None, 2, busy }, { "500 once", { error(500), fine }, HelpTrouble::None, 2 },
        { "refusal", { refused }, HelpTrouble::Declined, 1 }, { "max_tokens to the top", { cut, cut, cut, cut }, HelpTrouble::None, 4, unusable },
        { "no content to the top", { noContent, noContent, noContent, noContent }, HelpTrouble::None, 4, unusable },
        { "schema once", { schema, fine }, HelpTrouble::None, 2 }, { "a third to the top", { third, third, third, third }, HelpTrouble::None, 4, unusable },
        { "upside down", { upside, fine }, HelpTrouble::None, 2 }, { "outside", { outside, fine }, HelpTrouble::None, 2 },
        { "wrong type", { kind, fine }, HelpTrouble::None, 2 }, { "no JSON", { nothing, fine }, HelpTrouble::None, 2 },
        { "no such number", { number, fine }, HelpTrouble::None, 2 }, { "no such key", { key, fine }, HelpTrouble::None, 2 },
        { "nothing in it", { empty, fine }, HelpTrouble::None, 2 } };
    Rig r;
    bool every = true, sentBack = false, forgotten = true;
    for (const Row& row : rows) {
        const unsigned before = r.a->now().troubles;
        const bool none = row.trouble == HelpTrouble::None;
        const bool came = r.question(row.answers, none ? Helping::Showing : Helping::No) && r.asked(row.requests) &&
                          until([&] { return r.a->now().troubles == before + !none; });
        const auto n = r.a->now();
        if (!came || (!none && n.trouble != row.trouble) || (!row.say.empty() && (n.say != row.say || !IsRectEmpty(&n.target))))
            every = false, printf("     %s\n", row.what);
        if (std::string(row.what) == "a third to the top")
            sentBack = line(r.server.at(2)) == L"do it" && model(r.server.at(2)) == Opus && line(r.server.at(3)).starts_with(L"That did not work: ");
        if (!row.say.empty()) {   // asked again without stop(): nothing of the last question goes with it
            r.a->ask(L"again");
            forgotten &= r.asked(row.requests + 1) && r.is(Helping::Showing) && line(r.server.at(row.requests), 0) == L"again" &&
                         model(r.server.at(row.requests)) == Haiku;
        }
    }
    check(every, "refused, no credit, limit, declined, offline, turned down, busy, unusable: each said as itself, asked again where the brief says");
    check(sentBack && forgotten, "  at the top a step that cannot be is sent back once; after a card of trouble all is forgotten");

    noKey = true;
    const int looks = r.looks();
    const unsigned before = r.a->now().troubles;
    const bool told = r.question({}, Helping::No) && until([&] { return r.a->now().troubles == before + 1; }) &&
                      r.a->now().trouble == HelpTrouble::NoKey;
    check(told && r.server.count() == 0 && r.looks() == looks, "no ISLAND_CLAUDE_KEY: said, and no picture taken or sent");
    noKey = false;
}

void theMouse() {
    const RECT desk{ -1920, 0, 1920, 1080 };
    const auto click = mouseInputs({ -100, 50 }, Press::Click, desk, false);
    const auto flags = [](const std::vector<INPUT>& in) {
        std::vector<DWORD> out;
        for (size_t i = 1; i < in.size(); ++i) out.push_back(in[i].mi.dwFlags);
        return out;
    };
    using F = std::vector<DWORD>;
    const F left{ MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP }, right{ MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP };
    const auto scroll = mouseInputs({ 0, 0 }, Press::ScrollDown, desk, false);
    // Windows takes 0..65535 over the whole desk, and rounds down
    check(click[0].mi.dwFlags == (MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK) && click[0].mi.dx * 3840LL / 65536 == 1820 &&
              click[0].mi.dy * 1080LL / 65536 == 50 && flags(click) == left && flags(mouseInputs({ 0, 0 }, Press::Right, desk, false)) == right &&
              flags(mouseInputs({ 0, 0 }, Press::Click, desk, true)) == right &&
              flags(mouseInputs({ 0, 0 }, Press::Double, desk, false)) == F{ left[0], left[1], left[0], left[1] } && scroll.size() == 6 &&
              flags(scroll) == F(5, MOUSEEVENTF_WHEEL) && static_cast<int>(scroll[1].mi.mouseData) == -WHEEL_DELTA,
          "the input: the very pixel, over the whole desk; click, double, right, swapped buttons, five notches");
}

// The real screen, into memory and gone again.
void theRealPicture() {
    const Shot shot = screenshot({});
    DWORD bytes = 0;
    std::vector<BYTE> jpeg;
    if (!shot.jpeg.empty() && CryptStringToBinaryA(shot.jpeg.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &bytes, nullptr, nullptr)) {
        jpeg.resize(bytes);
        CryptStringToBinaryA(shot.jpeg.c_str(), 0, CRYPT_STRING_BASE64, jpeg.data(), &bytes, nullptr, nullptr);
    }
    UINT wide = 0, high = 0;
    bool colours = false;
    if (!jpeg.empty()) {
        const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        winrt::com_ptr<IWICStream> stream;
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        winrt::check_hresult(wic->CreateStream(stream.put()));
        winrt::check_hresult(stream->InitializeFromMemory(jpeg.data(), bytes));
        winrt::check_hresult(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()));
        winrt::check_hresult(decoder->GetFrame(0, frame.put()));
        frame->GetSize(&wide, &high);
        std::vector<BYTE> pixels(size_t(wide) * high * 3);
        winrt::check_hresult(frame->CopyPixels(nullptr, wide * 3, static_cast<UINT>(pixels.size()), pixels.data()));
        const auto [low, top] = std::minmax_element(pixels.begin(), pixels.end());
        colours = *top - *low > 32;
    }
    const SIZE fits = pictureSize(shot.desk.right - shot.desk.left, shot.desk.bottom - shot.desk.top);
    printf("     %u x %u, %zu KB\n", wide, high, jpeg.size() / 1024);
    check(shot.width == fits.cx && shot.height == fits.cy && wide == UINT(fits.cx) && high == UINT(fits.cy) && colours,
          "the real picture: of Claude's size, and not one colour");
}

void theEnd() {
    Rig r;
    r.server.next({ { 200, "{}", 5 } });
    r.a->ask(L"hello");
    r.asked(1);
    const double from = seconds();
    r.a.reset();
    const double took = seconds() - from;
    check(took < .5, "the end during a request takes " + std::to_string(static_cast<int>(took * 1000)) + " ms");
}

void theRing() {
    const ring::Picture p = ring::draw(40, 30, 1);
    const auto at = [&](int x, int y) { return p.pixels.empty() ? 1u : p.pixels[static_cast<size_t>(y) * p.width + x]; };
    check(p.width == 40 + 2 * p.edge && at(p.width / 2, p.height / 2) == 0 && at(p.edge - 6, p.height / 2) == 0xFFD97757 && at(0, 0) == 0,
          "the ring: Claude's orange 5 px round the box, nothing inside");
}

// ---- the ring as a picture: a small round button, a wide field and a frame of its coming, on light, dark and orange
int picture(const wchar_t* path) {
    constexpr int Wide = 1200, Row = 200;
    constexpr uint32_t grounds[] = { 0xF3F3F3, 0x1F1F1F, 0xD97757 }, things[] = { 0xD0D0D0, 0x4A4A4A, 0xF0B49E };
    std::vector<uint32_t> out(size_t(Wide) * Row * 3);
    const auto blend = [](uint32_t under, uint32_t over, float alpha) {   // `over` premultiplied
        const float a = (over >> 24) / 255.f * alpha;
        uint32_t mixed = 0xFF000000;
        for (const int at : { 0, 8, 16 })
            mixed |= static_cast<uint32_t>(std::min(255.f, ((over >> at) & 255) * alpha + ((under >> at) & 255) * (1 - a))) << at;
        return mixed;
    };
    for (int row = 0; row < 3; ++row) {
        std::fill_n(out.begin() + size_t(row) * Row * Wide, size_t(Row) * Wide, 0xFF000000 | grounds[row]);
        struct Cell { int middle, wide, high; float grown, alpha; };
        for (const Cell& c : { Cell{ 130, 56, 56, 1, 1 }, Cell{ 560, 600, 72, 1, 1 }, Cell{ 1050, 120, 56, 1.15f, .5f } }) {
            const int top = row * Row + Row / 2;
            for (int y = -c.high / 2; y < c.high / 2; ++y)   // what is ringed
                std::fill_n(out.begin() + size_t(top + y) * Wide + c.middle - c.wide / 2, c.wide, 0xFF000000 | things[row]);
            const ring::Picture p = ring::draw(static_cast<int>(c.wide * c.grown), static_cast<int>(c.high * c.grown), 2);
            for (int y = 0; y < p.height; ++y)
                for (int x = 0; x < p.width; ++x) {
                    const int px = c.middle - p.width / 2 + x, py = top - p.height / 2 + y;
                    if (px < 0 || py < 0 || px >= Wide || py >= Row * 3) continue;
                    uint32_t& to = out[size_t(py) * Wide + px];
                    to = blend(to, p.pixels[size_t(y) * p.width + x], c.alpha);
                }
        }
    }
    try {
        const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        winrt::com_ptr<IWICStream> stream;
        winrt::com_ptr<IWICBitmapEncoder> encoder;
        winrt::com_ptr<IWICBitmapFrameEncode> frame;
        winrt::com_ptr<IWICBitmap> bitmap;
        winrt::check_hresult(wic->CreateStream(stream.put()));
        winrt::check_hresult(stream->InitializeFromFilename(path, GENERIC_WRITE));
        winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        winrt::check_hresult(frame->Initialize(nullptr));
        winrt::check_hresult(wic->CreateBitmapFromMemory(Wide, Row * 3, GUID_WICPixelFormat32bppBGRA, Wide * 4,
                                                         static_cast<UINT>(out.size() * 4), reinterpret_cast<BYTE*>(out.data()), bitmap.put()));
        winrt::check_hresult(frame->WriteSource(bitmap.get(), nullptr));
        winrt::check_hresult(frame->Commit());
        winrt::check_hresult(encoder->Commit());
    } catch (const winrt::hresult_error&) {
        return printf("the picture could not be written\n"), 1;
    }
    return 0;
}

void bounded() {   // this run and everything it starts: 500 MB, 90 s, and nothing outlives it
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limit.JobMemoryLimit = 500u << 20;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    if (!AssignProcessToJobObject(job, GetCurrentProcess())) check(false, "the run is bounded");
    std::thread([] {
        Sleep(90000);
        puts("FAIL the run took too long");
        fflush(stdout);
        ExitProcess(1);
    }).detach();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment();
    if (argc > 2 && std::wstring(argv[1]) == L"ring") return picture(argv[2]);
    bounded();
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SetEnvironmentVariableW(L"ISLAND_CLAUDE_KEY", nullptr);   // whatever this PC has, the test never sees it
    SetEnvironmentVariableW(L"ANTHROPIC_API_KEY", L"sk-ant-never");

    // the calls must exist here for them to be put aside, with whatever part is linked
    static const void* volatile calls[] = { reinterpret_cast<void*>(&SendInput), reinterpret_cast<void*>(&RegGetValueW),
        reinterpret_cast<void*>(&WinHttpConnect) };
    realConnect = reinterpret_cast<decltype(realConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));
    if (!calls[0] || !realConnect || !redirect("SendInput", reinterpret_cast<void*>(sendInput)) ||
        !redirect("RegGetValueW", reinterpret_cast<void*>(registryGet))) {   // without them a real click or key would be next
        check(false, "Windows' calls are put aside");
        return 1;
    }
    const AssistantSetup real;
    check(real.api == L"https://api.anthropic.com" && real.timeout == 60 && real.reading == 60 && real.glide == .3 && real.between == .15 &&
              real.again == .7,
          "as they stand: Anthropic over HTTPS, and the briefs' waits");
    theRealList();
    theRequest();
    theSteps();
    theOk();
    never();
    theirsAndFree();
    keysAndTerminals();
    addresses();
    stops();
    elsewhere();
    newWords();
    theLastLook();
    secrets();
    opening();
    theRouter();
    theBox();
    showing();
    theAnswers();
    theMouse();
    theRealPicture();
    theEnd();
    theRing();
    check(strayHosts == 0 && sentToWindows == 0, "no input was given to Windows, no other host asked");
    printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures != 0;
}
