#include "update.h"
#include "post.h"   // Reply, and the reading of an answer that cannot be trusted
#include <bcrypt.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <thread>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

namespace json = winrt::Windows::Data::Json;
constexpr size_t MostAnswer = 256 * 1024, MostProgram = 32 << 20;

// ---------------------------------------------------------------- requests

// What WinHTTP's callbacks touch. They may still come when nobody waits any more, so it goes with the handle.
struct Exchange {
    const HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD read = 0;
    bool failed = false;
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

// One GET, the whole of it within `within` seconds, given up once `quit` is set. status 0: no whole answer. A body longer
// than `most` is none at all. follow: redirects, which Windows by its own rule never takes from https to http.
Reply get(const std::wstring& url, const wchar_t* headers, bool follow, size_t most, double within, HANDLE quit) {
    Reply out;
    URL_COMPONENTS u{ sizeof u };
    u.dwHostNameLength = u.dwUrlPathLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return out;
    const HINTERNET session = WinHttpOpen(L"DynamicIslandForWindows/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                          WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session) return out;
    WinHttpSetStatusCallback(session, answered, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!follow) WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    const HINTERNET connect = WinHttpConnect(session, std::wstring(u.lpszHostName, u.dwHostNameLength).c_str(), u.nPort, 0);
    const HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", u.lpszUrlPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                                      : nullptr;
    const auto x = std::make_shared<Exchange>();
    auto* const held = new std::shared_ptr<Exchange>(x);
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(held);
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context)) {
        delete held;
    } else {
        const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(within * 1000);
        const auto done = [&] {   // waits for the callback; false: it failed, took too long, or nobody wants it any more
            const HANDLE waits[] = { quit, x->done };   // quit first: it counts also while the data pours in
            const ULONGLONG at = GetTickCount64();
            return WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(deadline - std::min(at, deadline))) == WAIT_OBJECT_0 + 1 && !x->failed;
        };
        DWORD status = 0, size = sizeof status;
        if (WinHttpSendRequest(request, headers, static_cast<DWORD>(-1), nullptr, 0, 0, 0) && done() && WinHttpReceiveResponse(request, nullptr) &&
            done() &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                WINHTTP_NO_HEADER_INDEX))
            while (WinHttpReadData(request, x->buffer, sizeof x->buffer, nullptr) && done()) {
                if (x->read && out.body.size() + x->read <= most) {
                    out.body.append(x->buffer, x->read);
                    continue;
                }
                out.status = status;
                if (x->read) out.body.clear();
                break;
            }
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return out;
}

// ---------------------------------------------------------------- the answer

// a string as it was sent, untrimmed; anything else is empty
std::wstring exact(const json::IJsonValue& v) {
    return v && v.ValueType() == json::JsonValueType::String ? std::wstring(v.GetString()) : std::wstring();
}

// "1.2.3": three numbers of one to four digits with dots, and nothing else
bool numbers(std::wstring_view s, std::array<int, 3>& out) {
    for (int i = 0; i < 3; ++i) {
        size_t n = 0;
        for (out[i] = 0; n < s.size() && n < 5 && s[n] >= L'0' && s[n] <= L'9'; ++n) out[i] = out[i] * 10 + (s[n] - L'0');
        if (!n || n > 4 || (i < 2 && (n == s.size() || s[n] != L'.'))) return false;
        s.remove_prefix(i < 2 ? n + 1 : n);
    }
    return s.empty();
}

// a digest as GitHub writes one
bool isDigest(const std::wstring& s) {
    return s.size() == 71 && s.starts_with(L"sha256:") && s.find_first_not_of(L"0123456789abcdefABCDEF", 7) == std::wstring::npos;
}
std::wstring digestOf(const std::string& bytes) {
    BYTE hash[32]{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()), hash,
               sizeof hash);
    std::wstring out = L"sha256:";
    for (const BYTE b : hash) out += L"0123456789abcdef"[b >> 4], out += L"0123456789abcdef"[b & 15];
    return out;
}

// ---------------------------------------------------------------- the disk

// <name>-new.exe and <name>-old.exe lie in the same folder, whatever the program is called
std::filesystem::path beside(const std::filesystem::path& self, const wchar_t* end) { return self.parent_path() / (self.stem().wstring() + end); }

// The new one takes this one's place. Windows lets a running program be renamed, and at every moment, also when the PC
// is switched off in between, a whole island lies there under one of the three names. NotAllowed: the folder may not be
// written to, and nothing was changed.
Updating place(const std::filesystem::path& self, const std::string& program) {
    const std::filesystem::path fresh = beside(self, L"-new.exe"), old = beside(self, L"-old.exe");
    const HANDLE file = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED ? Updating::NotAllowed : Updating::Failed;
    DWORD written = 0;
    bool done = WriteFile(file, program.data(), static_cast<DWORD>(program.size()), &written, nullptr) && written == program.size() &&
                FlushFileBuffers(file);
    CloseHandle(file);
    const auto move = [](const std::filesystem::path& from, const std::filesystem::path& to) {
        return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    };
    done = done && move(self, old);
    if (done && !(done = move(fresh, self))) move(old, self);   // back to its name
    if (!done) DeleteFileW(fresh.c_str());
    return done ? Updating::Ready : Updating::Failed;
}

