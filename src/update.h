// A newer island: asks GitHub for the newest release and, if it is newer than this program, fetches its island.exe,
// checks it and puts it in this program's place. Only ever after a click: nothing here runs by itself.
#pragma once
#include "version.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

// What a test replaces. As they stand, these are the real ones.
struct UpdateSetup {
    std::wstring latest = L"https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/latest.json";
    std::wstring downloads = L"https://github.com/luigilopesz/carmona-dynamic-island/releases/download/";   // + <tag>/island.exe
    std::wstring version = L"" ISLAND_VERSION;
    std::filesystem::path self;   // empty: this program's own file
    struct HWND__* window = nullptr;   // the island's: Windows' question for an administrator belongs to it
};

// UpToDate: also when nothing is published. Offline: GitHub was not reached. Failed: what it sent or the disk did not
// serve. NotAllowed: Windows asked for an administrator and the answer was no. Ready: the new one is in place.
enum class Updating { Idle, Checking, Getting, UpToDate, Offline, Failed, NotAllowed, Ready };

class Update {
public:
    // `news` comes from another thread and may only post a message.
    explicit Update(std::function<void()> news, UpdateSetup setup = {});
    ~Update();      // ends within a second, but finishes a swap of the files that has begun; then no more `news`
    void start();   // does nothing while one is under way, or once the new one is in place
    struct Now { Updating state = Updating::Idle; std::wstring version; };   // version: the newer one found, "0.2.0"
    Now now() const;   // from any thread

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

int updateMain();   // island.exe --update, as an administrator: the whole of it anew. The exit code is an Updating

std::filesystem::path ownFile();   // this program's
// What an island does last once its file has been replaced: starts the new one at `self` with --after-update, and should
// that not start, the old one, which lies beside it as <name>-old.exe.
void startAgain(const std::filesystem::path& self);
