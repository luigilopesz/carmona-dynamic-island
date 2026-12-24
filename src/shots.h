// The newest screenshot in Windows' Screenshots folder.
#pragma once
#include <windows.h>
#include <combaseapi.h>
#include <shellapi.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

// What a click does with a file or an address (the meeting's too). The shell can take long to answer, so on a thread
// of its own.
inline void shellOpen(std::wstring what) {
    std::thread([what = std::move(what)] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW go{ sizeof go };
        go.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;   // the thread ends at once; no error box, ever
        go.lpFile = what.c_str();
        go.nShow = SW_SHOWNORMAL;
        AllowSetForegroundWindow(ASFW_ANY);                   // the click was ours: pass that on to who answers
        ShellExecuteExW(&go);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}

class Shots {
public:
    // `changed` comes from another thread and may only post a message. folder empty: Windows' own.
    explicit Shots(std::function<void()> changed, std::filesystem::path folder = {});
    ~Shots();                                // afterwards `changed` is never called again
    struct Picture { std::vector<uint32_t> px; int side; };   // a square, side by side, for the circle
    // arrived: counts up with each new one; waiting: not yet opened, dropped or too old
    struct News { unsigned arrived = 0; bool waiting = false; std::shared_ptr<const Picture> picture; };
    News now() const;                        // from any thread, never waits for the disk
    void open();                             // shows it
    void gone();                             // it waits no longer
    bool drag(HWND from);                    // on the UI thread; returns when the drag is over
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
