// That a WhatsApp message arrived, who wrote and what, from Windows' notifications. Of a notification of WhatsApp's the
// heading and the text under it are read, of each new one: the person, or the group's name, and what was written. No
// third text. They are kept only while something waits, the last 20 at most, and are nowhere logged, saved or sent. Of
// another program's notifications only whose they are.
#pragma once
#include <functional>
#include <memory>
#include <string>

class WhatsApp {
public:
    // `changed` comes from another thread and may only post a message. `app`: how the package's family name begins.
    explicit WhatsApp(std::function<void()> changed, std::wstring app = L"5319275A.WhatsAppDesktop");
    ~WhatsApp();                             // afterwards `changed` is never called again
    // arrived: counts up with each message. who: the heading of the newest one, the person or the group's name; words: the
    // texts under it of the last three that wait with that heading, oldest first, a line each, and none where the newest
    // has none. Both empty: not known, and from when WhatsApp has been opened
    struct News { unsigned arrived = 0; bool unread = false; std::wstring who, words; };
    News now() const;                        // from any thread, never waits for Windows
    void open();                             // brings WhatsApp to the front, returns at once; unread is false from here on
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
