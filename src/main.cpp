// The island: see app.h. No console, no error box, no error report; it writes only its settings and what the Claude
// add-on and the "+" keep beside them. --demo: the made-up player and sessions of stage 1. --ask: see asks.h. --update and
// --after-update: see update.h.
#include "app.h"
#include "asks.h"
#include "calls.h"
#include "update.h"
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
    if (wcsstr(arguments, L"--update")) return updateMain();   // as an administrator, for an island that may not (update.h)
    // read once, now: an update renames the file under the running program
    const std::filesystem::path self = ownFile();
    const bool after = wcsstr(arguments, L"--after-update") != nullptr;   // the old island may still be going: wait for it
    const HANDLE claim = claimIsland(after ? 10000 : 0);
    if (!claim) return 0;   // a second start: the first keeps running
    bool updated = false;
    try {
        wchar_t home[MAX_PATH] = L"";
        GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
        App app(wcsstr(arguments, L"--demo") ? nullptr : L"Spotify.exe",
                home[0] ? std::filesystem::path(home) / L".dynamic-island" : std::filesystem::path());
        app.self = self;
        if (after) app.logic.notice(NoteKind::Updated, 5, seconds());
        while (app.turn()) {}
        updated = app.updated;
    } catch (...) {
        return 1;
    }
    // the very last thing, now that the island is gone and everything is put back
    if (updated) {
        CloseHandle(claim);   // whichever of the two starts finds it free
        startAgain(self);
    }
    return 0;
}
