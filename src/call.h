// A call: one that rings, and a voice call accepted on the island for as long as it runs.
#pragma once
#include <string>

enum class CallApp { WhatsApp, Discord };
enum class CallKind { Voice, Video, Group };
enum class CallStage { Rings, Connects, Runs, Ended };
// the button of a call's card that was clicked
enum class CallDo { Accept, Decline, HangUp, Mute, Show };   // Mute: the other way round than it is; Show: WhatsApp's window comes back, to the front
struct Call {
    unsigned id = 0;             // 0: nothing rings; every call has a number of its own, from 1
    CallApp app = CallApp::WhatsApp;
    CallKind kind = CallKind::Voice;
    std::wstring name;           // who calls; may be empty
    CallStage stage = CallStage::Rings;
    bool muted = false;
    double since = 0;            // Runs and Ended: when it began, in the island's seconds (QueryPerformanceCounter, as seconds() in app.cpp)
    double until = 0;            // Ended: when it ended
    bool operator==(const Call&) const = default;
};
