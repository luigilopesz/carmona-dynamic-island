// Dictation, as tests: the talk key's rules with made-up events, then the whole part with everything around it made up:
// the hook (a window of the test's in its place), the microphone, Groq (a small server on 127.0.0.1), the key press that
// pastes and the key in the registry. That part runs in a second program on a window station of its own, so that its
// clipboard is not the owner's. No key is pressed, no microphone started, nothing sent off this PC. One line per check,
// exit code 1 on any failure.
#include "../src/dictation.h"
#include "../src/keys.h"
#include <winsock2.h>
#include <windows.h>
#include <unknwn.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

namespace json = winrt::Windows::Data::Json;
using Keys = std::vector<int>;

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
void pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}
template <class F> bool until(F&& true_, double most = 3) {
    for (const double end = seconds() + most; !true_(); Sleep(2), pump())
        if (seconds() > end) return false;
    return true;
}
void pause(double s) { until([] { return false; }, s); }

// ====================================================================== the talk key's rules

struct Hand {   // the rules, with Windows' idea of what is held: a swallowed key is not in it
    TalkKey k;
    std::set<int> down;
    double at = 100;
    bool swallowed = false;
    explicit Hand(Keys keys) {
        k.keys = std::move(keys);
        k.held = [this](int vk) { return down.count(vk) > 0; };
    }
    TalkKey::Do press(int vk, double after = .05) {
        const auto r = k.key(vk, true, at += after, swallowed);
        if (!swallowed) down.insert(vk);
        return r;
    }
    TalkKey::Do lift(int vk, double after = .05) {
        const auto r = k.key(vk, false, at += after, swallowed);
        if (!swallowed) down.erase(vk);
        return r;
    }
    TalkKey::Do wait(double s) { return k.tick(at += s); }
};

void holdAndTap() {
    using K = TalkKey;
    {
        Hand h({});
        check(h.press(VK_RCONTROL) == K::Nothing && !h.swallowed && h.lift(VK_RCONTROL, 1) == K::Nothing, "no talk key: nothing");
    }
    {
        Hand h({ VK_RCONTROL });
        check(h.press(VK_RCONTROL) == K::Begin && !h.swallowed && h.k.listening(), "hold: listening at once, the modifier let through");
        check(h.press(VK_RCONTROL, .5) == K::Nothing && h.lift(VK_RCONTROL, .5) == K::Send && !h.k.listening(),
              "  repeats are nothing, letting go sends");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL);
        check(h.lift(VK_RCONTROL, .1) == K::Drop && !h.k.listening(), "a single short tap sends nothing");
        h.press(VK_RCONTROL, .2);
        check(h.lift(VK_RCONTROL, .1) == K::Nothing && h.k.listening(), "two short taps: it goes on, hands-free");
        check(h.press('C', 1) == K::Nothing && !h.swallowed && h.lift('C') == K::Nothing && h.k.listening(), "  where another key is just typing");
        check(h.press(VK_RCONTROL, 5) == K::Send, "  until the next press");
        check(h.lift(VK_RCONTROL, .1) == K::Nothing && !h.k.listening(), "  whose release is nothing");
        h.press(VK_RCONTROL, .1);
        check(h.lift(VK_RCONTROL, .1) == K::Drop, "  nor half of another double tap");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL), h.lift(VK_RCONTROL, .1), h.press(VK_RCONTROL, .6);
        check(h.lift(VK_RCONTROL, .1) == K::Drop, "two taps more than 0.7 s apart are two single ones");
        h.press('C', .05), h.lift('C'), h.press(VK_RCONTROL, .05);
        check(h.lift(VK_RCONTROL, .1) == K::Drop, "and so are two with another key between");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL), h.lift(VK_RCONTROL, .1), h.press(VK_RCONTROL, .1), h.lift(VK_RCONTROL, .1);
        check(h.k.finish() == K::Send && !h.k.listening() && h.k.finish() == K::Nothing, "a click on the wave ends hands-free");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL);
        check(h.press(VK_ESCAPE, .5) == K::Drop && h.swallowed, "Esc drops it, and goes no further");
        check(h.lift(VK_ESCAPE) == K::Nothing && h.swallowed && h.lift(VK_RCONTROL) == K::Nothing, "  nor does its release; nothing is sent");
        check(h.press(VK_ESCAPE) == K::Nothing && !h.swallowed && h.lift(VK_ESCAPE) == K::Nothing && !h.swallowed, "  otherwise Esc is Windows'");
        h.press(VK_RCONTROL), h.lift(VK_RCONTROL, .1), h.press(VK_RCONTROL, .1), h.lift(VK_RCONTROL, .1);
        check(h.press(VK_ESCAPE, 1) == K::Drop && h.swallowed, "  hands-free too");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL);
        check(h.press('C', .1) == K::Drop && !h.swallowed && h.lift('C') == K::Nothing && h.lift(VK_RCONTROL) == K::Nothing,
              "Right Ctrl + C was a shortcut: dropped, the C let through");
        h.press(VK_LSHIFT, 1);
        check(h.press(VK_RCONTROL) == K::Nothing, "with Shift held already nothing begins");
    }
    {
        Hand h({ VK_LCONTROL, VK_LWIN });
        check(h.press(VK_LCONTROL) == K::Nothing && h.press(VK_LWIN) == K::Begin && !h.swallowed, "Ctrl + Win: begins when both are held");
        check(h.lift(VK_LCONTROL, .5) == K::Send && h.lift(VK_LWIN) == K::Nothing, "  the first one let go sends");
        check(h.press(VK_LWIN, 1) == K::Nothing && h.press(VK_LCONTROL) == K::Begin, "  in either order");
        check(h.press(VK_LSHIFT, .1) == K::Drop && !h.swallowed, "  a third key meant a shortcut");
    }
    {
        Hand h({ VK_F8 });
        check(h.press(VK_F8) == K::Begin && h.swallowed, "F8: swallowed");
        check(h.press(VK_F8, .5) == K::Nothing && h.swallowed, "  its repeats too");
        check(h.press('A') == K::Nothing && !h.swallowed && h.k.listening(), "  other keys type as ever");
        check(h.lift(VK_F8, .5) == K::Send && h.swallowed, "  and its release, which sends");
        h.lift('A'), h.press(VK_LCONTROL, 1);
        check(h.press(VK_F8) == K::Nothing && !h.swallowed && h.lift(VK_F8) == K::Nothing && !h.swallowed, "  Ctrl + F8 is another key");
    }
    {
        Hand h({ VK_LCONTROL, VK_F9 });
        check(h.press(VK_F9) == K::Nothing && !h.swallowed && h.lift(VK_F9) == K::Nothing && !h.swallowed, "Ctrl + F9: F9 alone is Windows'");
        h.press(VK_LCONTROL);
        check(h.press(VK_F9) == K::Begin && h.swallowed, "  with Ctrl held it is swallowed");
        check(h.lift(VK_LCONTROL, .5) == K::Send && !h.swallowed, "  letting Ctrl go sends");
        check(h.press(VK_F9) == K::Nothing && h.swallowed && h.lift(VK_F9) == K::Nothing && h.swallowed, "  F9 stays swallowed until it is up");
        h.press(VK_F9, 1);
        check(h.press(VK_LCONTROL) == K::Nothing && h.press(VK_F9) == K::Nothing && !h.swallowed, "  F9 before Ctrl is not Ctrl + F9");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL);
        check(h.wait(.5) == K::Nothing, "while it is held it goes on");
        h.down.erase(VK_RCONTROL);   // locked, or a window of an administrator's: no release came
        check(h.wait(.5) == K::Send && !h.k.listening() && h.press(VK_RCONTROL, 1) == K::Begin, "a lost release ends it, and the key works again");
    }
    {
        Hand h({ VK_F8 });
        h.press(VK_F8);
        bool on = true;
        for (int i = 0; i < 8; ++i) h.press(VK_F8, .4), on &= h.wait(0) == K::Nothing;
        check(on, "a swallowed key is held while it repeats");
        check(h.wait(1.6) == K::Send && h.press(VK_F8, 1) == K::Begin, "  and lost once the repeats stop");
        h.press('A'), h.lift('A');
        check(h.wait(5) == K::Nothing, "  unless another key was pressed, which ends the repeating");
    }
    {
        Hand h({ VK_RCONTROL });
        h.press(VK_RCONTROL);
        check(h.wait(299) == K::Nothing && h.wait(1.1) == K::Send, "5 minutes are the most");
        h.lift(VK_RCONTROL), h.press(VK_RCONTROL, 1), h.lift(VK_RCONTROL, .1), h.press(VK_RCONTROL, .1), h.lift(VK_RCONTROL, .1);
        check(h.k.listening() && h.wait(301) == K::Send, "  hands-free too");
    }
}

