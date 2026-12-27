// How a notification is heard of, measured on Windows 11 26300: the listener's own event is refused to a program without
// a package (0x80070490), and the notification database is written without its folder ever saying so. What Windows does
// say, some 30 ms after a notification is added and not at rest, is a change of two of its state names. The calls are
// ntdll's and documented nowhere: should they go, nothing is heard, and nothing else breaks.
#include "whatsapp.h"
#include <windows.h>
#include <appmodel.h>
#include <combaseapi.h>
#include <shellapi.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <filesystem>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace {

using namespace winrt::Windows::UI::Notifications;
using namespace winrt::Windows::UI::Notifications::Management;

// WNF_SHEL_NOTIFICATIONS, and one of the shell's with no published name that changes at the same moment
constexpr ULONG64 kStates[] = { 0x0D83063EA3BC1035, 0x0D83063EA3B8D035 };

using Heard = LONG(NTAPI*)(ULONG64, ULONG, void*, void* event, const void*, ULONG);
using Subscribe = LONG(NTAPI*)(void** subscription, ULONG64 state, ULONG stamp, Heard, void* event, const void*, ULONG, ULONG);
using Unsubscribe = LONG(NTAPI*)(void* subscription);

LONG NTAPI heard(ULONG64, ULONG, void*, void* event, const void*, ULONG) {
    SetEvent(event);
    return 0;
}

using Ids = std::set<std::pair<uint32_t, long long>>;   // of a notification: its number and when it was made

// A name as the island shows it: one line without the invisible marks of a direction (U+200D joins an emoji and stays), at
// most 100 units and no half of a pair. Nothing but blanks is no name.
std::wstring plain(std::wstring_view heading) {
    std::wstring name;
    for (const wchar_t c : heading)
        if (c != 0x200E && c != 0x200F && (c < 0x202A || c > 0x202E) && (c < 0x2066 || c > 0x2069))
            name += c < 0x20 || c == 0x85 || c == 0x2028 || c == 0x2029 ? L' ' : c;
    if (name.size() > 100) name.resize(IS_HIGH_SURROGATE(name[99]) ? 99 : 100);
    if (name.find_first_not_of(L' ') == std::wstring::npos) name.clear();
    return name;
}

// Who wrote: the first text of the toast's generic binding. That element and no other is read.
std::wstring sender(const UserNotification& n) {
    try {
        if (const auto binding = n.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric()))
            if (const auto texts = binding.GetTextElements(); texts.Size()) return plain(texts.GetAt(0).Text());
    } catch (const winrt::hresult_error&) {}
    return {};
}

// The app's notifications that lie in the notification centre. Of each, only which program it is from, its number and
// when it was made are read, and into `who` the sender of the newest that is not in `seen`. Nothing: Windows did not answer.
std::optional<Ids> listed(const UserNotificationListener& listener, const std::wstring& app, const std::optional<Ids>& seen, std::wstring& who) {
    std::optional<Ids> found;
    try {
        const auto asking = listener.GetNotificationsAsync(NotificationKinds::Toast);
        if (asking.wait_for(std::chrono::seconds(5)) == winrt::Windows::Foundation::AsyncStatus::Completed) {
            Ids all;
            UserNotification newest{ nullptr };
            uint32_t last = 0;   // by the number, which rises: toasts made in one go have the very same time
            for (const auto& n : asking.GetResults())
                try {
                    if (const auto from = n.AppInfo(); from && std::wstring_view(from.AppUserModelId()).starts_with(app)) {
                        const std::pair one{ n.Id(), static_cast<long long>(n.CreationTime().time_since_epoch().count()) };
                        all.insert(one);
                        if (seen && !seen->contains(one) && one.first > last) newest = n, last = one.first;
                    }
                } catch (const winrt::hresult_error&) {}   // one of a program that is gone
            if (newest) who = sender(newest);
            found = std::move(all);
        } else asking.Cancel();
    } catch (const winrt::hresult_error&) {}
    // Windows' answer holds every program's notifications whole, and the heap would keep their room: 1.8 MB against 1.0
    // added after 30 of them
    HEAP_OPTIMIZE_RESOURCES_INFORMATION trim{ HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0 };
    HeapSetInformation(nullptr, HeapOptimizeResources, &trim, sizeof trim);
    return found;
}

}  // namespace

struct WhatsApp::Impl {
    const std::function<void()> changed;
    const std::wstring app;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE added = CreateEventW(nullptr, FALSE, FALSE, nullptr);   // Windows: something about notifications
    const HANDLE opened = CreateEventW(nullptr, FALSE, FALSE, nullptr);  // open(): there is nothing left to watch for
    mutable std::mutex mutex;                                            // over news
    News news;
    std::thread worker;

    Impl(std::function<void()> c, std::wstring a) : changed(std::move(c)), app(std::move(a)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(opened);
        CloseHandle(added);
        CloseHandle(stop);
    }

    void run() {
        CO_MTA_USAGE_COOKIE mta{};
        CoIncrementMTAUsage(&mta);   // never given back, as in spotify.cpp
        try { listen(); } catch (const winrt::hresult_error&) {}   // no listener to be had: silent
    }