// The folder is one that only an administrator may write to: this program is started there once more, as one, with
// nothing but --update, and its exit code says what became of it. Windows' question holds ShellExecuteEx until it is
// answered, so all of that has a thread of its own: quitting does not wait for it.
Updating askAdministrator(const std::filesystem::path& self, HWND window, HANDLE quit) {
    struct Waited {
        const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        Updating end = Updating::Failed;
        ~Waited() { CloseHandle(done); }
    };
    const auto waited = std::make_shared<Waited>();
    std::thread([waited, self, window] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW e{ sizeof e };
        e.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        e.hwnd = window;
        e.lpVerb = L"runas";
        e.lpFile = self.c_str();
        e.lpParameters = L"--update";
        e.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&e) && e.hProcess) {
            DWORD code = 0;
            WaitForSingleObject(e.hProcess, INFINITE);
            GetExitCodeProcess(e.hProcess, &code);
            CloseHandle(e.hProcess);
            for (const Updating one : { Updating::UpToDate, Updating::Offline, Updating::Ready })
                if (code == static_cast<DWORD>(one)) waited->end = one;
        } else if (GetLastError() == ERROR_CANCELLED) {
            waited->end = Updating::NotAllowed;
        }
        if (SUCCEEDED(com)) CoUninitialize();
        SetEvent(waited->done);
    }).detach();
    const HANDLE waits[] = { quit, waited->done };
    return WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1 ? waited->end : Updating::Failed;
}

// The question, the file and its place. `getting` is told the version that is on its way. mayAsk: for an administrator,
// which the one that was started as one never does.
Updating bring(const UpdateSetup& setup, HANDLE quit, bool mayAsk, const std::function<void(const std::wstring&)>& getting) try {
    const Reply reply = get(setup.latest, L"Accept: application/vnd.github+json\r\n", false, MostAnswer, 10, quit);
    if (reply.status == 404) return Updating::UpToDate;   // none published yet
    if (reply.status != 200) return Updating::Offline;
    const auto release = parsed(reply.body);
    const std::wstring tag = exact(member(release, L"tag_name"));
    std::array<int, 3> theirs, ours;
    if (!tag.starts_with(L'v') || !numbers(std::wstring_view(tag).substr(1), theirs) || !numbers(setup.version, ours)) return Updating::Failed;
    if (theirs <= ours) return Updating::UpToDate;
    // of the file named island.exe: how long it is and what it must hash to. Without both, nothing is fetched.
    double size = 0;
    std::wstring digest;
    const auto assets = member(release, L"assets");
    if (assets && assets.ValueType() == json::JsonValueType::Array)
        for (const auto& asset : assets.GetArray()) {
            if (exact(member(asset, L"name")) != L"island.exe") continue;
            const auto n = member(asset, L"size");
            if (n && n.ValueType() == json::JsonValueType::Number) size = n.GetNumber();
            digest = exact(member(asset, L"digest"));
        }
    if (!(size >= 1 && size <= MostProgram) || !isDigest(digest)) return Updating::Failed;
    getting(tag.substr(1));
    // the address is put together here, never taken from the answer
    const Reply file = get(setup.downloads + tag + L"/island.exe", WINHTTP_NO_ADDITIONAL_HEADERS, true, static_cast<size_t>(size), 120, quit);
    if (file.status != 200) return Updating::Offline;
    // until all of this holds, nothing of it is on the disk
    if (file.body.size() != size || !file.body.starts_with("MZ") || _wcsicmp(digestOf(file.body).c_str(), digest.c_str())) return Updating::Failed;
    const std::filesystem::path self = setup.self.empty() ? ownFile() : setup.self;
    const Updating end = place(self, file.body);
    if (end != Updating::NotAllowed) return end;
    return mayAsk ? askAdministrator(self, setup.window, quit) : Updating::Failed;
} catch (...) {   // out of memory, or Windows' own: the island goes on
    return Updating::Failed;
}

}  // namespace

std::filesystem::path ownFile() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

void startAgain(const std::filesystem::path& self) {
    const auto start = [](const std::filesystem::path& program, const wchar_t* arguments) {
        std::wstring line = L"\"" + program.wstring() + L"\"" + arguments;
        STARTUPINFOW s{ sizeof s };
        PROCESS_INFORMATION p{};
        if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) return false;
        CloseHandle(p.hThread), CloseHandle(p.hProcess);
        return true;
    };
    if (!start(self, L" --after-update")) start(beside(self, L"-old.exe"), L"");
}

struct Update::Impl {
    const std::function<void()> news;
    const UpdateSetup setup;
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    mutable std::mutex mutex;   // over `now`
    Now now;
    std::thread worker;

    Impl(std::function<void()> told, UpdateSetup from) : news(std::move(told)), setup(std::move(from)) {}
    ~Impl() { CloseHandle(quit); }
    void say(Updating state, const std::wstring& version = {}) {
        {
            const std::lock_guard lock(mutex);
            now.state = state;
            if (!version.empty()) now.version = version;
        }
        news();
    }
};

Update::Update(std::function<void()> news, UpdateSetup setup) : d(std::make_unique<Impl>(std::move(news), std::move(setup))) {}

Update::~Update() {
    SetEvent(d->quit);
    if (d->worker.joinable()) d->worker.join();
}

void Update::start() {
    {
        const std::lock_guard lock(d->mutex);
        if (d->now.state == Updating::Checking || d->now.state == Updating::Getting || d->now.state == Updating::Ready) return;
        d->now = { Updating::Checking, {} };
    }
    if (d->worker.joinable()) d->worker.join();   // the last one has said how it ended
    d->worker = std::thread([&i = *d] {
        i.news();
        i.say(bring(i.setup, i.quit, true, [&i](const std::wstring& version) { i.say(Updating::Getting, version); }));
    });
}

Update::Now Update::now() const {
    const std::lock_guard lock(d->mutex);
    return d->now;
}

// Takes nothing from whoever started it, so that nobody can slip an administrator a file: the addresses, the version
// and the path are this program's own.
int updateMain() {
    const HANDLE never = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return static_cast<int>(bring(UpdateSetup{}, never, false, [](const std::wstring&) {}));
}