void choosing() {
    using K = TalkKey;
    struct Picked { bool over; Keys keys; bool swallowed; };
    // press these, let the last one go first, then the rest
    const auto pick = [](const Keys& press) {
        Hand h({ VK_F8 });
        h.k.choose(true);
        bool swallowed = true, nothing = true;
        for (const int k : press) nothing &= h.press(k) == K::Nothing, swallowed &= h.swallowed;
        const bool over = h.lift(press.back()) == K::Chosen;
        swallowed &= h.swallowed;
        for (size_t i = 0; i + 1 < press.size(); ++i) nothing &= h.lift(press[i]) == K::Nothing, swallowed &= h.swallowed;
        return Picked{ over && nothing && !h.k.choosing && !h.k.listening(), h.k.keys, swallowed };
    };
    auto p = pick({ VK_RCONTROL });
    check(p.over && p.keys == Keys{ VK_RCONTROL } && p.swallowed, "choosing: Right Ctrl, swallowed down and up");
    p = pick({ VK_LCONTROL, VK_LWIN });
    check(p.over && p.keys == Keys{ VK_LCONTROL, VK_LWIN } && p.swallowed, "  those held together when the first comes up");
    p = pick({ VK_ESCAPE });
    check(p.over && p.keys == Keys{ VK_F8 } && p.swallowed, "  Esc: as it was");
    p = pick({ VK_DELETE });
    check(p.over && p.keys.empty() && p.swallowed, "  Delete alone: off");
    bool refused = true;
    for (const int k : { int('A'), int('7'), VK_OEM_PERIOD, VK_OEM_1, VK_NUMPAD3, VK_ADD, VK_SPACE, VK_RETURN, VK_TAB, VK_BACK, VK_LEFT, VK_DOWN }) {
        p = pick({ k });
        refused &= !p.over && p.keys == Keys{ VK_F8 } && p.swallowed;
        p = pick({ VK_LSHIFT, k });
        refused &= !p.over && p.keys == Keys{ VK_F8 };
    }
    check(refused, "  refused without Ctrl, Alt or Win, Shift or not: letters, digits, signs, space, Enter, Tab, Backspace, arrows");
    bool taken = true;
    for (const Keys& keys : { Keys{ VK_LCONTROL, 'A' }, Keys{ VK_LWIN, VK_SPACE }, Keys{ VK_LMENU, VK_LEFT }, Keys{ VK_RSHIFT },
                              Keys{ VK_CAPITAL }, Keys{ VK_PAUSE }, Keys{ VK_LCONTROL, VK_LSHIFT, VK_F9 } }) {
        p = pick(keys);
        taken &= p.over && p.keys == keys && p.swallowed;
    }
    check(taken, "  taken: with them, and every other key");
    check(!pick({ VK_LCONTROL, VK_LWIN, VK_LMENU, VK_LSHIFT }).over && !pick({ VK_F8, VK_F9 }).over, "  not four keys, nor two that are no modifiers");
    Hand h({ VK_RCONTROL });
    h.k.choose(true);
    h.press('A'), h.lift('A');
    check(h.k.choosing && h.press(VK_RCONTROL) == K::Nothing && !h.k.listening(), "  after a refusal it goes on waiting, and nothing begins");
    check(h.lift(VK_RCONTROL) == K::Chosen && h.press(VK_RCONTROL, 1) == K::Begin, "  then the chosen key works");
    check(TalkKey::fits({}) && TalkKey::fits({ VK_F8 }) && !TalkKey::fits({ 'A' }) && !TalkKey::fits({ VK_DELETE }) && !TalkKey::fits({ VK_ESCAPE }),
          "  and the same holds for keys out of a file");
}

void named() {
    check(keyWords({}) == L"Off" && keyWords({ VK_RCONTROL }) == L"Right Ctrl" && keyWords({ VK_LCONTROL, VK_LWIN }) == L"Ctrl + Win" &&
              keyWords({ VK_LWIN, VK_LCONTROL }) == L"Ctrl + Win" && keyWords({ VK_F8 }) == L"F8" && keyWords({ VK_F9, VK_LCONTROL }) == L"Ctrl + F9",
          "names: Off, Right Ctrl, Ctrl + Win, F8, Ctrl + F9");
    check(keyWords({ VK_LCONTROL }) == L"Left Ctrl" && keyWords({ VK_RMENU }) == L"Right Alt" && keyWords({ VK_CAPITAL }) == L"Caps Lock" &&
              keyWords({ VK_PAUSE }) == L"Pause" && keyWords({ VK_LMENU, 'A' }) == L"Alt + A",
          "names: Left Ctrl, Right Alt, Caps Lock, Pause, Alt + A");
}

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

// what Windows says is held
std::atomic<bool> asyncDown[256];
SHORT WINAPI keyState(int vk) { return asyncDown[vk & 255] ? static_cast<SHORT>(0x8000) : SHORT(0); }

// ---- the hook: a window on the part's hook thread takes its place, and no hook reaches the desktop
std::atomic<HWND> hookWindow;
std::atomic<int> hooks;
HOOKPROC hookProc;
constexpr UINT kKey = WM_APP + 7;
LRESULT CALLBACK hookStandIn(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    if (message != kKey) return DefWindowProcW(w, message, wp, lp);
    return hookProc(HC_ACTION, wp, lp);
}
HHOOK WINAPI setHook(int what, HOOKPROC proc, HINSTANCE, DWORD thread) {
    if (what != WH_KEYBOARD_LL || thread) return nullptr;
    hookProc = proc;
    const HWND w = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    SetWindowLongPtrW(w, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hookStandIn));
    ++hooks;
    hookWindow = w;
    return reinterpret_cast<HHOOK>(w);
}
BOOL WINAPI unhook(HHOOK made) {
    HWND w = reinterpret_cast<HWND>(made);
    hookWindow.compare_exchange_strong(w, nullptr);
    DestroyWindow(reinterpret_cast<HWND>(made));
    --hooks;
    return TRUE;
}
// a key as the hook has it; true: swallowed. What Windows says is held follows, as it does: not for a swallowed key
bool event(int vk, bool down, DWORD flags = 0) {
    if (!until([] { return hookWindow.load() != nullptr; }, 1)) return false;
    const KBDLLHOOKSTRUCT k{ static_cast<DWORD>(vk), 0, flags | (down ? 0u : LLKHF_UP), 0, 0 };
    DWORD_PTR swallowed = 0;
    SendMessageTimeoutW(hookWindow, kKey, down ? WM_KEYDOWN : WM_KEYUP, reinterpret_cast<LPARAM>(&k), SMTO_BLOCK, 1000, &swallowed);
    if (!swallowed) asyncDown[vk] = down;
    return swallowed != 0;
}