    bool unread() const {
        std::lock_guard lock(mutex);
        return news.unread;
    }

    // whether a window is the app's: its program carries the package's name
    bool theApps(HWND window) const {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        const HANDLE program = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!program) return false;
        wchar_t family[256];
        UINT32 length = 256;
        const bool is = GetPackageFamilyName(program, &length, family) == ERROR_SUCCESS && std::wstring_view(family).starts_with(app);
        CloseHandle(program);
        return is;
    }

    // the owner has been to the app
    void read() {
        {
            std::lock_guard lock(mutex);
            if (!news.unread) return;
            news.unread = false, news.who.clear();
        }
        changed();
    }

    static inline thread_local Impl* mine = nullptr;   // for the watch, which carries nothing of ours
    static void CALLBACK came(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD) {
        if (mine->theApps(window)) mine->read();
    }

    void listen() {
        const auto listener = UserNotificationListener::Current();
        if (listener.GetAccessStatus() != UserNotificationListenerAccessStatus::Allowed) return;   // to ask would prompt
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto subscribe = reinterpret_cast<Subscribe>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlSubscribeWnfStateChangeNotification")));
        const auto unsubscribe = reinterpret_cast<Unsubscribe>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlUnsubscribeWnfNotificationWaitForCompletion")));
        if (!subscribe || !unsubscribe) return;
        std::wstring none;   // nothing is read at the start
        auto seen = listed(listener, app, {}, none);   // what lies there at the start is no news
        void* subscriptions[std::size(kStates)]{};
        // from stamp 0, so it speaks at once: what came since the look above is heard too
        for (size_t i = 0; i < std::size(kStates); ++i) subscribe(&subscriptions[i], kStates[i], 0, heard, added, nullptr, 0, 0);

        mine = this;
        HWINEVENTHOOK watch = nullptr;   // on the foreground, only while something is unread: at rest nothing wakes
        ULONGLONG due = 0;               // when to ask; 0: nothing to ask
        for (;;) {
            const HANDLE waits[] = { stop, added, opened };
            const ULONGLONG t = GetTickCount64();
            const DWORD woke = MsgWaitForMultipleObjects(3, waits, FALSE, due ? static_cast<DWORD>(due > t ? due - t : 0) : INFINITE, QS_ALLINPUT);
            if (woke == WAIT_OBJECT_0) break;
            if (woke == WAIT_OBJECT_0 + 1 && !due) due = GetTickCount64() + 200;   // several in one go are asked for once
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);   // `came` is called in here
            if (due && GetTickCount64() >= due) {
                due = 0;
                std::wstring who;   // of this round alone: a name that is no news goes with it
                if (auto found = listed(listener, app, seen, who)) {
                    unsigned more = 0;
                    if (seen)
                        for (const auto& one : *found) more += !seen->contains(one);
                    seen = std::move(found);
                    if (more && !theApps(GetForegroundWindow())) {   // in front: the owner is reading it
                        {
                            std::lock_guard lock(mutex);
                            news.arrived += more, news.unread = true, news.who = std::move(who);
                        }
                        changed();
                    }
                }
            }
            if (!watch && unread()) {
                watch = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, came, 0, 0, WINEVENT_OUTOFCONTEXT);
                if (theApps(GetForegroundWindow())) read();   // it may have come between the look above and the watch
            }
            if (watch && !unread()) UnhookWinEvent(watch), watch = nullptr;
        }
        if (watch) UnhookWinEvent(watch);
        for (void* s : subscriptions)
            if (s) unsubscribe(s);   // returns once `heard` is over, so `added` can be closed
    }
};

WhatsApp::WhatsApp(std::function<void()> changed, std::wstring app) : d(std::make_unique<Impl>(std::move(changed), std::move(app))) {}
WhatsApp::~WhatsApp() = default;

WhatsApp::News WhatsApp::now() const {
    std::lock_guard lock(d->mutex);
    return d->news;
}

void WhatsApp::open() {
    {
        std::lock_guard lock(d->mutex);
        d->news.unread = false, d->news.who.clear();
    }
    SetEvent(d->opened);
    std::thread([app = d->app] {   // the disk and the shell may take their time
        // the package's own entry: its folder under Packages carries the whole family name
        wchar_t local[MAX_PATH]{};
        GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        std::error_code ec;
        std::wstring entry;
        for (std::filesystem::directory_iterator it(std::filesystem::path(local) / L"Packages", ec), end; entry.empty() && !ec && it != end; it.increment(ec))
            if (const std::wstring family = it->path().filename(); family.starts_with(app)) entry = L"shell:AppsFolder\\" + family + L"!App";
        if (entry.empty()) return;   // not installed
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW go{ sizeof go };
        go.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;   // the thread ends at once; no error box, ever
        go.lpFile = entry.c_str();
        go.nShow = SW_SHOWNORMAL;
        AllowSetForegroundWindow(ASFW_ANY);                   // the click was ours: pass that on to who answers
        ShellExecuteExW(&go);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}
