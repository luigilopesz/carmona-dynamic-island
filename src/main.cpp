// The island: see app.h. No console, no error box, no error report; it writes only its settings and what the Claude
// add-on and the "+" keep beside them. --demo: the made-up player and sessions of stage 1. --ask: see asks.h.
#include "app.h"
#include "asks.h"
#include "calls.h"
#include <cstdlib>
#include <cwchar>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    // if it ever fails, it just goes
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG { return EXCEPTION_EXECUTE_HANDLER; });
    // The add-on's question, for the island that runs (asks.h): no island of its own, so before that check and any window.
    if (wcsstr(arguments, L"--ask")) return askMain();
    if (wcsstr(arguments, L"--call")) return callMain();   // a ringing call's helper (calls.h), likewise
    if (!claimIsland()) return 0;   // a second start: the first keeps running
    try {
        wchar_t home[MAX_PATH] = L"";
        GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
        App app(wcsstr(arguments, L"--demo") ? nullptr : L"Spotify.exe",
                home[0] ? std::filesystem::path(home) / L".dynamic-island" : std::filesystem::path());
        while (app.turn()) {}
    } catch (...) {
        return 1;
    }
    return 0;
}