// ---- the clipboard, the test's own
using Formats = std::map<UINT, std::string>;
HWND messageWindow() { return CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr); }
bool openClipboard(HWND w) {
    for (int i = 0; i < 200; ++i, Sleep(5))
        if (OpenClipboard(w)) return true;
    return false;
}
void putClipboard(const Formats& formats) {
    const HWND w = messageWindow();
    if (openClipboard(w)) {
        EmptyClipboard();
        for (const auto& [format, bytes] : formats) {
            const HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
            memcpy(GlobalLock(g), bytes.data(), bytes.size());
            GlobalUnlock(g);
            SetClipboardData(format, g);
        }
        CloseClipboard();
    }
    DestroyWindow(w);   // what was set stays, and nobody has to answer for it
}
Formats getClipboard() {   // what the test puts: not what Windows makes of it
    Formats out;
    if (!openClipboard(nullptr)) return out;
    for (UINT f = 0; (f = EnumClipboardFormats(f)) != 0;) {
        if (f != CF_UNICODETEXT && f != CF_DIB && f < 0xC000) continue;
        if (const HANDLE h = GetClipboardData(f)) {
            out[f] = std::string(static_cast<const char*>(GlobalLock(h)), GlobalSize(h));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}
std::string utf16(const std::wstring& s) { return std::string(reinterpret_cast<const char*>(s.c_str()), (s.size() + 1) * sizeof(wchar_t)); }
std::wstring clipboardText() {
    const Formats f = getClipboard();
    const auto at = f.find(CF_UNICODETEXT);
    return at == f.end() ? L"" : std::wstring(reinterpret_cast<const wchar_t*>(at->second.data()));
}

// ---- the key press: noted, never sent
std::mutex sentMutex;                     // over the next four
std::vector<std::pair<int, bool>> sent;   // virtual key, down
std::vector<std::wstring> pasted;         // what was on the clipboard at each Ctrl + V
bool marked = true;                       // each time marked to be kept by nobody
std::function<void()> meddle;             // somebody else, right after the Ctrl + V
size_t pastes() {
    const std::lock_guard lock(sentMutex);
    return pasted.size();
}
std::wstring pastedAt(size_t i) {
    const std::lock_guard lock(sentMutex);
    return i < pasted.size() ? pasted[i] : L"(nothing)";
}
UINT WINAPI sendInput(UINT n, LPINPUT in, int) {
    const std::lock_guard lock(sentMutex);
    bool paste = false;
    for (UINT i = 0; i < n; ++i) {
        sent.emplace_back(in[i].ki.wVk, !(in[i].ki.dwFlags & KEYEVENTF_KEYUP));
        paste |= in[i].ki.wVk == 'V';
    }
    if (!paste) return n;
    pasted.push_back(clipboardText());
    const Formats f = getClipboard();
    const auto exclude = f.find(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"));
    marked &= exclude != f.end();
    for (const wchar_t* name : { L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard" }) {
        const auto at = f.find(RegisterClipboardFormatW(name));
        marked &= at != f.end() && at->second == std::string(4, '\0');
    }
    if (meddle) meddle();
    return n;
}

// ---- the key in the registry: a made-up one
std::mutex keyMutex;
std::wstring registryKey;   // empty: not there
void setKey(const std::wstring& key) {
    const std::lock_guard lock(keyMutex);
    registryKey = key;
}
LSTATUS WINAPI registryGet(HKEY root, LPCWSTR sub, LPCWSTR name, DWORD, LPDWORD, PVOID data, LPDWORD size) {
    const std::lock_guard lock(keyMutex);
    const DWORD bytes = static_cast<DWORD>((registryKey.size() + 1) * sizeof(wchar_t));
    if (root != HKEY_CURRENT_USER || !sub || !name || wcscmp(sub, L"Environment") || wcscmp(name, L"GROQ_API_KEY") || registryKey.empty() ||
        *size < bytes)
        return ERROR_FILE_NOT_FOUND;
    memcpy(data, registryKey.c_str(), bytes);
    *size = bytes;
    return ERROR_SUCCESS;
}

// ---- the microphone
constexpr HRESULT kNotTried = static_cast<HRESULT>(0x12345678);
struct Mic {
    std::mutex mutex;                        // over queued and ready
    std::deque<std::vector<short>> queued;   // 10 ms pieces the part has not taken yet
    HANDLE ready = nullptr;                  // the part's event
    std::atomic<HRESULT> find{ S_OK }, open{ S_OK }, real{ kNotTried };
    std::atomic<int> starts{ 0 }, stops{ 0 }, alive{ 0 };
    std::atomic<bool> useReal{ false };      // Windows' own capture takes the Initialize, and nothing else
    DWORD flags = 0;
    WAVEFORMATEX format{};
} mic;

struct Capture : winrt::implements<Capture, IAudioCaptureClient> {
    std::vector<short> out;
    Capture() { ++mic.alive; }
    ~Capture() { --mic.alive; }
    HRESULT __stdcall GetNextPacketSize(UINT32* n) noexcept final {
        const std::lock_guard lock(mic.mutex);
        *n = mic.queued.empty() ? 0 : static_cast<UINT32>(mic.queued.front().size());
        return S_OK;
    }
    HRESULT __stdcall GetBuffer(BYTE** data, UINT32* n, DWORD* flags, UINT64*, UINT64*) noexcept final {
        const std::lock_guard lock(mic.mutex);
        out = mic.queued.front();
        *data = reinterpret_cast<BYTE*>(out.data());
        *n = static_cast<UINT32>(out.size());
        *flags = 0;
        return S_OK;
    }
    HRESULT __stdcall ReleaseBuffer(UINT32) noexcept final {
        const std::lock_guard lock(mic.mutex);
        mic.queued.pop_front();
        return S_OK;
    }
};
struct Client : winrt::implements<Client, IAudioClient> {
    winrt::com_ptr<IAudioClient> real;
    Client() { ++mic.alive; }
    ~Client() { --mic.alive; }
    HRESULT __stdcall Initialize(AUDCLNT_SHAREMODE mode, DWORD flags, REFERENCE_TIME length, REFERENCE_TIME period, const WAVEFORMATEX* format,
                                 LPCGUID session) noexcept final {
        mic.flags = flags, mic.format = *format;
        if (mode != AUDCLNT_SHAREMODE_SHARED) return E_INVALIDARG;
        if (real) return mic.real = real->Initialize(mode, flags, length, period, format, session);
        return mic.open;
    }
    HRESULT __stdcall GetBufferSize(UINT32*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetStreamLatency(REFERENCE_TIME*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetCurrentPadding(UINT32*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall IsFormatSupported(AUDCLNT_SHAREMODE, const WAVEFORMATEX*, WAVEFORMATEX**) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetMixFormat(WAVEFORMATEX**) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetDevicePeriod(REFERENCE_TIME*, REFERENCE_TIME*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall Start() noexcept final { return ++mic.starts, S_OK; }
    HRESULT __stdcall Stop() noexcept final { return ++mic.stops, S_OK; }
    HRESULT __stdcall Reset() noexcept final { return S_OK; }
    HRESULT __stdcall SetEventHandle(HANDLE event) noexcept final {
        const std::lock_guard lock(mic.mutex);
        mic.ready = event;
        return S_OK;
    }
    HRESULT __stdcall GetService(REFIID iid, void** out) noexcept final { return winrt::make_self<Capture>()->QueryInterface(iid, out); }
};
decltype(&CoCreateInstance) realCreate;
struct Device : winrt::implements<Device, IMMDevice> {
    winrt::com_ptr<IMMDevice> real;
    Device() { ++mic.alive; }
    ~Device() { --mic.alive; }
    HRESULT __stdcall Activate(REFIID iid, DWORD context, PROPVARIANT* with, void** out) noexcept final {
        const auto client = winrt::make_self<Client>();
        if (real)
            if (const HRESULT no = real->Activate(iid, context, with, client->real.put_void()); FAILED(no)) return mic.real = no;
        return client->QueryInterface(iid, out);
    }
    HRESULT __stdcall OpenPropertyStore(DWORD, IPropertyStore**) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetId(LPWSTR*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetState(DWORD*) noexcept final { return E_NOTIMPL; }
};
struct Enumerator : winrt::implements<Enumerator, IMMDeviceEnumerator> {
    Enumerator() { ++mic.alive; }
    ~Enumerator() { --mic.alive; }
    HRESULT __stdcall GetDefaultAudioEndpoint(EDataFlow flow, ERole role, IMMDevice** out) noexcept final {
        if (flow != eCapture) return E_INVALIDARG;
        if (FAILED(mic.find)) return mic.find;
        const auto device = winrt::make_self<Device>();
        if (mic.useReal) {
            winrt::com_ptr<IMMDeviceEnumerator> all;
            HRESULT no = realCreate(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.put_void());
            if (SUCCEEDED(no)) no = all->GetDefaultAudioEndpoint(flow, role, device->real.put());
            if (FAILED(no)) return no;
        }
        return device->QueryInterface(__uuidof(IMMDevice), reinterpret_cast<void**>(out));
    }
    HRESULT __stdcall EnumAudioEndpoints(EDataFlow, DWORD, IMMDeviceCollection**) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall GetDevice(LPCWSTR, IMMDevice**) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall RegisterEndpointNotificationCallback(IMMNotificationClient*) noexcept final { return E_NOTIMPL; }
    HRESULT __stdcall UnregisterEndpointNotificationCallback(IMMNotificationClient*) noexcept final { return E_NOTIMPL; }
};
HRESULT WINAPI create(REFCLSID what, IUnknown* outer, DWORD context, REFIID iid, void** out) {
    if (what != __uuidof(MMDeviceEnumerator)) return realCreate(what, outer, context, iid, out);
    return winrt::make_self<Enumerator>()->QueryInterface(iid, out);
}
// the microphone hears this much of a tone, in 10 ms pieces as Windows gives them, and the part takes it all
bool say(double secs, double loud = .2) {
    if (!until([] { return mic.starts > mic.stops; }, 1)) return false;
    {
        const std::lock_guard lock(mic.mutex);
        for (int i = 0, t = 0; i < static_cast<int>(secs * 100 + .5); ++i) {
            std::vector<short> piece(160);
            for (short& s : piece) s = static_cast<short>(loud * 32767 * std::sin(2 * 3.14159265358979 * 440 * t++ / 16000));
            mic.queued.push_back(std::move(piece));
        }
        SetEvent(mic.ready);
    }
    return until([] { const std::lock_guard lock(mic.mutex); return mic.queued.empty(); }, 1);
}

// ---- no other host
std::atomic<int> strayHosts{ 0 }, connects{ 0 };
decltype(&WinHttpConnect) realConnect;
HINTERNET WINAPI connectStub(HINTERNET session, LPCWSTR host, INTERNET_PORT port, DWORD reserved) {
    if (wcscmp(host, L"127.0.0.1")) return ++strayHosts, nullptr;
    ++connects;
    return realConnect(session, host, port, reserved);
}

// ====================================================================== a made-up Groq

struct Request { std::string head, path, body; };
struct Answer {
    int status = 200;
    std::string body, headers;
    double wait = 0;
};
std::string said(const std::string& text) { return "{\"text\":\"" + text + "\"}"; }
std::string chat(const std::string& content, const char* finish = "stop") {
    return "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"" + content + "\"},\"finish_reason\":\"" + finish + "\"}]}";
}

struct Server {
    std::mutex mutex;                        // over the next five
    std::vector<Request> log;
    std::deque<Answer> hears, tidies;        // to give, one each; then the two below
    Answer heard{ 200, said("hello there") }, tidy{ 200, chat("Hello there.") };
    Answer known{ 200 };                     // to the question a pasted key is tried with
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
        Request r{ in.substr(0, end + 2), {}, in.substr(end + 4) };
        const size_t from = r.head.find(' ') + 1;
        r.path = r.head.substr(from, r.head.find(' ', from) - from);
        Answer a{ 404 };
        {
            const std::lock_guard lock(mutex);
            log.push_back(r);
            const bool words = r.path == "/openai/v1/audio/transcriptions";
            if (words || r.path == "/openai/v1/chat/completions") {
                auto& next = words ? hears : tidies;
                a = next.empty() ? (words ? heard : tidy) : next.front();
                if (!next.empty()) next.pop_front();
            } else if (r.path == "/openai/v1/models" || r.path == "/v1/models?limit=1") a = known;
        }
        if (a.wait > 0 && WaitForSingleObject(quit, static_cast<DWORD>(a.wait * 1000)) == WAIT_OBJECT_0) return;
        const std::string out = "HTTP/1.1 " + std::to_string(a.status) + " X\r\n" + a.headers + "Content-Length: " + std::to_string(a.body.size()) +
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
    void clear() {
        const std::lock_guard lock(mutex);
        log.clear();
    }
};
bool has(const std::string& in, const std::string& what) { return in.find(what) != std::string::npos; }

// ====================================================================== the part, with all of that around it

void fresh() {   // what one group left is not the next one's
    for (auto& k : asyncDown) k = false;
    setKey(L"gsk_made_up_1");
    mic.find = S_OK, mic.open = S_OK, mic.real = kNotTried, mic.useReal = false;
    {
        const std::lock_guard lock(mic.mutex);
        mic.queued.clear();
    }
    const std::lock_guard lock(sentMutex);
    sent.clear(), pasted.clear(), marked = true, meddle = nullptr;
}

struct Rig {
    Server server;
    std::atomic<int> changes{ 0 }, tapped{ 0 }, escaped{ 0 };
    std::mutex askedMutex;                 // over the next
    std::vector<std::wstring> asked;       // what the assistant was told
    std::unique_ptr<Dictation> d;
    size_t questions() {
        const std::lock_guard lock(askedMutex);
        return asked.size();
    }
    explicit Rig(const Keys& keys = { VK_RCONTROL }, const std::wstring& api = {}) {
        fresh();
        DictationSetup setup;
        setup.api = api.empty() ? L"http://127.0.0.1:" + std::to_wstring(server.port) : api;
        setup.timeout = .5, setup.polish = .5, setup.paste = .05;
        d = std::make_unique<Dictation>([this] { ++changes; }, setup, Dictation::Ears{
            [this](std::wstring w) { const std::lock_guard lock(askedMutex); asked.push_back(std::move(w)); },
            [this] { ++tapped; }, [this] { ++escaped; } });
        d->use(keys);
        if (!keys.empty()) until([] { return hooks == 1; }, 1);
    }
    ~Rig() {
        d.reset();
        until([] { return hooks == 0; }, 1);
    }
    bool is(Dictating s, double most = 3) {
        return until([&] { return d->now().state == s; }, most);
    }
    // the key held, `secs` of sound, held on for long enough to be no tap, let go
    void hold(double secs = .6, double loud = .2) {
        event(VK_RCONTROL, true);
        say(secs, loud);
        pause(.33);
        event(VK_RCONTROL, false);
    }
    // a hold whose text has landed, or that came to nothing
    void dictate() {
        hold();
        is(Dictating::No, 5);
    }
    // one more trouble comes, and it is this one
    bool troubled(Trouble what) {
        const unsigned before = d->now().troubles;
        hold();
        return until([&] { return d->now().troubles == before + 1; }, 5) && d->now().trouble == what && is(Dictating::No);
    }
};

void onlyWhenOn() {
    fresh();
    Dictation d([] {}, {});
    pause(.1);
    check(hooks == 0 && d.now().state == Dictating::No && d.now().keys.empty(), "no talk key: no hook");
    d.use({ VK_RCONTROL });
    check(until([] { return hooks == 1; }, 1), "a talk key: the hook");
    d.allow(false);
    check(until([] { return hooks == 0; }, 1), "paused: no hook");
    d.use({ VK_F8 });
    pause(.05);
    check(hooks == 0, "  also with another key");
    d.allow(true);
    check(until([] { return hooks == 1; }, 1) && d.now().keys == Keys{ VK_F8 }, "  and on again");
    d.use({});
    check(until([] { return hooks == 0; }, 1) && d.now().keys.empty(), "off: no hook");
    d.choose(true);
    check(until([] { return hooks == 1; }, 1) && d.now().choosing, "choosing needs it");
    d.choose(false);
    check(until([] { return hooks == 0; }, 1) && !d.now().choosing, "  given up: gone");
    d.use({ 'A' });
    pause(.05);
    check(hooks == 0 && d.now().keys.empty(), "a letter out of a settings file is no talk key");
}

void theWholeWay() {
    Rig r;
    const Formats before{ { CF_UNICODETEXT, utf16(L"what was there") },
                          { RegisterClipboardFormatW(L"island test"), std::string("two\0parts", 9) },
                          { CF_DIB, std::string("\x28\0\0\0\x01\0\0\0\x01\0\0\0\x01\0\x20\0", 16) + std::string(28, '\0') } };
    putClipboard(before);
    const bool through = !event(VK_RCONTROL, true);
    check(through && r.is(Dictating::Listening) && r.changes > 0, "held: listening, said, and the key let through");
    check(say(1) && until([&] { return r.d->level() > .5f; }, 1), "the voice moves the level");
    check(mic.format.nSamplesPerSec == 16000 && mic.format.nChannels == 1 && mic.format.wBitsPerSample == 16 &&
              (mic.flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM) && (mic.flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK),
          "16 kHz mono 16 bit, converted by Windows, event driven");
    pause(.33);
    event(VK_RCONTROL, false);
    check(until([] { return pastes() == 1; }) && pastedAt(0) == L"hello there" && r.is(Dictating::No), "let go: the words are pasted");
    check(r.d->level() == 0 && mic.alive == 0 && mic.starts == mic.stops, "and the microphone is let go");
    {
        const std::lock_guard lock(sentMutex);
        check(sent == std::vector<std::pair<int, bool>>{ { VK_CONTROL, true }, { 'V', true }, { 'V', false }, { VK_CONTROL, false } } && marked,
              "with Ctrl + V and nothing else; marked for no history and no cloud");
    }
    check(until([&] { return getClipboard() == before; }, 1), "the clipboard has back what it had, every format");
    const Request q = r.server.at(0);
    check(r.server.count() == 1 && q.path == "/openai/v1/audio/transcriptions" && has(q.head, "POST "), "one request: the transcription (two words)");
    check(has(q.head, "\r\nAuthorization: Bearer gsk_made_up_1\r\n") && has(q.head, "User-Agent: DynamicIslandForWindows/1.0\r\n") &&
              has(q.head, "Content-Type: multipart/form-data; boundary="),
          "with the key, our name and a form");
    check(has(q.body, "name=\"model\"\r\n\r\nwhisper-large-v3-turbo\r\n") && has(q.body, "name=\"response_format\"\r\n\r\njson\r\n") &&
              has(q.body, "name=\"temperature\"\r\n\r\n0\r\n") && !has(q.body, "name=\"language\""),
          "model, format and temperature, and no language");
    const size_t wav = q.body.find("RIFF");
    unsigned rate = 0, bytes = 0;
    if (wav != std::string::npos && q.body.size() >= wav + 44) memcpy(&rate, q.body.data() + wav + 24, 4), memcpy(&bytes, q.body.data() + wav + 40, 4);
    check(has(q.body, "WAVEfmt ") && rate == 16000 && bytes == 32000 && q.body.size() > wav + 44 + 32000, "and one second of sound as a WAV");
    putClipboard({});
    r.dictate();
    check(pastes() == 2 && until([] { return getClipboard().empty(); }, 1), "an empty clipboard is empty again");
}

void tidying() {
    Rig r;
    const std::string heard = "um so I think we should meet on friday";
    r.server.heard = { 200, said(heard) };
    r.server.tidies = { { 200, chat("I think we should meet on Friday.\\nBye.") } };
    r.dictate();
    check(pastedAt(0) == L"I think we should meet on Friday.\r\nBye." && r.server.count() == 2, "seven words or more are tidied");
    const Request q = r.server.at(1);
    bool right = q.path == "/openai/v1/chat/completions" && has(q.head, "Content-Type: application/json") &&
                 has(q.head, "Authorization: Bearer gsk_made_up_1\r\n");
    json::JsonObject body{ nullptr };
    if (right && json::JsonObject::TryParse(winrt::to_hstring(q.body), body)) {
        const auto messages = body.GetNamedArray(L"messages");
        const std::wstring system{ messages.GetObjectAt(0).GetNamedString(L"content") };
        right = body.GetNamedString(L"model") == L"openai/gpt-oss-20b" && body.GetNamedString(L"reasoning_effort") == L"low" &&
                !body.GetNamedBoolean(L"include_reasoning", true) && std::abs(body.GetNamedNumber(L"temperature") - .2) < 1e-9 &&
                messages.Size() == 2 && messages.GetObjectAt(0).GetNamedString(L"role") == L"system" &&
                system.starts_with(L"You turn raw speech-to-text into the text the speaker meant to type.") &&
                system.ends_with(L"never add anything. Return only the text.") && messages.GetObjectAt(1).GetNamedString(L"role") == L"user" &&
                messages.GetObjectAt(1).GetNamedString(L"content") == winrt::to_hstring(heard);
    } else right = false;
    check(right, "  by the model named, the transcript alone as the user's message");
    r.server.heard = { 200, said("one two three four five six") };
    r.server.clear();
    r.dictate();
    check(r.server.count() == 1, "six words are not");
    r.server.heard = { 200, said(heard) };
    const std::pair<const char*, Answer> bad[] = {
        { "failed", { 500 } }, { "empty", { 200, chat("") } }, { "cut off", { 200, chat("I think we", "length") } },
        { "far too long", { 200, chat(std::string(heard.size() * 3 / 2 + 41, 'x')) } }, { "no JSON", { 200, "<html>" } },
        { "too late", { 200, chat("Late."), "", 2 } } };
    for (const auto& [what, answer] : bad) {
        r.server.tidies = { answer };
        r.server.clear();
        const unsigned troubles = r.d->now().troubles;
        const size_t before = pastes();
        r.dictate();
        check(pastedAt(before) == winrt::to_hstring(heard) && r.server.count() == 2 && r.d->now().troubles == troubles,
              std::string("tidying ") + what + ": the transcript as heard, asked once");
    }
}

void silence() {
    Rig r;
    r.hold(1, .001);
    check(r.is(Dictating::No) && (pause(.1), r.server.count() == 0), "nobody spoke: nothing is sent");
    r.hold(.2);
    check(r.is(Dictating::No) && (pause(.1), r.server.count() == 0), "under 0.3 s: nothing is sent");
    r.server.heard = { 200, said("") };
    r.dictate();
    check(r.server.count() == 1 && pastes() == 0 && r.d->now().troubles == 0, "nothing said is not trouble");
}

void theKeyForGroq() {
    Rig r;
    setKey(L"");
    check(r.troubled(Trouble::NoKey) && r.server.count() == 0, "no key anywhere: said, nothing sent");
    setKey(L"gsk_made\nup");
    check(r.troubled(Trouble::KeyRefused) && r.server.count() == 0, "a key with a line break: refused, nothing sent");
    setKey(L"gsk_made up");
    check(r.troubled(Trouble::KeyRefused) && r.server.count() == 0, "nor one with a space");
    setKey(L"");
    SetEnvironmentVariableW(L"GROQ_API_KEY", L"gsk_made_up_env");
    r.dictate();
    check(has(r.server.at(0).head, "Bearer gsk_made_up_env\r\n"), "else the program's own environment");
    setKey(L"gsk_made_up_2");
    r.dictate();
    check(has(r.server.at(1).head, "Bearer gsk_made_up_2\r\n"), "what was set meanwhile counts at once, before that");
    SetEnvironmentVariableW(L"GROQ_API_KEY", nullptr);
}

void fromGroq() {
    Rig r;
    struct Case { const char* what; std::deque<Answer> answers; Trouble trouble; size_t requests; };
    const Answer late{ 200, said("late"), "", 2 };
    const Case cases[] = { { "401", { { 401 } }, Trouble::KeyRefused, 1 }, { "403", { { 403 } }, Trouble::KeyRefused, 1 },
                           { "429", { { 429 } }, Trouble::Limit, 1 }, { "500 twice", { { 500 }, { 500 } }, Trouble::Offline, 2 },
                           { "too late twice", { late, late }, Trouble::Offline, 2 },
                           { "a redirect", { { 302, "", "Location: /openai/v1/audio/transcriptions\r\n" } }, Trouble::Offline, 1 } };
    for (const Case& c : cases) {
        r.server.hears = c.answers;
        r.server.clear();
        check(r.troubled(c.trouble) && r.server.count() == c.requests && pastes() == 0, std::string(c.what) + ": told, asked " +
                                                                                           std::to_string(c.requests) + " time(s)");
    }
    r.server.hears = { { 500 } };
    r.dictate();
    check(pastedAt(0) == L"hello there", "once more, and it works");
}

void offline() {
    unsigned short dead;
    {
        const Server gone;
        dead = gone.port;
    }
    Rig r({ VK_RCONTROL }, L"http://127.0.0.1:" + std::to_wstring(dead));
    const int before = connects;
    check(r.troubled(Trouble::Offline) && connects == before + 2, "no connection: tried once more, then told");
}

void noMicrophone() {
    Rig r;
    mic.find = static_cast<HRESULT>(0x80070490);   // element not found
    check(r.troubled(Trouble::NoMicrophone), "no microphone: told");
    mic.find = S_OK, mic.open = E_ACCESSDENIED;
    check(r.troubled(Trouble::MicrophoneBlocked), "blocked in Windows' settings: told");
    mic.open = AUDCLNT_E_DEVICE_IN_USE;
    check(r.troubled(Trouble::NoMicrophone) && mic.alive == 0, "taken by another program: told, and let go");
    mic.open = S_OK;
    r.dictate();
    check(pastes() == 1 && r.server.count() == 1, "and the next hold works");
}

void inOrder() {
    Rig r;
    r.server.hears = { { 200, said("first one"), "", .4 }, { 200, said("second one") } };
    r.hold();
    check(r.is(Dictating::Writing, 1), "the key is up, the text on its way");
    event(VK_RCONTROL, true);
    check(r.is(Dictating::Listening, 1), "a new hold begins meanwhile");
    say(.6), pause(.33);
    event(VK_RCONTROL, false);
    check(until([] { return pastes() == 2; }) && pastedAt(0) == L"first one" && pastedAt(1) == L"second one" && r.is(Dictating::No),
          "and the texts land in order");
}

void keysThroughTheHook() {
    Rig r;
    event(VK_RCONTROL, true, LLKHF_INJECTED);
    pause(.05);
    check(r.d->now().state == Dictating::No && mic.starts == mic.stops, "an injected key starts nothing");
    event(VK_RCONTROL, false, LLKHF_INJECTED);

    event(VK_RCONTROL, true);
    say(.6);
    const bool eaten = event(VK_ESCAPE, true);
    check(eaten && r.is(Dictating::No) && event(VK_ESCAPE, false), "Esc: dropped, and swallowed");
    event(VK_RCONTROL, false);
    pause(.1);
    check(r.server.count() == 0, "  nothing is sent");

    for (int i = 0; i < 2; ++i) event(VK_RCONTROL, true), pause(.03), event(VK_RCONTROL, false), pause(.03);
    check(r.is(Dictating::Listening), "two taps: hands-free");
    say(.6);
    r.d->finish();
    check(until([] { return pastes() == 1; }) && r.is(Dictating::No), "  a click on the wave ends it");

    event(VK_RCONTROL, true);
    say(.6);
    asyncDown[VK_RCONTROL] = false;   // the release is lost
    check(until([] { return pastes() == 2; }) && r.is(Dictating::No), "a release that never comes: it ends by itself");

    asyncDown[VK_LSHIFT] = false;
    r.server.clear();
    event(VK_RCONTROL, true);
    say(.6), pause(.33);
    asyncDown[VK_LSHIFT] = true;
    event(VK_RCONTROL, false);
    check(until([&] { return r.server.count() == 1; }) && (pause(.2), pastes() == 2) && r.d->now().state == Dictating::Writing,
          "nothing is pasted while a modifier is held");
    asyncDown[VK_LSHIFT] = false;
    check(until([] { return pastes() == 3; }), "  and then it is");

    r.server.clear();
    event(VK_RCONTROL, true);
    say(.6);
    r.d->allow(false);
    check(r.is(Dictating::No) && until([] { return hooks == 0; }, 1) && (pause(.1), r.server.count() == 0), "paused while listening: dropped");
    r.d->allow(true);
    until([] { return hooks == 1; }, 1);
    for (auto& k : asyncDown) k = false;

    const auto masked = [&] {
        const std::lock_guard lock(sentMutex);
        return std::count(sent.begin(), sent.end(), std::pair<int, bool>{ 0xE8, true }) == 1 &&
               std::count(sent.begin(), sent.end(), std::pair<int, bool>{ 0xE8, false }) == 1;
    };
    { const std::lock_guard lock(sentMutex); sent.clear(); }
    event(VK_RCONTROL, true), pause(.05), event(VK_RCONTROL, false), pause(.05);
    check(!masked(), "Right Ctrl needs no masking key");
    r.d->use({ VK_LCONTROL, VK_LWIN });
    pause(.05);
    event(VK_LCONTROL, true), event(VK_LWIN, true);
    check(until(masked, 1), "Ctrl + Win: a masking key, so that the Start menu stays shut");
    event(VK_LWIN, false), event(VK_LCONTROL, false);
    check(r.is(Dictating::No, 1), "  a tap of the key chosen before is no half of a double tap with this one");
    pause(.75);
    for (int i = 0; i < 2; ++i)
        event(VK_LCONTROL, true), event(VK_LWIN, true), pause(.03), event(VK_LWIN, false), event(VK_LCONTROL, false), pause(.03);
    check(r.is(Dictating::Listening), "  two taps of it: hands-free");
    pause(.05);
    { const std::lock_guard lock(sentMutex); sent.clear(); }
    event(VK_LCONTROL, true), event(VK_LWIN, true);
    check(until(masked, 1) && r.is(Dictating::No), "  and masked again on the press that ends it");
    event(VK_LWIN, false), event(VK_LCONTROL, false);
}

void choosingThroughTheHook() {
    Rig r{ Keys{} };
    r.d->choose(true);
    const bool down = event(VK_F8, true);
    const int changes = r.changes;
    check(down && event(VK_F8, false) && until([&] { return !r.d->now().choosing && r.d->now().keys == Keys{ VK_F8 }; }, 1) &&
              until([&] { return r.changes > changes; }, 1),
          "choosing: F8, swallowed, and said");
    r.d->choose(true);
    event(VK_DELETE, true), event(VK_DELETE, false);
    check(r.d->now().keys.empty() && until([] { return hooks == 0; }, 1), "  Delete: off, and the hook goes");
}

void theClipboard() {
    Rig r;
    const Formats before{ { CF_UNICODETEXT, utf16(L"what was there") } }, theirs{ { CF_UNICODETEXT, utf16(L"somebody else's") } };
    putClipboard(before);
    meddle = [&] { putClipboard(theirs); };
    r.dictate();
    pause(.2);
    check(pastes() == 1 && getClipboard() == theirs, "changed by somebody else meanwhile: theirs stays");
    meddle = nullptr;
    const UINT big = RegisterClipboardFormatW(L"island test big");
    putClipboard({ { CF_UNICODETEXT, utf16(L"what was there") }, { big, std::string(33u << 20, 'b') } });
    r.dictate();
    pause(.2);
    check(pastes() == 2 && clipboardText() == L"hello there" && !getClipboard().count(big), "more than 32 MB: the dictated text stays");
}

void ending() {
    const auto ends = [](Rig& r, const std::string& during) {
        const double from = seconds();
        r.d.reset();
        const double took = seconds() - from;
        const int changes = r.changes;
        pause(.1);
        check(took < .5 && r.changes == changes, "the end " + during + " takes " + std::to_string(static_cast<int>(took * 1000)) + " ms");
    };
    {
        Rig r;
        r.server.heard.wait = 5;
        r.hold();
        until([&] { return r.server.count() == 1; });
        ends(r, "during a request");
    }
    {
        Rig r;
        event(VK_RCONTROL, true);
        say(.3);
        ends(r, "while listening");
        check(until([] { return mic.alive == 0 && hooks == 0; }, 1), "  with the microphone and the hook let go");
    }
}

// The assistant's key, a second one in the same hook: F8 here.
void theAssistantsKey() {
    Rig r;
    r.d->useAsk({ VK_F8 });
    const std::string heard = "how do I attach images in cloud code";
    r.server.heard = { 200, said(heard) };
    event(VK_F8, true);
    const bool listening = until([&] { const auto n = r.d->now(); return n.state == Dictating::Listening && n.forAssistant; }, 1);
    say(.6), pause(.33), event(VK_F8, false);
    check(listening && until([&] { return r.questions() == 1; }) && r.asked[0] == std::wstring(winrt::to_hstring(heard)) && r.is(Dictating::No) &&
              pastes() == 0 && r.server.count() == 1,
          "its key held: asked, as heard; neither tidied nor pasted");

    r.d->attend(true);
    for (int i = 0; i < 2; ++i) event(VK_F8, true), pause(.03), event(VK_F8, false), pause(.03);
    check(until([&] { return r.tapped == 2; }, 1) && r.is(Dictating::No, 1) && r.server.count() == 1,
          "attending: a tap of it is told, and two are not hands-free");
    const bool down = event(VK_ESCAPE, true), repeated = event(VK_ESCAPE, true), up = event(VK_ESCAPE, false);
    check(down && repeated && up && until([&] { return r.escaped == 1; }, 1) && (pause(.05), r.escaped == 1), "  Esc is told once, and goes no further");
    r.d->attend(false);
    check(!event(VK_ESCAPE, true) && !event(VK_ESCAPE, false) && r.escaped == 1, "  not attending: Esc is Windows'");

    r.server.heard = { 200, said("hello there") };
    event(VK_RCONTROL, true);
    say(.6);
    const bool passed = !event(VK_F8, true) && !event(VK_F8, false);
    pause(.33);
    event(VK_RCONTROL, false);
    check(passed && until([] { return pastes() == 1; }) && r.questions() == 1 && !r.d->now().forAssistant,
          "the dictation's key pastes as ever, and its key does nothing meanwhile");

    r.d->chooseAsk(true);
    event(VK_RCONTROL, true), event(VK_RCONTROL, false);
    const bool waits = r.d->now().choosingAsk && r.d->now().askKeys == Keys{ VK_F8 };
    event(VK_F9, true), event(VK_F9, false);
    check(waits && until([&] { return !r.d->now().choosingAsk && r.d->now().askKeys == Keys{ VK_F9 }; }, 1),
          "the dictation's key cannot be its key too: it goes on waiting");
}

// The empty island's "Ask": hands-free for the assistant, as a double tap of its key leaves it, with no key chosen too.
void askedWithNoKey() {
    Rig r(Keys{});
    const std::string heard = "what is on today";
    r.server.heard = { 200, said(heard) };
    const auto listens = [&] {
        return until([&] { const auto n = r.d->now(); return n.state == Dictating::Listening && n.forAssistant; }, 1) && until([] { return hooks == 1; }, 1);
    };
    const auto gone = [&] { return r.is(Dictating::No) && until([] { return hooks == 0; }, 1); };
    pause(.05);
    const bool quiet = hooks == 0;
    r.d->handsFree();
    check(quiet && listens(), "no key chosen: asked by the card it listens for the assistant, and the hook is there meanwhile");
    say(.6), pause(.33);
    r.d->finish();
    check(until([&] { return r.questions() == 1; }) && r.asked[0] == std::wstring(winrt::to_hstring(heard)) && gone() && pastes() == 0,
          "  a click on the wave ends it: asked, as heard, and the hook goes");

    r.d->handsFree();
    listens(), say(.3);
    const bool down = event(VK_ESCAPE, true), up = event(VK_ESCAPE, false);
    check(down && up && gone() && (pause(.1), r.questions() == 1), "  Esc ends it, asks nothing and goes no further");

    r.d->useAsk({ VK_F8 });
    r.d->handsFree();
    listens(), say(.6), pause(.33);
    event(VK_F8, true), event(VK_F8, false);
    check(until([&] { return r.questions() == 2; }) && r.is(Dictating::No), "  and its key ends it as ever");

    r.d->useAsk({});
    r.d->allow(false);
    r.d->handsFree();
    pause(.05);
    check(r.d->now().state == Dictating::No && hooks == 0, "  not while the island is paused");
}

// Real Windows takes the Initialize; Start and all after it are the test's own.
void theRealMicrophone() {
    Rig r;
    mic.useReal = true;
    event(VK_RCONTROL, true);
    until([&] { return mic.real != kNotTried || r.d->now().troubles; });
    event(VK_RCONTROL, false);
    r.is(Dictating::No);
    if (mic.real == kNotTried && r.d->now().trouble == Trouble::NoMicrophone) printf("     no microphone on this PC: Initialize not tried\n");
    else check(mic.real == S_OK, "Windows takes the format and the flags (Initialize only, never started)");
    mic.useReal = false;
}

// ====================================================================== the API keys

// What is taken for each of the page's four, and what is not. Every one is made up.
void whatCountsAsAKey() {
    const std::wstring k(20, L'a'), id = L"0123456789abcdef0123456789abcdef", at = L"https://script.google.com/macros/s/MADE-UP/exec";
    struct Case { int i; std::wstring given, taken; };   // taken empty: it is none
    const Case cases[] = {
        { 0, L"gsk_" + k, L"gsk_" + k }, { 0, L" \r\n\"gsk_" + k + L"\" \r\n", L"gsk_" + k }, { 0, L"'gsk_Ab9_-" + k + L"'", L"gsk_Ab9_-" + k },
        { 0, L"gsk_" + k.substr(1), L"" }, { 0, L"gsk_" + k + L" x", L"" }, { 0, L"gsk_" + k + L"\nx", L"" }, { 0, L"gsk_" + k + L".", L"" },
        { 0, L"\"\"gsk_" + k + L"\"\"", L"" }, { 0, L"gsk_" + std::wstring(496, L'a'), L"gsk_" + std::wstring(496, L'a') },
        { 0, L"gsk_" + std::wstring(497, L'a'), L"" }, { 0, L"sk-ant-" + k, L"" }, { 0, L"", L"" },
        { 1, L"sk-ant-api03-" + k, L"sk-ant-api03-" + k }, { 1, L"sk-ant-" + k.substr(1), L"" }, { 1, L"sk-ant-admin01-" + k, L"" },
        { 1, L"gsk_" + k, L"" },
        { 2, id, id }, { 2, L"\t" + id + L"\n", id }, { 2, id.substr(1), L"" }, { 2, id + L"0", L"" }, { 2, L"g" + id.substr(1), L"" },
        { 2, L"0123456789ABCDEF0123456789ABCDEF", L"" },
        { 3, at, L"" }, { 3, id, L"" } };   // the calendar takes nothing from the clipboard: it has Connect
    std::string wrong;
    for (const Case& c : cases) {
        Key out;
        wcscpy_s(out.text, L"before");
        if (asKey(c.i, c.given, out) != !c.taken.empty() || out.text != c.taken) wrong += " " + std::to_string(&c - cases);
    }
    check(wrong.empty(), "what counts as a key and a Client ID" + (wrong.empty() ? "" : "; wrong:" + wrong));
}

// The tests' own place in the Credential Manager, with a made-up key, taken out again however the test ends.
struct Stored {
    static constexpr const wchar_t* Name = L"ISLAND_TEST_KEY";
    Stored() { keyStore = L"Dynamic Island test/"; }
    ~Stored() {
        drop(Name);
        keyStore = nullptr;
        SetEnvironmentVariableW(Name, nullptr);
    }
};
Key made(const wchar_t* text) {
    Key k;
    wcscpy_s(k.text, text);
    return k;
}
std::wstring reads(const wchar_t* name) {
    Key k;
    k.read(name);
    return k.text;
}

void theKeyInTheCredentialManager() {
    const Stored stored;
    SetEnvironmentVariableW(Stored::Name, L"gsk_made_up_env");
    check(keep(Stored::Name, made(L"gsk_made_up_kept")) && reads(Stored::Name) == L"gsk_made_up_kept",
          "a key in the Credential Manager goes before the environment's");
    keyStore = nullptr;
    check(reads(Stored::Name) == L"gsk_made_up_env", "  and is not looked at where nothing says so: a test, --demo");
    keyStore = L"Dynamic Island test/";
    drop(Stored::Name);
    check(reads(Stored::Name) == L"gsk_made_up_env", "  removed: the environment's again");
    SetEnvironmentVariableW(Stored::Name, nullptr);
    Key none;
    check(none.read(Stored::Name) == Key::Is::Missing, "  and without that none");
}

// Tried before it is kept: one GET that costs nothing, and what comes of its answer.
void aKeyIsTriedBeforeItIsKept() {
    const Stored stored;
    Server server;
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const Key old = made(L"gsk_made_up_old"), typed = made(L"gsk_made_up_new");
    const auto tried = [&](int status, bool claude, const std::wstring& api) {
        keep(Stored::Name, old);
        server.known = { status };
        return tryKey(Stored::Name, claude, typed, api, quit);
    };
    const std::wstring here = L"http://127.0.0.1:" + std::to_wstring(server.port);
    struct Case { const char* what; int status; bool claude; KeyLine said; bool kept; };
    for (const Case& c : { Case{ "200", 200, false, KeyLine::Works, true }, Case{ "200, Claude", 200, true, KeyLine::Works, true },
                           Case{ "401", 401, false, KeyLine::Refused, false }, Case{ "403, Claude", 403, true, KeyLine::Refused, false },
                           Case{ "400, Claude", 400, true, KeyLine::Workspace, false }, Case{ "400", 400, false, KeyLine::Saved, true },
                           Case{ "500, Claude", 500, true, KeyLine::Saved, true } })
        check(tried(c.status, c.claude, here) == c.said && reads(Stored::Name) == (c.kept ? typed : old).text,
              std::string(c.what) + (c.kept ? ": kept" : ": turned down, what was there stays"));
    const Request groq = server.at(0), claude = server.at(1);
    check(groq.head.starts_with("GET /openai/v1/models HTTP/1.1\r\n") && has(groq.head, "\r\nAuthorization: Bearer gsk_made_up_new\r\n") &&
              claude.head.starts_with("GET /v1/models?limit=1 HTTP/1.1\r\n") && has(claude.head, "\r\nx-api-key: gsk_made_up_new\r\n") &&
              has(claude.head, "\r\nanthropic-version: 2026-10-21\r\n"),
          "  a GET of the list of models, with the key in its header");
    unsigned short dead;
    {
        const Server gone;
        dead = gone.port;
    }
    check(tried(200, false, L"http://127.0.0.1:" + std::to_wstring(dead)) == KeyLine::Saved && reads(Stored::Name) == typed.text,
          "no answer: kept");
    SetEvent(quit);
    check(tried(200, false, here) == KeyLine::None && reads(Stored::Name) == old.text, "the program ends: given up, what was there stays");
    CloseHandle(quit);
}

// ====================================================================== the page's two keys, on their own
// Every name, key and service here is made up, and the second program alone runs these: its clipboard is its own.

constexpr const wchar_t* kWindows = L"gsk_made_up_windows";   // a key set in Windows
const std::wstring kPasted = L"gsk_" + std::wstring(20, L'p');

KeysSetup madeUp(const Server& server) {
    KeysSetup s;
    s.names[0] = Stored::Name, s.names[1] = L"ISLAND_TEST_NONE";
    s.apis[0] = s.apis[1] = L"http://127.0.0.1:" + std::to_wstring(server.port);
    return s;
}
// what the try of the first entry's key ends with
KeyLine comes(::Keys& keys) {
    KeyLine got = KeyLine::None;
    until([&] { return (got = keys.came(0)) != KeyLine::None; });
    return got;
}
bool inTheStore() {
    Key k;
    return k.kept(Stored::Name);
}
bool stillSet() {   // the owner's variable, as they set it
    wchar_t v[64]{};
    return GetEnvironmentVariableW(Stored::Name, v, 64) && !wcscmp(v, kWindows);
}

void aKeyThatIsThereIsTriedWhenThePageOpens() {
    const Stored stored;
    SetEnvironmentVariableW(Stored::Name, kWindows);
    Server server;
    {
        ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));
        check(keys.line(0) == KeyLine::Saved && keys.line(1) == KeyLine::None && server.count() == 0,
              "a key from Windows has a key's row, and nothing is asked before the page opens");
        keys.look();
        check(keys.line(0) == KeyLine::Checking && comes(keys) == KeyLine::Works && keys.line(0) == KeyLine::Works,
              "the page opens: it is tried, and accepted it works");
        check(server.count() == 1 && has(server.at(0).head, "GET /openai/v1/models HTTP/1.1\r\n") &&
                  has(server.at(0).head, "\r\nAuthorization: Bearer gsk_made_up_windows\r\n") && !inTheStore(),
              "  by the question a pasted key is tried with, and nothing is stored");
        keys.look();
        pause(.1);
        check(server.count() == 1, "  and it is not tried again");
    }
    for (const auto& [status, said, what] : { std::tuple{ 401, KeyLine::Refused, "refused" }, std::tuple{ 500, KeyLine::Saved, "unanswered" } }) {
        server.clear();
        server.known = { status };
        ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));
        keys.look();
        check(comes(keys) == said && keys.line(0) == KeyLine::Saved && !inTheStore() && stillSet(),
              std::string(what) + ": said, and the key stays where it is");
        keys.look();
        check(comes(keys) == said && server.count() == 2, "  and it is tried again the next time");
    }
    SetEnvironmentVariableW(Stored::Name, L"gsk_made up");
    server.clear();
    ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));
    keys.look();
    check(comes(keys) == KeyLine::Refused && server.count() == 0, "one that cannot go into a header: not accepted, and nothing is sent");
}

void aPasteOrRemoveWhileItIsTried() {
    const Stored stored;
    SetEnvironmentVariableW(Stored::Name, kWindows);
    Server server;
    server.known = { 200, "", "", 5 };
    ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));
    keys.look();
    until([&] { return server.count() == 1; });
    double from = seconds();
    check(keys.remove(0) == KeyLine::None && seconds() - from < .5, "removed while it is tried: gone at once");
    pause(.1);
    check(keys.came(0) == KeyLine::None && keys.line(0) == KeyLine::None, "  and nothing comes of the try");

    drop(Stored::Name);   // the mark goes: Windows' key is there again
    keys.look();
    until([&] { return server.count() == 2; });
    server.known = { 200 };   // for the pasted one; the try under way has its slow answer
    putClipboard({ { CF_UNICODETEXT, utf16(kPasted) } });
    from = seconds();
    keys.paste(0, nullptr);
    check(comes(keys) == KeyLine::Works && reads(Stored::Name) == kPasted && seconds() - from < 2,
          "pasted while it is tried: the pasted one is tried, and is the one that works");

    server.clear();
    server.known = { 200, "", "", 5 };
    keys.paste(0, nullptr);
    until([&] { return server.count() == 1; });
    check(keys.remove(0) == KeyLine::None && !(pause(.1), keys.came(0) != KeyLine::None) && reads(Stored::Name).empty(),
          "removed while a pasted one is tried: it is not kept after all");
}

void removeLeavesNoKeyAtAll() {
    const Stored stored;
    SetEnvironmentVariableW(Stored::Name, kWindows);
    Server server;
    {
        ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));
        Key none;
        check(keys.remove(0) == KeyLine::None && none.read(Stored::Name) == Key::Is::Missing && stillSet(),
              "remove of a key from Windows: the island has none, and the variable stays");
    }
    ::Keys keys(L"build\\dictation\\keys", [] {}, madeUp(server));   // as after a new start
    keys.look();
    pause(.1);
    check(keys.line(0) == KeyLine::None && reads(Stored::Name).empty() && server.count() == 0, "  also after a new start, and nothing is tried");
    putClipboard({ { CF_UNICODETEXT, utf16(kPasted) } });
    keys.paste(0, nullptr);
    check(comes(keys) == KeyLine::Works && reads(Stored::Name) == kPasted, "  a paste brings the island a key again");
    check(keys.remove(0) == KeyLine::None && reads(Stored::Name).empty() && stillSet(),
          "of one in the store with another in Windows: none is there afterwards, not the other");
}

