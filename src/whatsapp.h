// That a WhatsApp message arrived, from Windows' notifications. Only which program a notification is from is looked at:
// never who wrote, never a word of it.
#pragma once
#include <functional>
#include <memory>
#include <string>

class WhatsApp {
public:
    // `changed` comes from another thread and may only post a message. `app`: how the package's family name begins.
    explicit WhatsApp(std::function<void()> changed, std::wstring app = L"5319275A.WhatsAppDesktop");
    ~WhatsApp();                             // afterwards `changed` is never called again
    struct News { unsigned arrived = 0; bool unread = false; };   // arrived: counts up with each message
    News now() const;                        // from any thread, never waits for Windows
    void open();                             // brings WhatsApp to the front, returns at once; unread is false from here on
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
