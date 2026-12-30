// How a notification is heard of, measured on Windows 11 26300: the listener's own event is refused to a program without
// a package (0x80070490), and the notification database is written without its folder ever saying so. What Windows does
// say, some 30 ms after a notification is added and not at rest, is a change of two of its state names. The calls are
// ntdll's and documented nowhere: should they go, nothing is heard, and nothing else breaks.
#include "whatsapp.h"
#include "shots.h"   // appEntry, shellOpen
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
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>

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

// A name or words as the island shows them: one line without the invisible marks of a direction (U+200D joins an emoji and
// stays), at most `most` units and no half of a pair. Nothing but blanks is none.
std::wstring plain(std::wstring_view text, size_t most) {
    std::wstring line;
    for (const wchar_t c : text)
        if (c != 0x200E && c != 0x200F && (c < 0x202A || c > 0x202E) && (c < 0x2066 || c > 0x2069))
            line += c < 0x20 || c == 0x85 || c == 0x2028 || c == 0x2029 ? L' ' : c;
    if (line.size() > most) line.resize(IS_HIGH_SURROGATE(line[most - 1]) ? most - 1 : most);
    if (line.find_first_not_of(L' ') == std::wstring::npos) line.clear();
    return line;
}

struct Said { std::wstring who, words; };

// Who wrote and what: the first and the second text of the toast's generic binding. Those and no other are read.
Said said(const UserNotification& n) {
    Said out;
    try {
        if (const auto binding = n.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric())) {
            const auto texts = binding.GetTextElements();
            if (texts.Size()) out.who = plain(texts.GetAt(0).Text(), 100);
            if (texts.Size() > 1) out.words = plain(texts.GetAt(1).Text(), 500);
        }
    } catch (const winrt::hresult_error&) {}
    return out;
}

// by a notification's number, which rises: toasts made in one go have the very same time
using Fresh = std::map<uint32_t, Said>;

// The app's notifications that lie in the notification centre. Of each, only which program it is from, its number and
// when it was made are read, and into `news` the sender and the words of each that is not in `seen`. Nothing: Windows
// did not answer.
std::optional<Ids> listed(const UserNotificationListener& listener, const std::wstring& app, const std::optional<Ids>& seen, Fresh& news) {
    std::optional<Ids> found;
    try {
        const auto asking = listener.GetNotificationsAsync(NotificationKinds::Toast);
        if (asking.wait_for(std::chrono::seconds(5)) == winrt::Windows::Foundation::AsyncStatus::Completed) {
            Ids all;
            for (const auto& n : asking.GetResults())
                try {
                    if (const auto from = n.AppInfo(); from && std::wstring_view(from.AppUserModelId()).starts_with(app)) {
                        const std::pair one{ n.Id(), static_cast<long long>(n.CreationTime().time_since_epoch().count()) };
                        all.insert(one);
                        if (seen && !seen->contains(one)) news[one.first] = said(n);
                    }
                } catch (const winrt::hresult_error&) {}   // one of a program that is gone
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
    mutable std::mutex mutex;                                            // over news and waiting
    News news;
    std::vector<Said> waiting;   // what has come while something waits, the oldest first, the last 20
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

    // Under the mutex. The heading of the newest one, and of that writer's the last three with words, oldest first, a line
    // each; no words where the newest has none.
    void stack() {
        news.who = waiting.back().who, news.words.clear();
        if (waiting.back().words.empty()) return;
        int bubbles = 0;
        for (auto one = waiting.rbegin(); one != waiting.rend() && bubbles < 3; ++one)
            if (one->who == news.who && !one->words.empty()) news.words = one->words + (bubbles++ ? L"\n" + news.words : L"");
    }

    // under the mutex: nothing waits any more, and what was said goes
    void forget() { news.unread = false, news.who.clear(), news.words.clear(), waiting.clear(); }

    // the owner has been to the app
    void read() {
        {
            std::lock_guard lock(mutex);
            if (!news.unread) return;
            forget();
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
        Fresh none;          // nothing is read at the start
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
                Fresh fresh;   // of this round alone: a name and words that are no news go with it
                if (auto found = listed(listener, app, seen, fresh)) {
                    unsigned more = 0;
                    if (seen)
                        for (const auto& one : *found) more += !seen->contains(one);
                    seen = std::move(found);
                    if (more && !theApps(GetForegroundWindow())) {   // in front: the owner is reading it
                        {
                            std::lock_guard lock(mutex);
                            news.arrived += more, news.unread = true;
                            for (auto& [number, one] : fresh) waiting.push_back(std::move(one));
                            if (waiting.size() > 20) waiting.erase(waiting.begin(), waiting.end() - 20);
                            stack();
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
        d->forget();
    }
    SetEvent(d->opened);
    std::thread([app = d->app] {   // the disk may take its time
        if (std::wstring entry = appEntry(app, L"App"); !entry.empty()) shellOpen(std::move(entry));   // empty: not installed
    }).detach();
}
