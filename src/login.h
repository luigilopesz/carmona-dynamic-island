// The sign-in in the owner's browser, as Spotify's "+" and the calendar both need it (OAuth for a desktop program, with
// PKCE): the way back over a listener on 127.0.0.1, the page the browser shows at the end, and the sealed file the
// lasting token lies in. No token or code is written anywhere else.
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

double steadyNow();   // seconds, any origin: what due() is in

// ASCII only, for addresses and forms: every other character as %XX.
std::string encoded(std::string_view s);
// The text if it can be a token (it goes into a header, a form and a file: printable ASCII without spaces), else empty.
std::string asToken(std::wstring_view s);

// Encrypted for this Windows user, written beside and then swapped in: a crash leaves the old one or the new one.
void seal(const std::filesystem::path& to, const std::string& token);
// What seal() wrote. Nothing: there is no file, or it cannot be had just now. Empty: it is there and is no sign-in.
std::optional<std::string> unseal(const std::filesystem::path& from);

// One sign-in at a time, on the thread of whoever owns it, which never waits for a connection.
class Login {
public:
    const HANDLE net = CreateEventW(nullptr, TRUE, FALSE, nullptr);   // something came to its sockets: then serve()

    explicit Login(double visit = 2) : visit_(visit) {}   // the most one connection to it has, seconds
    ~Login();
    // Listens on `port` (taken: a free one) for `wait` seconds and gives the address for the browser: `page`, which has
    // the asker's own parameters, and what every sign-in has. One that is under way keeps its listener and its time.
    // Empty: Windows has no listener or nothing random to give.
    std::string page(const std::string& page, unsigned short port, double wait);
    // The connections. Once the browser is back with the right state the listening ends, `trade` gets the form that trades
    // the code (without the client's id), and the browser's page says whether that worked: then that is returned too, else
    // nothing. name: who was connected to; again: what the page says to do when it failed.
    std::optional<bool> serve(const char* name, const char* again, const std::function<bool(const std::string& form)>& trade);
    bool listening() const { return listener_ != INVALID_SOCKET; }
    double due() const;   // when serve() is to run again although nothing came; infinity: only when something does

private:
    struct Visitor {
        SOCKET socket;
        double until;
        std::string in;
        bool answered = false;
    };
    void end();   // stops listening

    const double visit_;
    bool winsock_ = false;
    SOCKET listener_ = INVALID_SOCKET;
    std::vector<Visitor> visitors_;
    std::string verifier_, state_, redirect_;
    double until_ = 0;
};