// ====================================================================== the two programs

void bounded() {   // this run and everything it starts: 500 MB, and nothing outlives it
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

std::wstring stationName() {
    wchar_t name[256]{};
    GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, name, sizeof name, nullptr);
    return name;
}

// this program again, on a window station that is never shown and has a clipboard of its own; its failures
int elsewhere() {
    const HWINSTA was = GetProcessWindowStation(), own = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    if (!own || !SetProcessWindowStation(own)) return check(false, "a window station of its own"), 1;
    const std::wstring name = stationName();
    const HDESK desk = CreateDesktopW(L"island-dictation-test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    SetProcessWindowStation(was);
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(self) + L"\" there", place = name + L"\\island-dictation-test";
    STARTUPINFOW s{ .cb = sizeof s };
    s.lpDesktop = place.data(), s.dwFlags = STARTF_USESTDHANDLES;
    s.hStdOutput = s.hStdError = GetStdHandle(STD_OUTPUT_HANDLE);
    SetHandleInformation(s.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    PROCESS_INFORMATION p{};
    DWORD code = 1;
    if (desk && CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) {
        if (WaitForSingleObject(p.hProcess, 85000) != WAIT_OBJECT_0) TerminateProcess(p.hProcess, 1);
        GetExitCodeProcess(p.hProcess, &code);
        CloseHandle(p.hThread), CloseHandle(p.hProcess);
    } else check(false, "the second program could not be started");
    if (desk) CloseDesktop(desk);
    CloseWindowStation(own);
    return static_cast<int>(code);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const bool there = argc > 1 && std::wstring(argv[1]) == L"there";
    winrt::init_apartment();
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SetEnvironmentVariableW(L"GROQ_API_KEY", nullptr);   // whatever this PC has, the test never sees it

    // the calls the part makes must exist here for them to be put aside, with whatever part is linked
    static const void* volatile calls[] = { reinterpret_cast<void*>(&SetWindowsHookExW), reinterpret_cast<void*>(&UnhookWindowsHookEx),
        reinterpret_cast<void*>(&SendInput), reinterpret_cast<void*>(&GetAsyncKeyState), reinterpret_cast<void*>(&RegGetValueW),
        reinterpret_cast<void*>(&CoCreateInstance), reinterpret_cast<void*>(&WinHttpConnect) };
    realCreate = reinterpret_cast<decltype(realCreate)>(redirect("CoCreateInstance", reinterpret_cast<void*>(create)));
    realConnect = reinterpret_cast<decltype(realConnect)>(redirect("WinHttpConnect", reinterpret_cast<void*>(connectStub)));
    const bool aside = calls[0] && realCreate && realConnect && redirect("SetWindowsHookExW", reinterpret_cast<void*>(setHook)) &&
                       redirect("UnhookWindowsHookEx", reinterpret_cast<void*>(unhook)) &&
                       redirect("SendInput", reinterpret_cast<void*>(sendInput)) &&
                       redirect("GetAsyncKeyState", reinterpret_cast<void*>(keyState)) &&
                       redirect("RegGetValueW", reinterpret_cast<void*>(registryGet));
    if (!aside) {   // without them a real hook, key press or microphone would be next
        check(false, "Windows' calls are put aside");
        return 1;
    }

    if (there) {
        if (!_wcsicmp(stationName().c_str(), L"WinSta0")) return check(false, "not on the owner's window station"), 1;
        onlyWhenOn();
        theWholeWay();
        tidying();
        silence();
        theKeyForGroq();
        fromGroq();
        offline();
        noMicrophone();
        inOrder();
        keysThroughTheHook();
        choosingThroughTheHook();
        theClipboard();
        aKeyThatIsThereIsTriedWhenThePageOpens();
        aPasteOrRemoveWhileItIsTried();
        removeLeavesNoKeyAtAll();
        ending();
        theAssistantsKey();
        askedWithNoKey();
        theRealMicrophone();
        check(strayHosts == 0, "nothing was asked of another host");
        return failures;
    }
    bounded();
    whatCountsAsAKey();
    theKeyInTheCredentialManager();
    aKeyIsTriedBeforeItIsKept();
    holdAndTap();
    choosing();
    named();
    const DictationSetup real;
    check(real.api == L"https://api.groq.com" && real.timeout == 30 && real.polish == 6, "as they stand: Groq, over HTTPS, and the waits");
    failures += elsewhere();
    printf("%s: %d failure%s\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures != 0;
}
