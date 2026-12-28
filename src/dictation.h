// Dictation: hold a key, speak, let go, and the words are where the cursor is. The voice goes to Groq and nowhere else,
// only while the key is held (or hands-free), and is only ever in memory. Of the keys pressed, the talk key is looked
// for and none is kept.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

enum class Dictating { No, Listening, Writing };           // Writing: the key is up, the text is on its way
enum class Trouble { None, NoKey, KeyRefused, Limit, Offline, NoMicrophone, MicrophoneBlocked };

// The talk key's rules, and the choosing of it: a key's events and the time go in, what is to be done comes out. It has
// no hook and no clock of its own.
struct TalkKey {
    // listen; stop and send; stop and forget; the choosing is over; the assistant's: forget it, it was a tap; Esc, its own
    enum Do { Nothing, Begin, Send, Drop, Chosen, Tapped, Escaped };
    std::function<bool(int)> held;                    // is that key down, as Windows has it: a swallowed key never is
    std::vector<int> keys;                            // virtual keys of the talk key; empty: off
    const std::vector<int>* other = nullptr;          // the other talk key's keys: the same cannot be both
    bool choosing = false;
    bool attending = false;                           // the assistant's, while a question is open: a tap and Esc are its own

    Do key(int vk, bool down, double now, bool& swallow);   // a real key went down (or repeats), or up
    Do tick(double now);                              // every 0.1 s or so while listening
    Do finish();                                      // as if the key were let go
    Do handsFree(double now);                         // listens hands-free at once, no key pressed
    bool holds() const { return !eaten_.empty(); }    // a swallowed key is not up yet
    void choose(bool on);
    void reset();                                     // the hook is gone: what was held is forgotten
    bool listening() const { return phase_ != Off; }
    static bool fits(const std::vector<int>& keys);   // can these be a talk key (none: off)

private:
    Do picked();
    Do stop(Do how);
    int plain() const;                                // the one of `keys` that is no modifier; 0: all are
    enum { Off, Held, Free } phase_ = Off;            // Free: hands-free
    std::vector<int> eaten_, picked_;                 // swallowed and not yet up; held together while choosing
    double began_ = 0, tapped_ = -1e9, seen_ = 0;     // this listening; a first short tap; the swallowed key, last
    bool other_ = false;                              // another key since: the talk key repeats no more
};

// What a test replaces. As they stand, these are the real ones. Waits are in seconds.
struct DictationSetup {
    std::wstring api = L"https://api.groq.com";
    double timeout = 30;   // the most a transcription has
    double polish = 6;     // and the tidying of it
    double paste = .5;     // the time a window has to take the text before the clipboard gets back what it had
};

class Dictation {
public:
    // The assistant's side of the keys. Called from its threads. In here because
    // signals.cpp has an Ears of its own.
    struct Ears {
        std::function<void(std::wstring)> asked;      // what was said with the assistant's key
        std::function<void()> tapped, escaped;        // that key tapped, Esc: only while attend(true)
    };
    struct News {
        Dictating state = Dictating::No;
        unsigned troubles = 0; Trouble trouble = Trouble::None;   // one more each time something went wrong, and what
        std::vector<int> keys; bool choosing = false;             // virtual keys of the talk key, empty: off
        std::vector<int> askKeys; bool choosingAsk = false;       // the assistant's key
        bool forAssistant = false;                                // this listening is
    };
    // called from its threads; the island posts itself a message
    explicit Dictation(std::function<void()> changed, DictationSetup setup = {}, Ears ears = {});
    ~Dictation();                                          // within 0.5 s, whatever the network does
    News now() const;
    float level() const;                                   // 0..1, the voice of the last 1/30 s
    void use(std::vector<int> keys);                       // the talk key; empty: off, and then there is no hook
    void allow(bool on);                                   // false while the island is paused: no hook, nothing begins
    void choose(bool on);                                  // the next keys pressed become the talk key
    void finish();                                         // as if the key were let go: a click on the wave
    void handsFree();                                      // for the assistant, as a double tap of its key; with none chosen too
    void useAsk(std::vector<int> keys);                    // the assistant's key, a second one in the same hook
    void chooseAsk(bool on);
    void attend(bool on);                                  // the assistant has a question open

private:
    struct Impl;
    std::shared_ptr<Impl> d;                               // shared: a thread that Windows holds up outlives the destructor
};
std::wstring keyWords(const std::vector<int>& keys);       // "Right Ctrl", "Ctrl + Win", "F8"; empty: "Off"
