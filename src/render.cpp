// Composition visuals for everything that moves; Direct2D on a WARP device for what is drawn (never the NVIDIA card).
// Every number comes from the mockup's render(), drawSpark(), its CSS and its icons.
#include "render.h"
#include "shape.h"

#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_3.h>
#include <d2d1effects.h>
#include <d2d1svg.h>
#include <dwrite_3.h>
#include <shlwapi.h>
#include <DispatcherQueue.h>
#include <windows.foundation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <windows.ui.composition.interop.h>
#include <windows.graphics.interop.h>
#include <windows.graphics.effects.interop.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "CoreMessaging.lib")
#pragma comment(lib, "windowsapp.lib")

using winrt::com_ptr;
using winrt::check_hresult;
using namespace winrt::Windows::UI::Composition;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
namespace fx = ABI::Windows::Graphics::Effects;
using D2D1::Matrix3x2F;

namespace {

using namespace std::chrono_literals;

constexpr auto kRest = 5s;        // after the last painting the drawing's device goes
constexpr auto kTaken = 100ms;    // some refreshes: the screen process has surely taken a swap chain's frame by then
constexpr float kLW = 408;                    // large width
constexpr float kVis = kLW - 106 - 105.3f;    // title and artist column: it ends before the "+"
constexpr float kHelpWords = kLW - 80 - 23.5f;   // the assistant's sentence on its card, right of the logo
constexpr float kRestTop = 11.3f;             // where every slim and large look rests
constexpr float kGrown = 1.1f;                // a button's icon with the mouse on it

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float lerp(float a, float b, float t) { return a + (b - a) * t; }
winrt::Windows::UI::Color rgba(uint32_t c, float a = 1) { return { (uint8_t)std::lround(a * 255), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c }; }

uint32_t stateColour(ClaudeState s) { return s == ClaudeState::Needs ? 0xff9f0a : s == ClaudeState::Done ? 0x30d158 : kBlue; }
const wchar_t* stateWord(ClaudeState s) { return s == ClaudeState::Needs ? L"Needs you" : s == ClaudeState::Done ? L"Done" : L"Working"; }
const wchar_t* stateLine(ClaudeState s) { return s == ClaudeState::Needs ? L"Claude needs you" : s == ClaudeState::Done ? L"Claude is done" : L"Claude is working"; }

// Line breaks become spaces (as the mockup's HTML does), and no text is endless. breaks: they stay.
std::wstring oneLine(std::wstring s, bool breaks = false) {
    if (s.size() > 4000) s.resize(4000);
    for (wchar_t& c : s) if (c < 0x20 && !(breaks && (c == L'\n' || c == L'\r'))) c = L' ';
    return s;
}
// The Claude card ends in the limits: only where a number is known and there are no buttons
bool limited(const CardTop& top, const Limits& used) { return !top.deny && (used.hours >= 0 || used.week >= 0); }
// a dictation's trouble, or with help not None the assistant's
const wchar_t* troubleWords(Trouble t, HelpTrouble help) {
    switch (help) {
        case HelpTrouble::NoKey: return L"No Claude key yet";
        case HelpTrouble::KeyRefused: return L"Claude key not accepted";
        case HelpTrouble::NoCredit: return L"No API credit left";
        case HelpTrouble::Limit: return L"Claude limit reached";
        case HelpTrouble::Offline: return L"No connection to Claude";
        case HelpTrouble::Declined: return L"Claude won't help with that";
        case HelpTrouble::None: break;
    }
    switch (t) {
        case Trouble::NoKey: return L"No Groq key yet";
        case Trouble::KeyRefused: return L"Groq key not accepted";
        case Trouble::Limit: return L"Groq limit reached";
        case Trouble::Offline: return L"No connection to Groq";
        case Trouble::NoMicrophone: return L"No microphone";
        case Trouble::MicrophoneBlocked: return L"Microphone is blocked";
        default: return L"";
    }
}
std::wstring minSec(double t) {
    const int s = std::max(0, (int)t);
    return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60);
}
// CSS cubic-bezier(.2, .8, .2, 1): a new lyric line rising into place
float easeLine(float x) {
    float lo = 0, hi = 1, t = .5f;
    for (int i = 0; i < 20; i++, t = (lo + hi) / 2) {
        const float u = 1 - t;
        (3 * u * u * t * .2f + 3 * u * t * t * .2f + t * t * t < x ? lo : hi) = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * .8f + 3 * u * t * t + t * t * t;
}

// ---------- icons: the mockup's own SVG ----------
const char* const kTri = "M0 2.11A2.11 2.11 0 0 1 3.186 .295L15.971 7.88A2.11 2.11 0 0 1 15.971 11.51L3.186 19.095A2.11 2.11 0 0 1 0 17.28Z";
std::string skip() { return std::string("<path d='") + kTri + "'/><path d='" + kTri + "' transform='translate(17 0)'/>"; }
const char* const kPause = "<rect width='9' height='30.4' rx='2.13'/><rect x='13.7' width='9' height='30.4' rx='2.13'/>";
const char* const kPlay = "<path d='M0 3A3 3 0 0 1 4.489 .395L24.489 11.825A3 3 0 0 1 24.489 17.035L4.489 28.465A3 3 0 0 1 0 25.86Z'/>";
// The drawing's line icons, in their 24 x 24 box.
const char* const kMic = "<circle cx='17' cy='7' r='5'/><path d='M18 11.9L7.25 20.85A2.9 2.9 0 0 1 3.15 16.75L12.1 6'/>";
const char* const kShuffle = "<path d='M2.5 17.5h2.4c2.4 0 3.8-1.1 5.1-3.1l3.6-5.2c1.4-2 2.9-2.7 5.1-2.7H21M18.2 3.7L21 6.5l-2.8 2.8"
    "M2.5 6.5h2.4c2 0 3.4.8 4.6 2.4M13.9 15.1c1.2 1.6 2.6 2.4 4.8 2.4H21M18.2 14.7l2.8 2.8-2.8 2.8'/>";
const char* const kLoop = "<path d='M9 17.2H7.5A4.5 4.5 0 0 1 3 12.7v-4A4.5 4.5 0 0 1 7.5 4.2h9A4.5 4.5 0 0 1 21 8.7v4a4.5 4.5 0 0 1-4.5 4.5H13"
    "M15.6 14.6L13 17.2l2.6 2.6'/>";
const char* const kOne = "<path d='M10.7 8.8l1.6-1.2v5.4' stroke-width='1.7'/>";
const char* const kPlus = "<circle cx='12' cy='12' r='10'/><path d='M12 7.5v9M7.5 12h9'/>";
const char* const kSaved = "<circle cx='12' cy='12' r='11' fill='#1ed760' stroke='none'/><path d='M7 12.3l3.4 3.4L17.2 9' stroke='#000' stroke-width='2.4'/>";
// One of them in a 24 x 32 box whose middle is the icon's, so that the dot of what is on fits under it. Painted white.
std::string sign(const std::string& shapes, float width = 2, bool dot = false) {
    return "<g transform='translate(0 4)'><g fill='none' stroke='#fff' stroke-width='" + std::to_string(width) +
        "' stroke-linecap='round' stroke-linejoin='round'>" + shapes + "</g>" + (dot ? "<circle cx='12' cy='26' r='2'/>" : "") + "</g>";
}
// The notes' signs, in a 24 x 24 box.
const char* const kCalendar = "<g fill='none' stroke='#fff' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'>"
    "<rect x='3' y='5' width='18' height='16' rx='3'/><path d='M3 10.5h18M8 3v4M16 3v4'/></g>";
const char* const kHeadphones = "<path d='M4 16v-4a8 8 0 0 1 16 0v4' fill='none' stroke='#fff' stroke-width='2' stroke-linecap='round'/>"
    "<rect x='2.5' y='13.5' width='4.5' height='7.5' rx='2'/><rect x='17' y='13.5' width='4.5' height='7.5' rx='2'/>";
// The signs of the empty island's card, in a 24 x 24 box: Spotify's and a stopwatch.
const char* const kSpotifyMark = "<circle cx='12' cy='12' r='11' fill='#1ed760'/><g fill='none' stroke='#000' stroke-linecap='round'>"
    "<path d='M6 9.1c4-1.2 8.7-.8 12.2 1.2' stroke-width='2'/><path d='M6.6 12.6c3.4-1 7.2-.6 10.2 1.1' stroke-width='1.7'/>"
    "<path d='M7.2 15.9c2.9-.8 5.9-.5 8.4.9' stroke-width='1.4'/></g>";
const char* const kStopwatch = "<g fill='none' stroke='#ff9f0a' stroke-width='2' stroke-linecap='round'><circle cx='12' cy='13.5' r='7.5'/>"
    "<path d='M12 9.5v4l2.5 1.5M9.5 2.5h5'/></g>";
// The weather's, in the same box: by WMO's code, and by night with a moon for the sun.
std::string skySign(const Sky& sky) {
    const std::string orb = sky.day
        ? "<circle cx='12' cy='12' r='4.6' fill='#ffd60a'/><g stroke='#ffd60a' stroke-width='2' stroke-linecap='round'>"
          "<path d='M12 2v2.2M12 19.8V22M2 12h2.2M19.8 12H22M4.9 4.9l1.6 1.6M17.5 17.5l1.6 1.6M4.9 19.1l1.6-1.6M17.5 6.5l1.6-1.6'/></g>"
        : "<path d='M19.5 14.6A8 8 0 0 1 9.4 4.5a8 8 0 1 0 10.1 10.1z' fill='#fff'/>";
    const auto cloud = [](const char* more) {
        return std::string("<path d='M7.2 18.5h9.6a4.2 4.2 0 0 0 .5-8.37A5.9 5.9 0 0 0 6 9.4a4.6 4.6 0 0 0 1.2 9.1z' fill='#fff' ") + more + "/>";
    };
    const std::string high = cloud("transform='translate(0 -3.6)'");   // with something under it
    const int code = sky.code;
    if (code <= 1) return orb;
    if (code == 2) return "<g transform='translate(7.5 -1.5) scale(.68)'>" + orb + "</g>" + cloud("stroke='#000' stroke-width='1.4' transform='translate(-1 2.2) scale(.95)'");
    if (code == 45 || code == 48) return high + "<path d='M5 18h14M7 21.5h10' fill='none' stroke='#9a9a9f' stroke-width='2' stroke-linecap='round'/>";
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82))
        return high + "<path d='M8.5 18.2l-1 2.8M12.5 18.2l-1 2.8M16.5 18.2l-1 2.8' fill='none' stroke='#3ea6ff' stroke-width='2' stroke-linecap='round'/>";
    if ((code >= 71 && code <= 77) || code == 85 || code == 86)
        return high + "<circle cx='8' cy='18.6' r='1.4'/><circle cx='12' cy='20.8' r='1.4'/><circle cx='16' cy='18.6' r='1.4'/>";
    if (code == 95 || code == 96 || code == 99) return high + "<path d='M13.2 13.8l-3.9 4.9h2.8l-1 3.5 4.1-5.1h-2.8l1.4-3.3z' fill='#ffd60a'/>";
    return cloud("");
}
// The round buttons of a note's card, in a 48 x 48 box: a disc and what lies on it.
std::string disc(const char* colour, const char* share, const std::string& on) {
    return std::string("<circle cx='24' cy='24' r='24' fill='") + colour + "' fill-opacity='" + share + "'/>" + on;
}
const char* const kCross = "<path d='M18 18l12 12M30 18L18 30' fill='none' stroke='#fff' stroke-width='2.6' stroke-linecap='round'/>";
const char* const kArrowOut = "<path transform='translate(13 15)' d='M2 9h17M12 2l7 7-7 7' fill='none' stroke='#fff' stroke-width='2.6' stroke-linecap='round' stroke-linejoin='round'/>";
const char* const kAgain = "<path d='M31 24a7 7 0 1 1-2.05-4.95M29.2 15.5v3.8h-3.8' fill='none' stroke='#ff9f0a' stroke-width='2.4' stroke-linecap='round' stroke-linejoin='round'/>";
constexpr uint32_t kOrange = 0xff9f0a, kGreen = 0x30d158, kYellow = 0xffd60a, kRed = 0xff453a;

// Claude's logo: the path of assets/claude-logo.svg as it is there, its 248 box scaled into the 20 units of the places.
const char* burst() {
    return "<path transform='scale(.08064516)' fill='#d97757' d='M52.4285 162.873L98.7844 136.879L99.5485 134.602L98.7844 133.334H96.4921L88.7237 132.862L62.2346 132.153L39.3113 131.207L17.0249 130.026L11.4214 128.844L6.2 121.873L6.7094 118.447L11.4214 115.257L18.171 115.847L33.0711 116.911L55.485 118.447L71.6586 119.392L95.728 121.873H99.5485L100.058 120.337L98.7844 119.392L97.7656 118.447L74.5877 102.732L49.4995 86.1905L36.3823 76.62L29.3779 71.7757L25.8121 67.2858L24.2839 57.3608L30.6515 50.2716L39.3113 50.8623L41.4763 51.4531L50.2636 58.1879L68.9842 72.7209L93.4357 90.6804L97.0015 93.6343L98.4374 92.6652L98.6571 91.9801L97.0015 89.2625L83.757 65.2772L69.621 40.8192L63.2534 30.6579L61.5978 24.632C60.9565 22.1032 60.579 20.0111 60.579 17.4246L67.8381 7.49965L71.9133 6.19995L81.7193 7.49965L85.7946 11.0443L91.9074 24.9865L101.714 46.8451L116.996 76.62L121.453 85.4816L123.873 93.6343L124.764 96.1155H126.292V94.6976L127.566 77.9197L129.858 57.3608L132.15 30.8942L132.915 23.4505L136.608 14.4708L143.994 9.62643L149.725 12.344L154.437 19.0788L153.8 23.4505L150.998 41.6463L145.522 70.1215L141.957 89.2625H143.994L146.414 86.7813L156.093 74.0206L172.266 53.698L179.398 45.6635L187.803 36.802L193.152 32.5484H203.34L210.726 43.6549L207.415 55.1159L196.972 68.3492L188.312 79.5739L175.896 96.2095L168.191 109.585L168.882 110.689L170.738 110.53L198.755 104.504L213.91 101.787L231.994 98.7149L240.144 102.496L241.036 106.395L237.852 114.311L218.495 119.037L195.826 123.645L162.07 131.592L161.696 131.893L162.137 132.547L177.36 133.925L183.855 134.279H199.774L229.447 136.524L237.215 141.605L241.8 147.867L241.036 152.711L229.065 158.737L213.019 154.956L175.45 145.977L162.587 142.787H160.805V143.85L171.502 154.366L191.242 172.089L215.82 195.011L217.094 200.682L213.91 205.172L210.599 204.699L188.949 188.394L180.544 181.069L161.696 165.118H160.422V166.772L164.752 173.152L187.803 207.771L188.949 218.405L187.294 221.832L181.308 223.959L174.813 222.777L161.187 203.754L147.305 182.486L136.098 163.345L134.745 164.2L128.075 235.42L125.019 239.082L117.887 241.8L111.902 237.31L108.718 229.984L111.902 215.452L115.722 196.547L118.779 181.541L121.58 162.873L123.291 156.636L123.14 156.219L121.773 156.449L107.699 175.752L86.304 204.699L69.3663 222.777L65.291 224.431L58.2867 220.768L58.9235 214.27L62.8713 208.48L86.304 178.705L100.44 160.155L109.551 149.507L109.462 147.967L108.959 147.924L46.6977 188.512L35.6182 189.93L30.7788 185.44L31.4156 178.115L33.7079 175.752L52.4285 162.873Z'/>";
}
// WhatsApp's: the path of assets/whatsapp-logo.svg as it is there, its 256 box scaled into the 20 units of the places.
constexpr uint32_t kChatGreen = 0x25d366;
std::string whatsapp(const char* colour = "#25d366") {   // white on the green disc of a call's card
    return std::string("<path transform='scale(.078125)' fill='") + colour + "' d='M14 186.1A128 128 0 1 1 69.9 242L0 256ZM73.8 216.2A103.5 103.5 0 1 0 39.8 182.2L31.3 224.7ZM83.5 67.2L91.5 67.3C94.6 67.9 96.5 70.5 97.5 73.4L107.4 96.9C109.3 101 107.4 104.1 105.5 107.2L100.3 113.5C98.3 115.4 96.5 117.6 98.5 120.1C104.2 129.8 111.6 138.4 120.4 145.3C126.8 150.3 134.1 153.9 141.5 157C143.3 158.3 145.5 158.1 146.9 156.5L157.4 143.6C158.7 140.7 162.1 141 164.8 141.8L190.4 154C193.1 155.3 194.6 157.5 194.1 160.5C193.9 167.6 192 175.1 186.5 179.4C180.2 184.8 173.2 188.3 164.1 188.8C148.8 188.9 132.3 181.4 118.3 173.7C100.6 162.4 85.3 146.1 73.6 128.5C67.1 118.9 62.3 108 62.9 96.5C63.2 89.9 64.9 84 68.5 78.6C72.3 73.2 76.5 67.4 83.5 67.2Z'/>";
}
// Discord's mark, its own shape in a 24 box, white.
constexpr uint32_t kBlurple = 0x5865f2;
const char* const kDiscord = "<path d='M20.317 4.3698a19.7913 19.7913 0 0 0 -4.8851 -1.5152 0.0741 0.0741 0 0 0 -0.0785 0.0371c-0.211 0.3753 -0.4447 0.8648 -0.6083 1.2495 -1.8447 -0.2762 -3.68 -0.2762 -5.4868 0 -0.1636 -0.3933 -0.4058 -0.8742 -0.6177 -1.2495a0.077 0.077 0 0 0 -0.0785 -0.037 19.7363 19.7363 0 0 0 -4.8852 1.515 0.0699 0.0699 0 0 0 -0.0321 0.0277C0.5334 9.0458 -0.319 13.5799 0.0992 18.0578a0.0824 0.0824 0 0 0 0.0312 0.0561c2.0528 1.5076 4.0413 2.4228 5.9929 3.0294a0.0777 0.0777 0 0 0 0.0842 -0.0276c0.4616 -0.6304 0.8731 -1.2952 1.226 -1.9942a0.076 0.076 0 0 0 -0.0416 -0.1057c-0.6528 -0.2476 -1.2743 -0.5495 -1.8722 -0.8923a0.077 0.077 0 0 1 -0.0076 -0.1277c0.1258 -0.0943 0.2517 -0.1923 0.3718 -0.2914a0.0743 0.0743 0 0 1 0.0776 -0.0105c3.9278 1.7933 8.18 1.7933 12.0614 0a0.0739 0.0739 0 0 1 0.0785 0.0095c0.1202 0.099 0.246 0.1981 0.3728 0.2924a0.077 0.077 0 0 1 -0.0066 0.1276 12.2986 12.2986 0 0 1 -1.873 0.8914 0.0766 0.0766 0 0 0 -0.0407 0.1067c0.3604 0.698 0.7719 1.3628 1.225 1.9932a0.076 0.076 0 0 0 0.0842 0.0286c1.961 -0.6067 3.9495 -1.5219 6.0023 -3.0294a0.077 0.077 0 0 0 0.0313 -0.0552c0.5004 -5.177 -0.8382 -9.6739 -3.5485 -13.6604a0.061 0.061 0 0 0 -0.0312 -0.0286zM8.02 15.3312c-1.1825 0 -2.1569 -1.0857 -2.1569 -2.419 0 -1.3332 0.9555 -2.4189 2.157 -2.4189 1.2108 0 2.1757 1.0952 2.1568 2.419 0 1.3332 -0.9555 2.4189 -2.1569 2.4189zm7.9748 0c-1.1825 0 -2.1569 -1.0857 -2.1569 -2.419 0 -1.3332 0.9554 -2.4189 2.1569 -2.4189 1.2108 0 2.1757 1.0952 2.1568 2.419 0 1.3332 -0.946 2.4189 -2.1568 2.4189Z'/>";
// A telephone's receiver (the "call" of Material's icons, Apache 2.0) in the 48 of a round button, up as it is lifted;
// turned by 135 degrees it lies down, as it is hung up.
std::string receiver(const char* place) {
    return std::string("<path transform='") + place + " scale(1.2) translate(-12 -12)' d='M20.01 15.38c-1.23 0 -2.42 -0.2 -3.53 -0.56 -0.35 -0.12 -0.74 -0.03 -1.01 0.24l-1.57 1.97c-2.83 -1.35 -5.48 -3.9 -6.89 -6.83l1.95 -1.66c0.27 -0.28 0.35 -0.67 0.24 -1.02 -0.37 -1.11 -0.56 -2.3 -0.56 -3.53 0 -0.54 -0.45 -0.99 -0.99 -0.99H4.19C3.65 3 3 3.24 3 3.99 3 13.28 10.73 21 20.01 21c0.71 0 0.99 -0.63 0.99 -1.18v-3.45c0 -0.54 -0.45 -0.99 -0.99 -0.99z'/>";
}

// A microphone, and the same one crossed ("mic" and "mic_off" of Material's icons, Apache 2.0), in the 48 of a round button.
std::string microphone(bool crossed) {
    return std::string("<path transform='translate(24 24) scale(1.2) translate(-12 -11.5)' d='") + (crossed
        ? "M19 11h-1.7c0 .74-.16 1.43-.43 2.05l1.23 1.23c.56-.98.9-2.09.9-3.28zm-4.02.17c0-.06.02-.11.02-.17V5c0-1.66-1.34-3-3-3S9 3.34 9 5v.18l5.98 5.99z"
          "M4.27 3L3 4.27l6.01 6.01V11c0 1.66 1.33 3 2.99 3 .22 0 .44-.03.65-.08l1.66 1.66c-.71.33-1.5.52-2.31.52-2.76 0-5.3-2.1-5.3-5.1H5c0 3.41 2.72 6.23 6 6.72V21h2v-3.28c.91-.13 1.77-.45 2.54-.9L19.73 21 21 19.73 4.27 3z"
        : "M12 14c1.66 0 2.99-1.34 2.99-3L15 5c0-1.66-1.34-3-3-3S9 3.34 9 5v6c0 1.66 1.34 3 3 3zm5.3-3c0 3-2.54 5.1-5.3 5.1S6.7 14 6.7 11H5c0 3.41 2.72 6.23 6 6.72V21h2v-3.28c3.28-.48 6-3.3 6-6.72h-1.7z") + "'/>";
}

com_ptr<ID2D1SolidColorBrush> solid(ID2D1DeviceContext* dc, uint32_t colour, float a = 1) {
    com_ptr<ID2D1SolidColorBrush> b;
    check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(colour, a), b.put()));
    return b;
}
void svg(ID2D1DeviceContext* dc, float x, float y, float w, float h, const char* box, const std::string& body) {
    const std::string doc = "<svg xmlns='http://www.w3.org/2000/svg' width='" + std::to_string(w) + "' height='" + std::to_string(h) +
        "' viewBox='0 0 " + box + "' fill='#fff'>" + body + "</svg>";
    com_ptr<IStream> stream;
    stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(doc.data()), (UINT)doc.size()));
    com_ptr<ID2D1DeviceContext5> dc5;
    check_hresult(dc->QueryInterface(dc5.put()));
    com_ptr<ID2D1SvgDocument> parsed;
    check_hresult(dc5->CreateSvgDocument(stream.get(), { w, h }, parsed.put()));
    D2D1_MATRIX_3X2_F old;
    dc->GetTransform(&old);
    dc->SetTransform(Matrix3x2F::Translation(x, y) * *static_cast<Matrix3x2F*>(&old));
    dc5->DrawSvgDocument(parsed.get());
    dc->SetTransform(old);
}

// The pin in a box of 24: a grey outline, and where it is set filled white
std::string pinShape(bool on) {
    const std::string ink = on ? "#fff" : "#848484";
    return "<g fill='" + (on ? ink : std::string("none")) + "' stroke='" + ink + "' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'>"
        "<path d='M8 3h8l-1 2v5l3 3v2H6v-2l3-3V5z'/><path d='M12 15v6'/></g>";
}

// A call's app, its logo in its own colour, `side` wide from (x, y): on a running call's pill and on its circle
void appLogo(ID2D1DeviceContext* dc, CallApp app, float x, float y, float side) {
    if (app == CallApp::Discord) svg(dc, x, y, side, side, "24 24", std::string("<g fill='#5865f2'>") + kDiscord + "</g>");
    else svg(dc, x, y, side, side, "20 20", whatsapp());
}

// ---------- the two interfaces the compositor wants from us ----------
struct GeometrySource : winrt::implements<GeometrySource, winrt::Windows::Graphics::IGeometrySource2D, ABI::Windows::Graphics::IGeometrySource2DInterop> {
    com_ptr<ID2D1Geometry> g;
    explicit GeometrySource(com_ptr<ID2D1Geometry> geometry) : g(std::move(geometry)) {}
    HRESULT __stdcall GetGeometry(ID2D1Geometry** out) noexcept override { g.copy_to(out); return S_OK; }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory*, ID2D1Geometry**) noexcept override { return E_NOTIMPL; }
};
CompositionPath compositionPath(com_ptr<ID2D1Geometry> g) { return CompositionPath(winrt::make<GeometrySource>(std::move(g))); }

// Direct2D's Gaussian blur, described to the compositor so that it runs it (no Win2D).
struct BlurEffect : winrt::implements<BlurEffect, winrt::Windows::Graphics::Effects::IGraphicsEffect,
    winrt::Windows::Graphics::Effects::IGraphicsEffectSource, fx::IGraphicsEffectD2D1Interop> {
    CompositionEffectSourceParameter source{ L"src" };
    winrt::hstring Name() const { return L"blur"; }
    void Name(winrt::hstring const&) {}
    HRESULT __stdcall GetEffectId(GUID* id) noexcept override { *id = CLSID_D2D1GaussianBlur; return S_OK; }
    HRESULT __stdcall GetNamedPropertyMapping(LPCWSTR name, UINT* index, fx::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override {
        if (wcscmp(name, L"BlurAmount")) return E_INVALIDARG;
        *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
        *mapping = fx::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
        return S_OK;
    }
    HRESULT __stdcall GetPropertyCount(UINT* count) noexcept override { *count = 3; return S_OK; }
    HRESULT __stdcall GetProperty(UINT index, ABI::Windows::Foundation::IPropertyValue** value) noexcept override try {
        using winrt::Windows::Foundation::PropertyValue;
        winrt::Windows::Foundation::IInspectable v{ nullptr };
        if (index == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION) v = PropertyValue::CreateSingle(0);
        else if (index == D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION) v = PropertyValue::CreateUInt32(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
        else if (index == D2D1_GAUSSIANBLUR_PROP_BORDER_MODE) v = PropertyValue::CreateUInt32(D2D1_BORDER_MODE_SOFT);
        else return E_BOUNDS;
        v.as<ABI::Windows::Foundation::IPropertyValue>().copy_to(value);
        return S_OK;
    } catch (...) { return winrt::to_hresult(); }
    HRESULT __stdcall GetSource(UINT index, fx::IGraphicsEffectSource** out) noexcept override {
        if (index) return E_BOUNDS;
        source.as<fx::IGraphicsEffectSource>().copy_to(out);
        return S_OK;
    }
    HRESULT __stdcall GetSourceCount(UINT* count) noexcept override { *count = 1; return S_OK; }
};

struct Img {
    SpriteVisual v{ nullptr };
    CompositionDrawingSurface surface{ nullptr };
    CompositionSurfaceBrush brush{ nullptr };
    int w = 0, h = 0;
};

// A button's picture on a node the mouse scales and dims. pic[1] is drawn kGrown large, so that a button that has grown
// is as sharp as at rest: its node is at 1 then, too.
struct Button {
    Control is = Control::None;
    ContainerVisual node{ nullptr };
    Img pic[2];
    float size = 1, dim = 1; // dim: stepped back as the mouse is on another, or dead
    bool round = false;      // it grows as a button does also where it takes one of the menu's controls
    CompositionColorBrush ink{ nullptr };   // a tinted one: its pictures are painted white and shown in this
    uint32_t colour = 0xffffff;
};

// A clipped line of text whose ends fade out (the mockup's .clip.fade).
struct Fade {
    Img img;
    CompositionLinearGradientBrush ramp{ nullptr };
    CompositionColorGradientStop stop[4]{ { nullptr }, { nullptr }, { nullptr }, { nullptr } };
};

// Content that can be blurred as one: shown directly when sharp, through the blur effect while arriving or leaving.
struct Group {
    ContainerVisual node{ nullptr }, content{ nullptr };
    SpriteVisual soft{ nullptr };
    CompositionVisualSurface source{ nullptr };
    CompositionEffectBrush brush{ nullptr };
    bool isSoft = false;
    bool on = false, was = false;   // seen: now, and when a freeze on its way began
    bool lost = false;              // a picture of it went with the device, unfrozen
};

struct Style {
    com_ptr<IDWriteTextFormat3> format;
    float size = 0, spacing = 0, baseline = 0;   // baseline: below the top of its CSS line box
};

// The blue of a session at work pulsates, so on the card it has pictures of its own, painted by the same calls as the rest:
// Rest leaves it out, Blue is it alone, and nothing moves. All: in one piece, as it was (render_demo --blue)
enum class Part { Rest, Blue, All };

}

// ---------- what sits on the second circle. render_demo paints it in memory too, and measures where it lands ----------
namespace onCircle {
constexpr float kMid = shape::kPill / 2;   // its middle, DIP from the corner of its box

// a picture's surface on whole pixels of the circle's node, and how DIP from the box's corner are drawn on it
struct Patch { float left, top; int width, height; D2D1_MATRIX_3X2_F place; };
// side: the picture's, DIP; z: grown by that much about the middle. The box lies `across` and `down` of a pixel off the
// node's whole pixels: that is painted in, so that what is drawn is in the circle's middle and as sharp as on whole pixels.
Patch patch(float s, float across, float down, float side, float z) {
    const float lo = kMid - side * z / 2, hi = lo + side * z;
    const float ox = std::floor(lo * s + across), oy = std::floor(lo * s + down);
    return { ox, oy, (int)(std::ceil(hi * s + across) - ox), (int)(std::ceil(hi * s + down) - oy),
        Matrix3x2F::Scale(z, z, { kMid, kMid }) * Matrix3x2F::Scale(s, s) * Matrix3x2F::Translation(across - ox, down - oy) };
}
// Claude's: the ring, which says the state, and the logo. Apart, as a working ring pulsates and the logo does not
void band(ID2D1DeviceContext* dc, uint32_t colour, float a = 1) { dc->DrawEllipse({ { 18.35f, 18.35f }, 11.6f, 11.6f }, solid(dc, colour, a).get(), 2.5f); }
void logo(ID2D1DeviceContext* dc) { svg(dc, 10.35f, 10.35f, 16, 16, "20 20", burst()); }   // wider than the ring needs: its rays are fine
void ring(ID2D1DeviceContext* dc, uint32_t colour) { band(dc, colour), logo(dc); }
// WhatsApp's: its green ring, and its logo `side` DIP wide. The logo is a ring itself: much wider and its tail runs into
// the green one. Two calls, so that render_demo can measure each.
extern const float kChatLogo = 14;
void chatRing(ID2D1DeviceContext* dc) { dc->DrawEllipse({ { 18.35f, 18.35f }, 11.6f, 11.6f }, solid(dc, kChatGreen).get(), 2.5f); }
void chatLogo(ID2D1DeviceContext* dc, float side) { svg(dc, kMid - side / 2, kMid - side / 2, side, side, "20 20", whatsapp()); }
void chat(ID2D1DeviceContext* dc, float side = kChatLogo) { chatRing(dc), chatLogo(dc, side); }
// the song's cover, premultiplied BGRA of `size`, its corners round, `side` DIP wide from (at, at)
void cover(ID2D1DeviceContext* dc, ID2D1Factory* d2f, const std::vector<uint32_t>& bgra, D2D1_SIZE_U size, float at, float side, float radius) {
    if (bgra.empty()) return;
    com_ptr<ID2D1Bitmap1> bitmap;
    check_hresult(dc->CreateBitmap(size, bgra.data(), size.width * 4,
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bitmap.put()));
    const auto round = shape::geometry(d2f, shape::squircle(at, at, side, side, radius, radius));
    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), round.get()), nullptr);
    dc->DrawBitmap(bitmap.get(), D2D1::RectF(at, at, at + side, at + side), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    dc->PopLayer();
}
}

struct Renderer::Impl {
    float s = 1, phase = 0;          // px per DIP; the fraction of a pixel the resting top lands on
    int half = 0, tall = 0;          // the stage: x = half is the screen's middle
    bool dark = false, reduced = false, dirty = true, painted = false;
    unsigned surfaces = 0;           // painted so far
    unsigned emptyings = 0;          // times the caches were emptied
    bool inMotion = false;           // Renderer::moving

    winrt::Windows::System::DispatcherQueueController queue{ nullptr };
    Compositor c{ nullptr };
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{ nullptr };
    com_ptr<ID3D11Device> d3d;
    com_ptr<ID2D1Factory1> d2f;
    com_ptr<ID2D1Device> d2d;
    CompositionGraphicsDevice gfx{ nullptr };
    com_ptr<IDWriteFactory6> dw;
    com_ptr<IDWriteInMemoryFontFileLoader> loader;
    com_ptr<IDWriteRenderingParams3> textParams;
    Style title, sub, lyric, name, small_, ask, time, bubble, strong;   // strong: a limit's number in the slim pill
    Style huge, ring11, ten, percent;   // the notes': the timer's digits, those in a ring, a ring's number, the battery's
    Style degrees;                      // the card "Today": the weather's
    Style spoken;                       // what was written, on the message's card
    CompositionEffectFactory blur{ nullptr };
    std::vector<CompositionVisualSurface> sources;   // of every group's blur

    ContainerVisual root{ nullptr }, stage{ nullptr }, inside{ nullptr };
    SpriteVisual caster{ nullptr };
    DropShadow shadow{ nullptr };
    CompositionVisualSurface shadowMask{ nullptr };
    ShapeVisual fill{ nullptr }, light{ nullptr };
    CompositionPathGeometry outline{ nullptr }, ring{ nullptr };
    CompositionSpriteShape ringShape{ nullptr };
    Img spark;                        // the spark's light: a picture of the top edge, drawn only while it runs
    shape::Light lit;                 // where on the edge that picture's pixels lie
    std::array<float, 7> litFor{};    // the edge and the scale `lit` was worked out for

    Group lg, cg, sm, cl, sn, art, wave, circle;
    Group sw;                            // WhatsApp's own slim pill
    Group mc;                            // the message's card
    Img message;                         // all of it, one picture: held only while there is a message
    std::wstring messageKey;             // what is on it
    float messageH = 154;                // of the card as it is painted
    Img chatMark, chatName, chatState;
    Button chatSign;                     // and what sits on the circle while it is WhatsApp's
    float chatStateW = 0;
    Group mg;                            // the right-click menu
    Button choice[kChoices], sizeWord, timerWord, screenWord;   // its choices, in the order of Control from Size80 on, and the words
    Button keysBack, keyWord[kKeys], keyGet[kKeys], keyDo[kKeys];   // its API keys page: the way back, each entry's words and buttons
    Group nt, nl;                        // a note's slim pill and its card
    // the empty island: what its slim pill says, twice, so that one look can fade over into another, and its card "Today"
    struct Face { Img left, right; int kind = -1; float endIn = 0, nameEndIn = 0; std::wstring key; } faces[2];
    int faceUp = 0;
    Group tc;
    Img todayHead, todayNext, todayWords;   // time, date and weather; the meeting's row; what is under the discs
    Button today[4], townName;              // townName: the weather's town under the degrees, a button too
    Img townPage;                           // in place of all of it, while a town is typed
    std::wstring townKey;
    std::wstring headKey, nextKey, discKey;
    // a dictation's wave, white bars mirrored about the middle one: in the pill, and five of them on the circle
    Group vw;
    struct Talk { ShapeVisual v{ nullptr }; std::vector<CompositionRoundedRectangleGeometry> bar; } talkPill, talkCircle;
    Img noteMark, noteEnd, noteCard;     // the pill's left end, what goes with its right end, the card
    Button noteMain, noteStop, noteSign; // the card's two buttons, and what a note puts on the circle
    Button callNo, callYes;              // Decline and Accept: a call's card has them where the others' buttons are
    Button callMic, callEnd;             // and mute and hang up, once it runs
    int callDrawn = -1;                  // what is on those: 0 the first two; 1, 2 the others, not muted and muted
    int markDrawn = -1;                  // whose logo noteMark has, and in which stage; -1: no call's
    std::wstring markKey, cardKey, signKey;   // what is on them
    std::wstring menuKey;                // and the two keys on the menu
    // the assistant: its pill and its card
    Group hs, hl;
    Img helpMark, helpSaid, helpCard;                // the pill's logo and its words; the card
    Button helpSmall, helpRound, helpStop, helpYes;  // the pill's OK and its round Stop, and the card's Stop and OK
    Talk talkHelp;                                   // the white wave while it listens
    std::wstring saidKey, askedKey;                  // what is on helpSaid and on helpCard
    float helpCardH = 88;                            // of the card as it is painted
    std::wstring onChat;                      // who WhatsApp's pill says, as it was painted
    CallApp signedApp{};                 // of the call whose logo the circle has
    float endIn = 0;                     // how far the middle of noteEnd is from the pill's right end
    float nameEndIn = 0;                 // and the end of a meeting's name, on noteMark
    Frame signed_;                       // what noteSign was painted from
    std::vector<uint32_t> shotPixels;
    int shotSide = 0;
    unsigned shotId = 0;
    ShapeVisual speck{ nullptr };        // the dot of the microphone and the camera
    CompositionRoundedRectangleGeometry speckShape{ nullptr };
    CompositionColorBrush speckInk{ nullptr };
    int menuDrawn = -1;                  // what is on their surfaces
    ContainerVisual lower{ nullptr }, words{ nullptr };
    Fade titleText, artistText, nowText, nextText, lineText;
    Button seek, knob;                   // the large player's time bar with its two times, and the dot on it
    Img over, tag;                      // over the bar with the mouse on it; the label with the time there
    ContainerVisual above{ nullptr };    // the label's: as the card, but over everything on it
    float pointed = 0;                   // the mouse's place on the bar, and its time: kept while they fade away
    std::wstring said;
    bool barLit = false;
    Button big[5], mini[4];              // big: prev, pause, play, next, mic. mini: mic, pause, play, next
    Button shuf, rep, plus, check;       // "+" and check share one place
    Img head, question;                   // question: its lines, or a finished one's answer
    Button go, row[4];
    Button pillOk, topPinned, rowOks[4], rowPins[4];   // a finished one's OK in the pill and on the rows, and the pins
    Img pinMark;                          // the small pin after a pinned one's name in the pill
    Button answer[2];                     // Deny and Allow: pic[0] the capsule, pic[1] the same with its word grown
    Img limit;                            // Claude's limits, the card's last row
    Img mark, project, status;           // Claude's slim pill
    Img tally;                            // and on it the two limits, a ring and a number each
    Img headWord, rowBlue[4], orbit[2];  // the other blue of a session at work: see Part. orbit: the circle's ring, on glyph's pictures
    Button glyph, badge;                 // what sits on the circle
    std::vector<Button*> buttons;        // every one of the above, for the mouse
    // From the first time the mouse is on a button the pictures are painted grown as well. Not before: where a surface
    // lands in the atlas changes its rounding by a few levels, and without a mouse nothing may differ by one.
    bool hovered = false;
    int sizes() const { return hovered ? 2 : 1; }
    Img coverLarge, coverSlim;
    SpriteVisual coverView{ nullptr };
    ShapeVisual bars{ nullptr };
    CompositionRoundedRectangleGeometry barShape[6]{ { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr } };
    CompositionLinearGradientBrush barColour{ nullptr };
    CompositionColorGradientStop barTop{ nullptr }, barFoot{ nullptr };

    // what is on the surfaces now
    unsigned version = 0, coverDrawn = 0, coverId = 0;
    std::wstring onLines[4];                // title, artist, line, next line
    std::vector<Session> onCard;    // and the card
    Limits onLimits;
    std::shared_ptr<const std::vector<uint32_t>> pixels = std::make_shared<std::vector<uint32_t>>();   // the cover's
    UINT32 pixelW = 0, pixelH = 0;
    Content now_;
    float titleW = 0, stateW = 0, nameW = 0, claudeH = 200, rowsTop = 83;
    float tallyTake = 0;                  // what the limits take of the slim pill, the 12 to the state word with them; 0: none known
    bool pillDone = false, pillPinned = false;   // of the one in the slim pill
    CardTop cardsTop;                     // of the card as it is painted
    float across = 0;                     // as phase, sideways: the fraction of a pixel the circle's pictures are painted with
    float circleX = 0;                    // where the circle's box is, px: no whole pixel
    winrt::Windows::System::DispatcherQueueTimer still{ nullptr };   // fires once the circle has lain still
    winrt::Windows::System::DispatcherQueueTimer quiet{ nullptr };   // fires 5 s after a painting: the caches are emptied
    winrt::Windows::System::DispatcherQueueTimer rest{ nullptr };    // fires 5 s after the last painting: freeze()
    std::vector<Img*> pictures;           // every one that has a surface
    std::vector<Group*> groups;
    struct Still { Img* picture; com_ptr<IDXGISwapChain1> chain; ICompositionSurface frame{ nullptr }; };
    std::vector<Still> stills;            // of a freeze on its way
    std::vector<Img*> held;               // without a surface, showing what a swap chain was last given
    int freezing = 0;                     // how far a freeze on its way has come: 1 presented, 2 shown
    bool stale = false;                   // a painting was left out, for want of a device
    bool singing = false;                 // the lyric lines go on
    bool atRest = false;                  // only the line is shown
    uint32_t ringColour = 0;
    bool sparkWas = false;
    std::wstring timesKey, rowKey[4];
    bool micGreen = false;
    int drawnSigns = -1;                  // what the signs' pictures show: shuffle on, loop on, loop one, mic on
    Frame shaped;                         // the frame the outline was built from
    bool haveShape = false;

    // ---------- setting up ----------
    void start(HWND hwnd) {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        const DispatcherQueueOptions options{ sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
        check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue))));
        c = Compositor();
        if (hwnd) check_hresult(c.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>()->CreateDesktopWindowTarget(
            hwnd, TRUE, reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(winrt::put_abi(target))));

        D2D1_FACTORY_OPTIONS fo{};
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo, d2f.put_void()));
        wake();   // the drawing's device, for the first time
        fonts();
        blur = c.CreateEffectFactory(winrt::make<BlurEffect>().as<winrt::Windows::Graphics::Effects::IGraphicsEffect>(), { L"blur.BlurAmount" });
        build();
        still = queue.DispatcherQueue().CreateTimer();
        still.IsRepeating(false);
        still.Interval(std::chrono::milliseconds(100));
        still.Tick([this](auto&&, auto&&) { settle(); });
        quiet = queue.DispatcherQueue().CreateTimer();
        quiet.IsRepeating(false);
        quiet.Interval(std::chrono::seconds(5));
        quiet.Tick([this](auto&&, auto&&) { giveBack(); });
        rest = queue.DispatcherQueue().CreateTimer();
        rest.IsRepeating(false);
        rest.Tick([this](auto&&, auto&&) { freeze(); });
    }

    // The circle has come to rest: its pictures are painted once for the fraction of a pixel it lies on, and its node
    // goes on the whole pixel. A frame at rest may be the last one for minutes, so no frame can be waited for.
    void settle() {
        const float left = circleX - std::floor(circleX);
        if (left == across) return;
        across = left;
        circle.node.Offset({ circleX - across, circle.node.Offset().y, 0 });
        if (!gfx) {   // frozen: a circle that is seen is painted anew where it lies now, one that is not when it is shown
            if (!circle.on) { circle.lost = true; return; }
            try { wake(); } catch (...) { d2d = nullptr, d3d = nullptr, circle.lost = true; return; }
        }
        glyphPicture();
        badgePicture();
        chatSignPicture();
        if (!signKey.empty()) noteSignPicture();
        trim();
    }

    // Direct2D on d3d, and the compositor's surfaces on that
    void graphics() {
        check_hresult(d2f->CreateDevice(d3d.as<IDXGIDevice>().get(), d2d.put()));
        check_hresult(c.as<ABI::Windows::UI::Composition::ICompositorInterop>()->CreateGraphicsDevice(d2d.get(),
            reinterpret_cast<ABI::Windows::UI::Composition::ICompositionGraphicsDevice**>(winrt::put_abi(gfx))));
        gfx.RenderingDeviceReplaced([this](auto&&, auto&&) { dirty = true; });
    }

    // Nothing but the line: no pill, no card, no circle, no spark. None of it is on a surface.
    static bool lineAlone(const Frame& f) {
        for (const Layer* l : { &f.largeMusic, &f.largeClaude, &f.largeMenu, &f.largeNote, &f.largeHelp, &f.today, &f.slimMusic, &f.slimClaude, &f.slimNone, &f.slimChat, &f.slimNote, &f.slimVoice, &f.slimHelp, &f.largeChat })
            if (l->opacity > .01f) return false;
        return f.look == Look::Strip && f.h <= 14 && f.split <= .15f && f.spark >= .9f;
    }
    void wake() {
        check_hresult(makeD3d());
        graphics();
    }

    // ---------- at rest ----------
    // 5 s after the last painting the drawing's device goes altogether, whatever is shown: 4 to 8 MB (bench). What can
    // be seen is first copied, not drawn anew, into a swap chain of each picture's size, and the screen keeps that frame
    // when the chain and the device are gone. Three steps of `rest`, so that no refresh finds a
    // picture empty. What needs no painting goes on: the wave, the buttons' looks, moves, fades. The first painting
    // brings the device back and every picture with it: about 6 ms of draw() and 27 more in the message loop that
    // hands the frame on (measured off screen).
    void restIn(std::chrono::milliseconds wait) { rest.Stop(), rest.Interval(wait), rest.Start(); }

    void freeze() {
        if (inMotion || singing) return restIn(kRest);   // not amid a motion, nor between two lyric lines
        // the screen shows the chains' frames by now; or all is let go already, and only what has left the screen since is
        // still to be dropped
        if (freezing == 2 || !gfx) return release();
        if (freezing == 1) for (Still& t : stills) t.picture->brush.Surface(t.frame);
        else if (!present()) return stills.clear();   // no chain: all stays as it was, until after the next painting
        ++freezing;
        restIn(kTaken);
    }

    // The group a picture hangs in. The cover's two hang nowhere (art's sprite shows the one or the other), and the
    // spark's light in none.
    Group* groupOf(const Img& i) {
        if (&i == &coverSlim || &i == &coverLarge) return &art;
        for (auto v = i.v.Parent(); v; v = v.Parent()) {
            if (v == above) return &lg;
            for (Group* g : groups) if (v == g->content) return g;
        }
        return nullptr;
    }

    // A swap chain with each picture that can be seen now in it, presented; no visual shows one yet. false: one could
    // not be had.
    bool present() {
        for (Group* g : groups) g->was = g->on;
        com_ptr<IDXGIAdapter> adapter;
        com_ptr<IDXGIFactory2> factory;
        if (FAILED(d3d.as<IDXGIDevice>()->GetAdapter(adapter.put())) || FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void())))
            return false;
        const auto interop = c.as<ABI::Windows::UI::Composition::ICompositorInterop>();
        for (Img* i : pictures) {
            if (const Group* g = groupOf(*i); !g || !g->on) continue;   // dropped when all is let go
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = i->w, desc.Height = i->h, desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM, desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, desc.BufferCount = 2;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
            Still t{ i };
            com_ptr<ID3D11Texture2D> buffer;
            if (FAILED(factory->CreateSwapChainForComposition(d3d.get(), &desc, nullptr, t.chain.put())) ||
                FAILED(t.chain->GetBuffer(0, __uuidof(ID3D11Texture2D), buffer.put_void())) ||
                FAILED(i->surface.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop2>()->CopySurface(buffer.get(), 0, 0, nullptr)) ||
                FAILED(interop->CreateCompositionSurfaceForSwapChain(t.chain.get(),
                    reinterpret_cast<ABI::Windows::UI::Composition::ICompositionSurface**>(winrt::put_abi(t.frame)))) ||
                FAILED(t.chain->Present(0, 0))) return false;
            stills.push_back(std::move(t));
        }
        return true;
    }

    // a picture that is not to be seen: without the device it has nothing
    void drop(Img* i) {
        i->brush.Surface(nullptr);
        if (Group* g = groupOf(*i)) g->lost = true;
    }
    // the chains, the surfaces, the compositor's graphics device, Direct2D and Direct3D
    void release() {
        std::erase_if(held, [](const Img* i) { return i->surface != nullptr; });   // painted again since it was frozen
        for (const Still& t : stills) held.push_back(t.picture);
        for (Img* i : pictures) {
            if (std::none_of(stills.begin(), stills.end(), [i](const Still& t) { return t.picture == i; })) drop(i);
            i->surface = nullptr;
        }
        std::erase_if(held, [this](Img* i) {   // gone from the screen since it was copied, or since an earlier freeze
            if (const Group* g = groupOf(*i); g && g->on) return false;
            drop(i);
            return true;
        });
        pictures.clear(), stills.clear();
        gfx = nullptr, d2d = nullptr, d3d = nullptr;
        freezing = 0;
        giveHeaps();
    }
    // a freeze on its way is broken off: the surfaces and the device are all there still
    void unfreeze() {
        if (freezing == 2) for (Still& t : stills) t.picture->brush.Surface(t.picture->surface);
        stills.clear();
        freezing = 0;
        restIn(kRest);
    }
    // The device again, and every picture painted anew by the frame that follows at once: no refresh sees anything between
    void thaw() {
        if (!gfx) wake();
        for (Img* i : held) if (!i->surface) i->brush.Surface(nullptr);
        held.clear();
        for (Group* g : groups) g->lost = false;
        stale = false;
        dirty = true;
    }

    // after painting
    void trim() {
        if (!d3d) return;   // released: the circle's timer can still come
        d3d.as<IDXGIDevice3>()->Trim();
        if (!quiet.IsRunning()) quiet.Start();   // not anew: a lyric line is painted every few seconds, all song long
        restIn(kRest);                           // anew: after the last painting
    }
    // Trim right after painting gives back little: Direct2D keeps its caches of glyphs and shapes, and Direct3D frees
    // later than it is asked to. So once more 5 s after a painting, the caches too. What is painted next makes them
    // anew: the next whole repaint then takes some 10 ms longer (measured off screen).
    void giveBack() {
        if (inMotion) { quiet.Start(); return; }   // not amid a motion: the next time round
        ++emptyings;
        if (d3d) {
            d2d->ClearResources(0);
            d3d.as<IDXGIDevice3>()->Trim();
        }
        giveHeaps();
    }
    // the heaps too: what was freed there is given back instead of kept for next time
    static void giveHeaps() {
        HEAP_OPTIMIZE_RESOURCES_INFORMATION heaps{ HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION, 0 };
        HeapSetInformation(nullptr, HeapOptimizeResources, &heaps, sizeof heaps);
    }

    HRESULT makeD3d() {
        // no worker threads of WARP's own: with them, and a stack and caches for each, the island held several MB more.
        // It draws on the one thread that calls it.
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
        return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr);
    }
    void device() {   // a new one, after the old was lost
        d3d = nullptr;
        d2d = nullptr;
        check_hresult(makeD3d());
        check_hresult(d2f->CreateDevice(d3d.as<IDXGIDevice>().get(), d2d.put()));
    }

    void fonts() {
        check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory6), (IUnknown**)dw.put()));
        const HRSRC res = FindResourceW(nullptr, L"INTER", RT_RCDATA);
        if (!res) winrt::throw_last_error();
        const void* data = LockResource(LoadResource(nullptr, res));
        check_hresult(dw->CreateInMemoryFontFileLoader(loader.put()));
        check_hresult(dw->RegisterFontFileLoader(loader.get()));
        com_ptr<IDWriteFontFile> file;
        // an owner object means the loader reads the resource where it is instead of copying it
        check_hresult(loader->CreateInMemoryFontFileReference(dw.get(), data, SizeofResource(nullptr, res), dw.get(), file.put()));
        com_ptr<IDWriteFontSetBuilder1> builder;
        com_ptr<IDWriteFontSet> set;
        com_ptr<IDWriteFontCollection2> collection;
        check_hresult(dw->CreateFontSetBuilder(builder.put()));
        check_hresult(builder->AddFontFile(file.get()));
        check_hresult(builder->CreateFontSet(set.put()));
        check_hresult(dw->CreateFontCollectionFromFontSet(set.get(), DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, collection.put()));
        com_ptr<IDWriteFontFamily2> family;
        com_ptr<IDWriteLocalizedStrings> names;
        check_hresult(collection->GetFontFamily(0, family.put()));
        check_hresult(family->GetFamilyNames(names.put()));
        wchar_t familyName[128];
        check_hresult(names->GetString(0, familyName, 128));
        com_ptr<IDWriteFont> font;
        com_ptr<IDWriteFontFace> face;
        check_hresult(family.as<IDWriteFontFamily>()->GetFont(0, font.put()));
        check_hresult(font->CreateFontFace(face.put()));
        DWRITE_FONT_METRICS m;
        face->GetMetrics(&m);
        const float ascent = (float)m.ascent / m.designUnitsPerEm, descent = (float)m.descent / m.designUnitsPerEm;

        auto style = [&](float size, float weight, float opsz, float line, float spacing = 0) {
            Style st;
            st.size = size;
            st.spacing = spacing;
            st.baseline = (line - (ascent + descent) * size) / 2 + ascent * size;
            const DWRITE_FONT_AXIS_VALUE axes[] = { { DWRITE_FONT_AXIS_TAG_WEIGHT, weight }, { DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, opsz } };
            check_hresult(dw->CreateTextFormat(familyName, collection.get(), axes, 2, size, L"en-us", st.format.put()));
            st.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            st.format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, st.baseline);
            return st;
        };
        title = style(16.46f, 600, 17, 20.575f, .1f);
        sub = style(16.46f, 400, 17, 23);
        lyric = style(14.5f, 500, 17, 20.3f);
        name = style(14.5f, 600, 17, 20.3f);
        small_ = style(12.6f, 400, 17, 15.75f);
        strong = style(12.6f, 600, 17, 15.75f);
        ask = style(14.5f, 400, 17, 19);
        time = style(11.62f, 400, 14, 16.27f);
        bubble = style(12, 600, 14, 16.27f);
        huge = style(34, 600, 28, 40);
        ring11 = style(11, 600, 14, 15);
        ten = style(10, 600, 14, 14);
        degrees = style(28, 600, 28, 34);
        spoken = style(16.46f, 500, 17, 23);
        percent = style(14.53f, 600, 17, 20.3f);
        // the drawing's "100%" is 38.3 wide: the letters' own side bearings come on top of that
        percent = style(14.53f * 39.5f / textWidth(L"100%", percent), 600, 17, 20.3f);
        check_hresult(dw->CreateCustomRenderingParams(1.8f, .5f, 1.f, 0, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_GRID_FIT_MODE_ENABLED, textParams.put()));
    }

    Img img(ContainerVisual const& parent = nullptr) {
        Img i;
        i.v = c.CreateSpriteVisual();
        i.brush = c.CreateSurfaceBrush();
        i.brush.Stretch(CompositionStretch::None);
        i.brush.HorizontalAlignmentRatio(0);
        i.brush.VerticalAlignmentRatio(0);
        i.v.Brush(i.brush);
        if (parent) parent.Children().InsertAtTop(i.v);
        return i;
    }

    Fade fade(ContainerVisual const& parent) {
        Fade f;
        f.img = img(parent);
        f.ramp = c.CreateLinearGradientBrush();
        f.ramp.MappingMode(CompositionMappingMode::Absolute);
        for (int i = 0; i < 4; i++) {
            f.stop[i] = c.CreateColorGradientStop(i / 3.f, rgba(0xffffff, i == 3 ? 0.f : 1.f));
            f.ramp.ColorStops().Append(f.stop[i]);
        }
        auto mask = c.CreateMaskBrush();
        mask.Source(f.img.brush);
        mask.Mask(f.ramp);
        f.img.v.Brush(mask);
        return f;
    }

    void button(Button& b, Control is, ContainerVisual const& parent) {
        b.is = is;
        b.node = c.CreateContainerVisual();
        parent.Children().InsertAtTop(b.node);
        for (Img& p : b.pic) p = img(b.node);
        b.pic[1].v.IsVisible(false);
        buttons.push_back(&b);
    }

    // Its colour changes without its pictures being painted again.
    void tinted(Button& b) {
        b.ink = c.CreateColorBrush(rgba(b.colour));
        for (Img& p : b.pic) {
            auto mask = c.CreateMaskBrush();
            mask.Source(b.ink);
            mask.Mask(p.brush);
            p.v.Brush(mask);
        }
    }
    // over 150 ms, on CSS's "ease"
    void colour(Button& b, uint32_t to) {
        if (to == b.colour) return;
        b.colour = to;
        auto a = c.CreateColorKeyFrameAnimation();
        a.InsertKeyFrame(1, rgba(to), c.CreateCubicBezierEasingFunction({ .25f, .1f }, { .25f, 1 }));
        a.InterpolationColorSpace(CompositionColorSpace::Rgb);
        a.Duration(std::chrono::milliseconds(150));
        b.ink.StartAnimation(L"Color", a);
    }

    Group group(ContainerVisual const& parent) {
        Group g;
        g.node = c.CreateContainerVisual();
        g.content = c.CreateContainerVisual();
        g.node.Children().InsertAtTop(g.content);
        g.source = c.CreateVisualSurface();
        g.source.SourceVisual(g.content);
        sources.push_back(g.source);
        auto picture = c.CreateSurfaceBrush(g.source);
        picture.Stretch(CompositionStretch::None);
        picture.HorizontalAlignmentRatio(0);
        picture.VerticalAlignmentRatio(0);
        g.brush = blur.CreateBrush();
        g.brush.SetSourceParameter(L"src", picture);
        g.soft = c.CreateSpriteVisual();
        g.soft.Brush(g.brush);
        g.node.IsVisible(false);
        parent.Children().InsertAtTop(g.node);
        return g;
    }

    CompositionSpriteShape filled(ShapeVisual const& visual, CompositionGeometry const& g, CompositionBrush const& brush) {
        auto shape = c.CreateSpriteShape(g);
        shape.FillBrush(brush);
        visual.Shapes().Append(shape);
        return shape;
    }

    void build() {
        root = c.CreateContainerVisual();
        root.RelativeSizeAdjustment({ 1, 1 });
        if (target) target.Root(root);
        stage = c.CreateContainerVisual();
        stage.RelativeOffsetAdjustment({ .5f, 0, 0 });   // follows the window's middle however it is resized
        root.Children().InsertAtTop(stage);

        outline = c.CreatePathGeometry();
        caster = c.CreateSpriteVisual();
        shadow = c.CreateDropShadow();
        shadow.Color(rgba(0, .42f));
        caster.Shadow(shadow);
        stage.Children().InsertAtTop(caster);
        fill = c.CreateShapeVisual();
        filled(fill, outline, c.CreateColorBrush(rgba(0)));
        stage.Children().InsertAtTop(fill);
        shadowMask = c.CreateVisualSurface();
        shadowMask.SourceVisual(fill);
        shadow.Mask(c.CreateSurfaceBrush(shadowMask));

        inside = c.CreateContainerVisual();   // everything on the island is cut to its outline
        inside.Clip(c.CreateGeometricClip(outline));
        stage.Children().InsertAtTop(inside);

        lg = group(inside); cg = group(inside); sm = group(inside); cl = group(inside); sn = group(inside); sw = group(inside);
        nt = group(inside); nl = group(inside); vw = group(inside); hs = group(inside); hl = group(inside); tc = group(inside); mc = group(inside);
        art = group(inside); wave = group(inside); circle = group(inside);
        mg = group(inside);
        groups = { &lg, &cg, &sm, &cl, &sn, &sw, &nt, &nl, &vw, &hs, &hl, &tc, &mc, &art, &wave, &circle, &mg };
        above = c.CreateContainerVisual();
        inside.Children().InsertAtTop(above);
        tag = img(above);
        tag.v.Opacity(0);
        speck = c.CreateShapeVisual();
        speckShape = c.CreateRoundedRectangleGeometry();
        speckInk = c.CreateColorBrush(rgba(kOrange));
        filled(speck, speckShape, speckInk);
        inside.Children().InsertAtTop(speck);
        noteMark = img(nt.content);
        noteEnd = img(nt.content);
        noteCard = img(nl.content);
        button(noteMain, Control::NoteMain, nl.content);
        button(noteStop, Control::NoteStop, nl.content);
        button(callNo, Control::Decline, nl.content);
        button(callYes, Control::Accept, nl.content);
        button(callMic, Control::CallMute, nl.content);
        button(callEnd, Control::HangUp, nl.content);
        button(timerWord, Control::None, mg.content);
        for (int i = 0; i < kChoices; i++) button(choice[i], (Control)((int)Control::Size80 + i), mg.content);
        button(sizeWord, Control::None, mg.content);
        button(screenWord, Control::None, mg.content);
        button(keysBack, Control::Back, mg.content);
        for (int i = 0; i < kKeys; i++) {
            button(keyWord[i], Control::None, mg.content);
            button(keyGet[i], (Control)((int)Control::Get0 + i), mg.content);
            button(keyDo[i], (Control)((int)Control::Do0 + i), mg.content);
        }

        titleText = fade(lg.content);
        artistText = fade(lg.content);
        words = c.CreateContainerVisual();
        lg.content.Children().InsertAtTop(words);
        nowText = fade(words);
        nextText = fade(words);
        lower = c.CreateContainerVisual();
        lg.content.Children().InsertAtTop(lower);
        using C = Control;
        button(seek, C::Seek, lower);
        over = img(seek.node);
        over.v.Opacity(0);
        const C largeOnes[5] = { C::Prev, C::Toggle, C::Toggle, C::Next, C::Mode }, slimOnes[4] = { C::Mode, C::Toggle, C::Toggle, C::Next };
        for (int i = 0; i < 5; i++) button(big[i], largeOnes[i], i < 4 ? lower : lg.content);   // the microphone stays put
        button(knob, C::Seek, lower);
        button(shuf, C::Shuffle, lower);
        button(rep, C::Loop, lower);
        button(plus, C::Save, lg.content);
        button(check, C::Save, lg.content);

        head = img(cg.content);
        headWord = img(cg.content);
        button(go, C::Open, cg.content);
        question = img(cg.content);
        for (int i = 0; i < 4; i++) button(row[i], (C)((int)C::Row0 + i), cg.content), rowBlue[i] = img(row[i].node);
        for (int i = 0; i < 4; i++) button(rowOks[i], (C)((int)C::Ok0 + i), cg.content), button(rowPins[i], (C)((int)C::Pin0 + i), cg.content);
        button(topPinned, C::Pin, cg.content);
        button(answer[0], C::Deny, cg.content);
        button(answer[1], C::Allow, cg.content);
        limit = img(cg.content);

        lineText = fade(sm.content);
        for (int i = 0; i < 4; i++) button(mini[i], slimOnes[i], sm.content);
        for (Button* b : { &shuf, &rep, &big[4], &mini[0] }) tinted(*b);
        mark = img(cl.content);
        project = img(cl.content);
        status = img(cl.content);
        tally = img(cl.content);
        pinMark = img(cl.content);
        button(pillOk, C::Ok, cl.content);
        for (Face& a : faces) a.left = img(sn.content), a.right = img(sn.content);
        todayHead = img(tc.content), todayNext = img(tc.content), todayWords = img(tc.content);
        for (int i = 0; i < 4; i++) button(today[i], todayButton(i, false), tc.content), today[i].round = true;
        button(townName, C::Town, tc.content);
        townPage = img(tc.content);
        button(glyph, C::Circle, circle.content);
        for (int g = 0; g < 2; g++) orbit[g] = img(glyph.pic[g].v);
        button(badge, C::Circle, circle.content);
        button(chatSign, C::Circle, circle.content);
        button(noteSign, C::Circle, circle.content);
        const auto talk = [&](Talk& t, int count, ContainerVisual const& parent) {
            const auto white = c.CreateColorBrush(rgba(0xffffff));
            t.v = c.CreateShapeVisual();
            for (int i = 0; i < count; i++) t.bar.push_back(c.CreateRoundedRectangleGeometry()), filled(t.v, t.bar.back(), white);
            parent.Children().InsertAtTop(t.v);
        };
        talk(talkPill, 25, vw.content);
        talk(talkCircle, 5, circle.content);
        talk(talkHelp, 25, hs.content);
        helpMark = img(hs.content);
        helpSaid = img(hs.content);
        button(helpSmall, Control::HelpOk, hs.content);
        button(helpRound, Control::HelpStop, hs.content);
        helpCard = img(hl.content);
        message = img(mc.content);
        button(helpStop, Control::HelpStop, hl.content);
        button(helpYes, Control::HelpOk, hl.content);
        chatMark = img(sw.content);
        chatName = img(sw.content);
        chatState = img(sw.content);

        coverLarge = img();
        coverSlim = img();
        coverView = c.CreateSpriteVisual();
        art.content.Children().InsertAtTop(coverView);

        bars = c.CreateShapeVisual();
        barColour = c.CreateLinearGradientBrush();
        barColour.MappingMode(CompositionMappingMode::Absolute);
        barTop = c.CreateColorGradientStop(0, rgba(0xffffff));
        barFoot = c.CreateColorGradientStop(1, rgba(0xffffff));
        barColour.ColorStops().Append(barTop);
        barColour.ColorStops().Append(barFoot);
        for (auto& g : barShape) {
            g = c.CreateRoundedRectangleGeometry();
            filled(bars, g, barColour);
        }
        wave.content.Children().InsertAtTop(bars);

        light = c.CreateShapeVisual();
        ring = c.CreatePathGeometry();
        ringShape = filled(light, ring, c.CreateColorBrush(rgba(0x3e3e3e)));
        inside.Children().InsertAtTop(light);
        spark = img(stage);   // not cut to the outline: its glow reaches past it
        size();
    }

    // everything that depends on the scale alone
    void size() {
        phase = kRestTop * s - std::floor(kRestTop * s);
        half = (int)std::ceil(260 * s);
        tall = (int)std::ceil(630 * s);   // the menu with the made-up choices and the monitors' row, and its shadow
        const float2 whole{ 2.f * half, (float)tall };
        stage.Offset({ (float)-half, 0, 0 });
        stage.Size(whole);
        inside.Size(whole);
        speck.Size(whole);
        fill.Size(whole);
        talkPill.v.Size(whole);
        talkCircle.v.Size(whole);
        talkHelp.v.Size(whole);
        light.Size(whole);
        caster.Size(whole);
        shadowMask.SourceSize(whole);
        shadow.Offset({ 0, 4 * s, 0 });
        shadow.BlurRadius(36 * s);   // as soft as CSS's 24 px: there the number is two sigmas of the blur, here three
        haveShape = false;
        dirty = true;
    }

    // ---------- drawing on surfaces ----------
    // draw(dc): dc works in DIP, moved by `place` so that callers may use their own coordinates
    template <class F> void paint(Img& i, int w, int h, D2D1_MATRIX_3X2_F place, F draw) {
        if (!gfx) { stale = true; return; }   // let go: the frame is drawn once more, on a new device (frame)
        if (freezing) unfreeze();
        w = std::clamp(w, 1, 16000);
        h = std::clamp(h, 1, 4000);
        if (!i.surface) {
            i.surface = gfx.CreateDrawingSurface({ (float)w, (float)h }, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
            i.brush.Surface(i.surface);
            pictures.push_back(&i);
        } else if (w != i.w || h != i.h) i.surface.Resize({ w, h });
        i.w = w;
        i.h = h;
        auto interop = i.surface.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop>();
        com_ptr<ID2D1DeviceContext> dc;
        POINT at{};
        const HRESULT hr = interop->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &at);
        if (FAILED(hr)) {   // a lost device: make a new one, then RenderingDeviceReplaced redraws everything
            device();
            check_hresult(gfx.as<ABI::Windows::UI::Composition::ICompositionGraphicsDeviceInterop>()->SetRenderingDevice(d2d.get()));
            dirty = true;
            return;
        }
        dc->SetDpi(96, 96);
        dc->SetTransform(Matrix3x2F::Identity());
        dc->PushAxisAlignedClip(D2D1::RectF((float)at.x, (float)at.y, (float)at.x + w, (float)at.y + h), D2D1_ANTIALIAS_MODE_ALIASED);
        dc->Clear(D2D1::ColorF(0, 0.f));
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        dc->SetTextRenderingParams(textParams.get());
        dc->SetTransform(*static_cast<Matrix3x2F*>(&place) * Matrix3x2F::Translation((float)at.x, (float)at.y));
        draw(dc.get());
        dc->SetTransform(Matrix3x2F::Identity());
        dc->PopAxisAlignedClip();
        check_hresult(interop->EndDraw());
        painted = true;
        ++surfaces;
    }

    Matrix3x2F scaled(float ox, float oy) const { return Matrix3x2F::Scale(s, s) * Matrix3x2F::Translation(ox, oy); }
    // what is drawn from here on is k times as large, around (x, y)
    static void zoom(ID2D1DeviceContext* dc, float k, float x = 0, float y = 0) {
        D2D1_MATRIX_3X2_F t;
        dc->GetTransform(&t);
        dc->SetTransform(Matrix3x2F::Scale(k, k, { x, y }) * *static_cast<Matrix3x2F*>(&t));
    }

    // An element at a fixed place in its group, pixel for pixel: draw() uses the group's DIP coordinates.
    template <class F> void put(Img& i, float x, float y, float w, float h, F draw) {
        const float ox = std::floor(x * s), oy = std::floor(y * s + phase);
        const int pw = (int)(std::ceil((x + w) * s) - ox), ph = (int)(std::ceil((y + h) * s + phase) - oy);
        paint(i, pw, ph, scaled(-ox, phase - oy), draw);
        i.v.Size({ (float)pw, (float)ph });
        i.v.Offset({ ox, oy, 0 });
    }
    // An element that moves as a whole: draw() works around its own centre; centre() places it.
    template <class F> void sprite(Img& i, float w, float h, F draw) {
        const int pw = (int)std::ceil(w * s / 2) * 2 + 2, ph = (int)std::ceil(h * s / 2) * 2 + 2;
        paint(i, pw, ph, scaled(pw / 2.f, ph / 2.f), draw);
        i.v.Size({ (float)pw, (float)ph });
        i.v.CenterPoint({ pw / 2.f, ph / 2.f, 0 });
    }
    void centre(Img& i, float cx, float cy) { i.v.Offset({ std::round(cx * s - i.w / 2.f), std::round(cy * s + phase - i.h / 2.f), 0 }); }
    void centre(Button& b, float cx, float cy) {
        for (Img& p : b.pic) centre(p, cx, cy);
        b.node.CenterPoint({ std::round(cx * s), std::round(cy * s + phase), 0 });
    }
    static void opacity(Button& b, float a) { for (Img& p : b.pic) p.v.Opacity(a); }
    // What sits on the circle, at rest and grown, both about the circle's middle.
    template <class F> void onTheCircle(Button& b, float side, F draw) {
        for (int g = 0; g < sizes(); g++) {
            const onCircle::Patch p = onCircle::patch(s, across, phase, side, g ? kGrown : 1);
            paint(b.pic[g], p.width, p.height, p.place, draw);
            b.pic[g].v.Size({ (float)p.width, (float)p.height });
            b.pic[g].v.Offset({ p.left, p.top, 0 });
        }
        b.node.CenterPoint({ onCircle::kMid * s + across, onCircle::kMid * s + phase, 0 });
    }
    // the ring on a child of the logo's picture: it grows, steps back and fades with that, and pulsates alone
    void glyphPicture() {
        onTheCircle(glyph, shape::kPill, [&](ID2D1DeviceContext* dc) { onCircle::logo(dc); });
        for (int g = 0; g < sizes(); g++) {
            const onCircle::Patch p = onCircle::patch(s, across, phase, shape::kPill, g ? kGrown : 1);
            paint(orbit[g], p.width, p.height, p.place, [&](ID2D1DeviceContext* dc) { onCircle::band(dc, ringColour); });
            orbit[g].v.Size({ (float)p.width, (float)p.height });
        }
    }
    void badgePicture() {
        onTheCircle(badge, 22, [&](ID2D1DeviceContext* dc) { onCircle::cover(dc, d2f.get(), *pixels, { pixelW, pixelH }, 7.35f, 22, 5.5f); });
    }
    void chatSignPicture() {
        onTheCircle(chatSign, shape::kPill, [&](ID2D1DeviceContext* dc) { onCircle::chat(dc); });
    }

    // ---------- WhatsApp's own pill, laid out as Claude's: logo, name, and its news where Claude's state is ----------
    void chatLogo(ID2D1DeviceContext* dc) { svg(dc, 10, 8.35f, 20, 20, "20 20", whatsapp()); }
    // the name is who wrote, or with none known "WhatsApp"; the room for it is what the widest pill has
    static std::wstring chatWords(const std::wstring& who) { return who.empty() ? L"WhatsApp" : oneLine(who); }
    float chatRoom() const { return kChatPillMost - 38 - 12 - chatStateW - 14; }
    void chatWho(ID2D1DeviceContext* dc, const std::wstring& who = {}) {
        trimmed(dc, chatWords(who), name, 38, 8.2f + name.baseline, chatRoom(), 0xffffff);
    }
    // x: the words' left end; top: of their line
    void chatNews(ID2D1DeviceContext* dc, float x, float top) { html(dc, L"New message", name, x, top + name.baseline, kChatGreen); }
    // The name is painted when it is another one (frame); the rest is always the same: painted once, and again when
    // everything is.
    void chatNamePicture() {
        const float w = std::min(textWidth(chatWords(onChat), name), chatRoom());
        put(chatName, 38, 0, w + 2, 36.7f, [&](ID2D1DeviceContext* dc) { chatWho(dc, onChat); });
    }
    void chatPictures() {
        chatStateW = textWidth(L"New message", name);
        put(chatMark, 10, 8.35f, 20, 20, [&](ID2D1DeviceContext* dc) { chatLogo(dc); });
        chatNamePicture();
        sprite(chatState, chatStateW + 2, 22, [&](ID2D1DeviceContext* dc) { chatNews(dc, -chatStateW / 2, -10.15f); });
        chatSignPicture();
    }

    // ---------- the message's card: WhatsApp's logo, who wrote and when, and what, in a bubble ----------
    // what was written, wrapped to the widest bubble and cut after `lines` with dots
    com_ptr<IDWriteTextLayout> spokenText(const std::wstring& written, int lines) {
        const float step = std::round(23 * s) / s;   // as the assistant's lines: whole pixels apart
        auto l = layout(oneLine(written), spoken, 368 - 36, lines * step + .5f);
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, step, spoken.baseline);
        ending(l.get(), spoken);
        return l;
    }
    UINT32 spokenLines(const std::wstring& written) {   // all of them, not cut
        DWRITE_TEXT_METRICS m{};
        check_hresult(spokenText(written, 100)->GetMetrics(&m));
        return m.lineCount;
    }
    // what was written, a message a line (whatsapp.h): each one's words and the lines they would take, not cut
    std::vector<std::pair<std::wstring, int>> spokenBubbles(const std::wstring& written) {
        std::vector<std::pair<std::wstring, int>> all;
        for (size_t at = 0, end; at <= written.size(); at = end + 1) {
            end = std::min(written.find(L'\n', at), written.size());
            const std::wstring one = written.substr(at, end - at);
            all.emplace_back(one, (int)spokenLines(one));
        }
        return all;
    }
    void messageCard(const Frame& f, const Content& k) {
        if (f.look != Look::Large || f.front != Front::Chat) return;   // on its way out it keeps what it says
        const std::wstring when = f.chatOld ? k.wrote : L"now";
        const std::wstring key = k.who + L"\n" + when + L"\n" + k.words;
        if (key == messageKey) return;
        messageKey = key;
        const auto bubbles = spokenBubbles(k.words);
        int lines = 0;
        for (const auto& [one, all] : bubbles) lines += std::clamp(all, 1, 4);
        messageH = messageHeight(lines, (int)bubbles.size());
        put(message, 0, 0, kLW, messageH, [&](ID2D1DeviceContext* dc) {
            dc->FillRoundedRectangle({ { 20, 20, 68, 68 }, 13, 13 }, solid(dc, 0x20b15a).get());
            svg(dc, 28, 28, 32, 32, "20 20", whatsapp("#fff"));
            fading(dc, chatWords(k.who), title, 82, row_(dc, 23.5f + title.baseline, -.15f), kLW - 20);
            html(dc, L"WhatsApp, " + when, ask, 82, 45.5f + ask.baseline, 0x9a9a9f);
            float top = 84;
            for (const auto& [one, all] : bubbles) {
                const int shown = std::clamp(all, 1, 4);
                const auto text = spokenText(one, shown);
                DWRITE_TEXT_METRICS m{};
                check_hresult(text->GetMetrics(&m));
                const float right = 20 + (all > 4 ? 368.f : std::min(368.f, std::ceil(m.width) + 36)), bottom = top + 25 + 23.f * shown;
                // corners of 24, the top left one of 6: a second shape fills that corner out
                com_ptr<ID2D1RoundedRectangleGeometry> round, tip;
                check_hresult(d2f->CreateRoundedRectangleGeometry({ { 20, top, right, bottom }, 24, 24 }, round.put()));
                check_hresult(d2f->CreateRoundedRectangleGeometry({ { 20, top, 50, top + 30 }, 6, 6 }, tip.put()));
                ID2D1Geometry* both[] = { round.get(), tip.get() };
                com_ptr<ID2D1GeometryGroup> bubbled;
                check_hresult(d2f->CreateGeometryGroup(D2D1_FILL_MODE_WINDING, both, 2, bubbled.put()));
                dc->FillGeometry(bubbled.get(), solid(dc, 0x1d4833).get());
                dc->DrawTextLayout({ 38, top + 12.5f }, text.get(), solid(dc, 0xffffff).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
                top = bottom + 6;
            }
        });
    }

    com_ptr<IDWriteTextLayout> layout(const std::wstring& text, const Style& st, float width = 100000, float height = 100) {
        com_ptr<IDWriteTextLayout> l;
        check_hresult(dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), st.format.get(), width, height, l.put()));
        if (st.spacing) l.as<IDWriteTextLayout1>()->SetCharacterSpacing(0, st.spacing, 0, { 0, (UINT32)text.size() });
        return l;
    }
    static float widthOf(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    }
    float textWidth(const std::wstring& text, const Style& st) { return widthOf(layout(text, st).get()); }
    void ending(IDWriteTextLayout* l, const Style& st) {   // what does not fit ends in dots
        com_ptr<IDWriteInlineObject> dots;
        check_hresult(dw->CreateEllipsisTrimmingSign(st.format.get(), dots.put()));
        const DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        l->SetTrimming(&trim, dots.get());
    }
    // one line in `room`, on the pixel row html() takes
    void trimmed(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, float room, uint32_t colour) {
        const auto l = layout(str, st, room);
        ending(l.get(), st);
        dc->DrawTextLayout({ x, row_(dc, baseline, -.15f) - st.baseline }, l.get(), solid(dc, colour).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }

    void text(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, uint32_t colour, float a = 1) {
        dc->DrawTextLayout({ x, baseline - st.baseline }, layout(str, st).get(), solid(dc, colour, a).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    // For what is HTML text in the mockup (not SVG): the browser puts its baseline on a pixel row a little above
    // the exact one. The bias is fitted to the mockup's rows at 125 %; times sit lower than words.
    void html(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, uint32_t colour, float a = 1) {
        text(dc, str, st, x, row_(dc, baseline, -.15f), colour, a);
    }
    static float row_(ID2D1DeviceContext* dc, float y, float bias) {
        D2D1_MATRIX_3X2_F t;
        dc->GetTransform(&t);
        return (std::floor(y * t._22 + t._32 + bias) - t._32) / t._22;
    }
    // The mockup's own figure cells: Inter's tabular "1" grows a foot the iPhone's does not have.
    // Fitted to the time style's size; of another size they grow with it.
    static float cell(wchar_t ch) { return ch == L':' ? 3.4f : ch == L'-' ? 4.45f : 7.12f; }
    static float cellsWidth(const std::wstring& str, float size = 11.62f) {
        float w = 0;
        for (wchar_t ch : str) w += cell(ch) * size / 11.62f;
        return w;
    }
    void cells(ID2D1DeviceContext* dc, const std::wstring& str, float x, float baseline, uint32_t colour, float a = 1, const Style* st = nullptr) {
        const Style& of = st ? *st : time;
        for (wchar_t ch : str) {
            const std::wstring one(1, ch);
            const float w = cell(ch) * of.size / 11.62f;
            text(dc, one, of, x + w / 2 - textWidth(one, of) / 2, baseline, colour, a);
            x += w;
        }
    }
    void icon(Button& b, float w, float h, const char* box, const std::string& body) {
        for (int g = 0; g < sizes(); g++) {
            const float k = g ? kGrown : 1, kw = w * k, kh = h * k;
            sprite(b.pic[g], kw, kh, [&](ID2D1DeviceContext* dc) { svg(dc, -kw / 2, -kh / 2, kw, kh, box, body); });
        }
    }
    // an icon that never moves: pixel for pixel at its exact place, and scaled around its own centre
    void iconAt(Button& b, float cx, float cy, float w, float h, const char* box, const std::string& body) {
        for (int g = 0; g < sizes(); g++) {
            Img& i = b.pic[g];
            const float k = g ? kGrown : 1, kw = w * k, kh = h * k;
            put(i, cx - kw / 2 - 1, cy - kh / 2 - 1, kw + 2, kh + 2, [&](ID2D1DeviceContext* dc) { svg(dc, cx - kw / 2, cy - kh / 2, kw, kh, box, body); });
            const float3 at = i.v.Offset();
            i.v.CenterPoint({ cx * s - at.x, cy * s + phase - at.y, 0 });
        }
        b.node.CenterPoint({ cx * s, cy * s + phase, 0 });
    }

    // ---------- what changes only with the content ----------
    void fadeText(Fade& f, const std::wstring& str, const Style& st, float x, float y, float baseline, uint32_t colour) {
        const float w = textWidth(str, st) + 2;
        const int ox = (int)std::floor(x * s), oy = (int)std::floor(y * s + phase);
        const float fx_ = x * s - ox, fy = y * s + phase - oy;
        paint(f.img, (int)std::ceil(std::min(w, 6000.f) * s) + 2, (int)std::ceil(24 * s) + 1, scaled(fx_, fy),
            [&](ID2D1DeviceContext* dc) { text(dc, str, st, 0, baseline, colour); });
        f.img.v.Offset({ (float)ox, (float)oy, 0 });
    }
    // width: of the clip; left: whether the left end fades too (a scrolling title)
    void clip(Fade& f, float width, bool left) {
        const float w = std::max(0.f, width * s);
        f.img.v.Size({ std::ceil(w), std::ceil(24 * s) + 1 });
        f.ramp.StartPoint({ 0, 0 });
        f.ramp.EndPoint({ std::max(1.f, w), 0 });
        f.stop[0].Color(rgba(0xffffff, left ? 0.f : 1.f));
        f.stop[1].Offset(w > 0 ? clamp01(7 * s / w) : 0);
        f.stop[2].Offset(w > 0 ? clamp01(1 - 8 * s / w) : 0);
    }

    void words_(const Content& k) {
        const std::wstring t = oneLine(k.title), a = oneLine(k.artist);
        // each is painted when it says something else: a new artist leaves the title's
        const std::wstring* const now[2] = { &t, &a };
        bool anew[2];
        for (int i = 0; i < 2; i++) {
            anew[i] = dirty || *now[i] != onLines[i];
            if (anew[i]) onLines[i] = *now[i];
        }
        titleW = textWidth(t, title);
        // two copies 28 apart when it has to scroll, so the loop has no seam
        if (anew[0]) {
            const float x = 105.3f, y = 34;
            const int ox = (int)std::floor(x * s), oy = (int)std::floor(y * s + phase);
            const float w = titleW > kVis ? 2 * titleW + 30 : titleW + 2;
            paint(titleText.img, (int)std::ceil(std::min(w, 12000.f) * s) + 2, (int)std::ceil(24 * s) + 1, scaled(x * s - ox, y * s + phase - oy),
                [&](ID2D1DeviceContext* dc) {
                    text(dc, t, title, 0, 17.8f, 0xffffff);
                    if (titleW > kVis) text(dc, t, title, titleW + 28, 17.8f, 0xffffff);
                });
            titleText.img.v.Offset({ (float)ox, (float)oy, 0 });
        }
        clip(titleText, kVis, false);
        if (anew[1]) fadeText(artistText, a, sub, 105.3f, 53, 17.8f, 0x808080);
        clip(artistText, kVis, false);
    }
    // The lyric line's pictures, painted only while the line can be seen: it changes every few seconds, all song long, and
    // nothing is to wake the device for one that is not shown.
    void lines_(const Content& k) {
        const std::wstring l = oneLine(k.line), n = oneLine(k.nextLine);
        if (l != onLines[2]) {
            onLines[2] = l;
            fadeText(nowText, l, title, 23.5f, 97, 18, 0xffffff), clip(nowText, kLW - 48, false);
            fadeText(lineText, l, lyric, 42.8f, 6.35f, 17.27f, 0xffffff);
        }
        if (n != onLines[3]) onLines[3] = n, fadeText(nextText, n, sub, 23.5f, 119, 18, 0x808080), clip(nextText, kLW - 48, false);
    }
    // the player's buttons: no content changes them
    void buttonPictures() {
        const auto prevNext = skip();
        iconAt(big[0], 124, 157.4f, 34, 19.39f, "34 19.39", "<g transform='matrix(-1 0 0 1 34 0)'>" + prevNext + "</g>");
        iconAt(big[1], 204, 157.4f, 22.7f, 30.4f, "22.7 30.4", kPause);
        iconAt(big[2], 204, 157.4f, 28.24f, 31.34f, "26 28.86", kPlay);
        iconAt(big[3], 284, 157.4f, 34, 19.39f, "34 19.39", prevNext);
        icon(knob, 12, 12, "12 12", "<circle cx='6' cy='6' r='6'/>");
        icon(mini[1], 22.7f * .48f, 30.4f * .48f, "22.7 30.4", kPause);
        icon(mini[2], 28.24f * .48f, 31.34f * .48f, "26 28.86", kPlay);
        icon(mini[3], 34 * .48f, 19.39f * .48f, "34 19.39", prevNext);
    }
    // shuffle, loop, the microphone, "+" and check: they change with the state, not with the song
    void signs(int shown) {
        const bool shuffling = shown & 1, looping = shown & 2, one = shown & 4, green = shown & 8;
        iconAt(shuf, 43.2f, 157.4f, 24, 32, "24 32", sign(kShuffle, 2, shuffling));
        iconAt(rep, kLW - 43.2f, 157.4f, 24, 32, "24 32", sign(one ? std::string(kLoop) + kOne : kLoop, 2, looping));
        iconAt(big[4], kLW - 40.6f, 80, 24, 32, "24 32", sign(kMic, 2, green));
        icon(mini[0], 24 * .66f, 32 * .66f, "24 32", sign(kMic, 2.3f, green));
        iconAt(plus, kLW - 82, 55.4f, 24, 32, "24 32", sign(kPlus));
        iconAt(check, kLW - 82, 55.4f, 24, 32, "24 32", sign(kSaved));
    }

    // ---------- the notes: a pill, a card and what lies on the circle ----------
    // a faint ring, and on it what is left, emptying clockwise from the top
    void arc(ID2D1DeviceContext* dc, float cx, float cy, float r, float wide, uint32_t tone, float share) {
        dc->DrawEllipse({ { cx, cy }, r, r }, solid(dc, tone, .3f).get(), wide);
        if (share <= 0) return;
        com_ptr<ID2D1PathGeometry> g;
        com_ptr<ID2D1GeometrySink> sink;
        com_ptr<ID2D1StrokeStyle> ends;
        check_hresult(d2f->CreatePathGeometry(g.put()));
        check_hresult(g->Open(sink.put()));
        const float a = (1 - std::min(share, .999f)) * 6.2831853f;
        sink->BeginFigure({ cx + r * std::sin(a), cy - r * std::cos(a) }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc({ { cx, cy - r }, { r, r }, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, share > .5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL });
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        check_hresult(sink->Close());
        check_hresult(d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, ends.put()));
        dc->DrawGeometry(g.get(), solid(dc, tone).get(), wide, ends.get());
    }
    // one line from x that fades out over its last 16 before `end`
    void fading(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, float end, uint32_t colour = 0xffffff) {
        const D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(colour) }, { 1, D2D1::ColorF(colour, 0.f) } };
        com_ptr<ID2D1GradientStopCollection> set;
        com_ptr<ID2D1LinearGradientBrush> brush;
        check_hresult(dc->CreateGradientStopCollection(stops, 2, set.put()));
        check_hresult(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ end - 16, 0 }, { end, 0 }), set.get(), brush.put()));
        dc->PushAxisAlignedClip({ x, baseline - st.baseline, end, baseline + 8 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        dc->DrawTextLayout({ x, baseline - st.baseline }, layout(str, st).get(), brush.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        dc->PopAxisAlignedClip();
    }
    static std::wstring minutes(int n) { return n > 0 ? L"in " + std::to_wstring(n) + L" min" : L"now"; }
    // from the end of a meeting's name to its pill's end: 12, the time and 14. Always with "in 10 min", its widest, so that
    // no minute changes the pill's width
    float afterName() { return 12 + std::round(textWidth(minutes(10), name)) + 14; }

    // A meeting's calendar and name on a slim pill, whose right end takes `ends`. Faded only where the widest pill has no
    // room for the name: one that fits has its fade behind it. On the time's row, as html() has it
    void meetingName(ID2D1DeviceContext* dc, const std::wstring& meeting, float ends) {
        svg(dc, 11.1f, 8.35f, 20, 20, "24 24", kCalendar);
        const std::wstring named = oneLine(meeting);
        const float needs = textWidth(named, name), room = kMeetingPillMost - 38 - ends;
        fading(dc, named, name, 38, row_(dc, 8.2f + name.baseline, -.15f), 38 + (needs > room ? room : needs + 16));
    }

    // The slim pill: noteMark stays by the left end, noteEnd goes with the right one. Painted when what it says changes.
    void notePill(const Frame& f, const Content& k) {
        const bool call = f.note == NoteKind::Call;
        if (call && k.call.stage == CallStage::Rings) return;   // a ringing call has no pill
        const bool ended = call && k.call.stage == CallStage::Ended;
        const Power& p = k.power;
        const float wide = f.helpTrouble != HelpTrouble::None ? 230.f : 193.f;   // of a trouble's note: the assistant's words are longer
        const std::wstring key = std::to_wstring((int)f.note) + L" " + std::to_wstring((int)f.helpTrouble) + L" " + std::to_wstring(p.percent) + (p.plugged ? L"p" : L"") + (p.saver ? L"s" : L"") + L" " +
            std::to_wstring(f.timerLeft) + (f.timerEnded ? L"e" : L"") + std::to_wstring((int)(f.timerShare * 500)) + L" " +
            std::to_wstring(f.meetingIn) + L" " + std::to_wstring(k.shot) + L" " + std::to_wstring(k.devicePercent) + L" " + k.device +
            std::to_wstring((int)f.trouble) +
            (call ? std::to_wstring((int)k.call.app) + std::to_wstring((int)k.call.stage) + L" " + std::to_wstring(f.callTime) : L"") + L" " + k.meeting;
        if (key == markKey) return;
        markKey = key;
        const bool headphones = f.note == NoteKind::Headphones, meeting = f.note == NoteKind::Meeting;
        if (meeting) nameEndIn = afterName();
        // a call's left end is not painted again for its time
        const int looks = call ? 10 * (int)k.call.app + (int)k.call.stage : -1;
        if (!call || looks != markDrawn) put(noteMark, 0, 0, f.note == NoteKind::Power ? 125.f : f.note == NoteKind::Trouble ? wide : meeting ? kMeetingPillMost : 193.f, 36.7f, [&](ID2D1DeviceContext* dc) {
            switch (f.note) {
                case NoteKind::Power: {   // "82%" ends where the drawing's does, before the battery at 66.7
                    const uint32_t colour = p.plugged ? kGreen : p.saver ? kYellow : kRed;
                    const std::wstring n = p.percent < 0 ? L"" : std::to_wstring(p.percent) + L"%";
                    // on the nearest row, not html()'s, which would lift it off the middle
                    text(dc, n, percent, 63.3f - textWidth(n, percent), row_(dc, 18.35f + .364f * percent.size, .5f), 0xffffff);
                    const D2D1_ROUNDED_RECT body{ { 66.7f, 9.75f, 103.2f, 26.95f }, 5.2f, 5.2f };
                    dc->FillRoundedRectangle(body, solid(dc, colour, .35f).get());
                    com_ptr<ID2D1RoundedRectangleGeometry> g;
                    check_hresult(d2f->CreateRoundedRectangleGeometry(body, g.put()));
                    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), g.get()), nullptr);
                    dc->FillRectangle({ 66.7f, 9.75f, 66.7f + 36.5f * clamp01(p.percent / 100.f), 26.95f }, solid(dc, colour).get());
                    dc->PopLayer();
                    dc->FillRoundedRectangle({ { 104.7f, 15.35f, 106.9f, 21.35f }, 1.1f, 1.1f }, solid(dc, colour, p.percent >= 100 ? 1.f : .35f).get());
                    break;
                }
                case NoteKind::Headphones:
                    svg(dc, 11.1f, 8.35f, 20, 20, "24 24", kHeadphones);
                    fading(dc, oneLine(k.device), name, 38, 8.2f + name.baseline, k.devicePercent < 0 ? 179.f : 152.f);
                    break;
                case NoteKind::Timer:
                    arc(dc, 21.1f, 18.35f, 10.2f, 3, kOrange, f.timerEnded ? 0 : f.timerShare);
                    if (f.timerEnded) html(dc, L"Timer", name, 38, 8.2f + name.baseline, 0xffffff);
                    break;
                case NoteKind::Meeting: meetingName(dc, k.meeting, nameEndIn); break;
                case NoteKind::Shot: shotAt(dc, 9.4f, 6.65f, 23.4f, 5.7f); break;
                case NoteKind::Call:
                    appLogo(dc, k.call.app, 10, 8.35f, 20);
                    if (ended) html(dc, L"Call ended", name, 38, 8.2f + name.baseline, 0xffffff);
                    break;
                case NoteKind::Trouble: case NoteKind::Updated: case NoteKind::Connected: {   // words alone, in the middle
                    const wchar_t* const words = f.note == NoteKind::Updated ? L"Updated to " L"" ISLAND_VERSION
                                                 : f.note == NoteKind::Connected ? L"Calendar connected" : troubleWords(f.trouble, f.helpTrouble);
                    html(dc, words, name, ((f.note == NoteKind::Trouble ? wide : 193.f) - textWidth(words, name)) / 2, 8.2f + name.baseline, 0xffffff);
                    break;
                }
                default: break;
            }
        });
        markDrawn = looks;
        const bool alone = f.note == NoteKind::Trouble || f.note == NoteKind::Updated || f.note == NoteKind::Connected;
        noteEnd.v.IsVisible(f.note != NoteKind::Power && !alone && !(headphones && k.devicePercent < 0));
        if (alone) return;
        if (headphones) {
            endIn = 9.4f + 11.7f;
            sprite(noteEnd, 26, 26, [&](ID2D1DeviceContext* dc) {
                const std::wstring n = std::to_wstring(std::max(0, k.devicePercent));
                arc(dc, 0, 0, 10.2f, 3, k.devicePercent > 20 ? kGreen : kRed, k.devicePercent / 100.f);
                cells(dc, n, -cellsWidth(n, ten.size) / 2, .364f * ten.size, 0xffffff, 1, &ten);
            });
            return;
        }
        // digits in cells of one width, so that no second moves anything
        const bool digits = f.note == NoteKind::Timer || (call && k.call.stage != CallStage::Connects);
        const std::wstring end = call ? (digits ? callClock(f.callTime) : L"Connecting")
            : digits ? minSec(f.timerLeft) : f.note == NoteKind::Meeting ? minutes(f.meetingIn) : L"Screenshot";
        const uint32_t colour = call ? (ended ? 0x808080 : kGreen) : digits ? kOrange : 0xffffff;
        const float w = digits ? cellsWidth(end, name.size) : textWidth(end, name);
        endIn = 14 + w / 2;
        sprite(noteEnd, w + 2, 22, [&](ID2D1DeviceContext* dc) {
            if (digits) cells(dc, end, -w / 2, -10.15f + name.baseline, colour, 1, &name);
            else html(dc, end, name, -w / 2, -10.15f + name.baseline, colour);
        });
    }
    // the screenshot, a square of `side` with round corners, from (x, y)
    void shotAt(ID2D1DeviceContext* dc, float x, float y, float side, float radius) {
        D2D1_MATRIX_3X2_F old;
        dc->GetTransform(&old);
        dc->SetTransform(Matrix3x2F::Translation(x, y) * *static_cast<Matrix3x2F*>(&old));
        onCircle::cover(dc, d2f.get(), shotPixels, { (UINT32)shotSide, (UINT32)shotSide }, 0, side, radius);
        dc->SetTransform(old);
    }

    // A call's card: the app's logo on its colour, who calls, and what it is; with no name, that alone, in the middle. Once
    // it runs, its time is below the name, or below what it is.
    void callPicture(ID2D1DeviceContext* dc, const Call& of, int ran) {
        const bool discord = of.app == CallApp::Discord;
        dc->FillEllipse({ { 44, 44 }, 24, 24 }, solid(dc, discord ? kBlurple : kChatGreen).get());
        if (discord) svg(dc, 29, 29, 30, 30, "24 24", kDiscord);
        else svg(dc, 30, 30, 28, 28, "20 20", whatsapp("#fff"));
        const wchar_t* const what = discord ? L"Discord call" : of.kind == CallKind::Video ? L"WhatsApp video call"
            : of.kind == CallKind::Group ? L"WhatsApp group call" : L"WhatsApp call";
        const bool rings = of.stage == CallStage::Rings;
        if (rings && of.name.empty()) return html(dc, what, title, 80, 44 + .364f * title.size, 0xffffff);
        fading(dc, of.name.empty() ? std::wstring(what) : oneLine(of.name), title, 80, 19.4f + title.baseline, 270);
        if (rings) html(dc, what, sub, 80, 44.4f + sub.baseline, 0x808080);
        else cells(dc, callClock(ran), 80, 44.4f + sub.baseline, kGreen, 1, &sub);
    }
    // A call's two round buttons, apart from its words: these are painted only when they change, the time every second
    void callButtons(const Call& of) {
        const bool rings = of.stage == CallStage::Rings;
        const int now = rings ? 0 : of.muted ? 2 : 1;
        if (now == callDrawn) return;
        callDrawn = now;
        // lying, the receiver's back sticks up: 1.3 lower, it is in the disc's middle
        const std::string down = disc("#ff453a", "1", receiver("translate(24 25.3) rotate(135)"));
        const auto at = [&](Button& b, float x, const std::string& picture) { iconAt(b, x, kNoteCard / 2, 48, 48, "48 48", picture); };
        if (rings) at(callNo, kNoteMain, down), at(callYes, kNoteStop, disc("#30d158", "1", receiver("translate(24 24)")));
        else at(callMic, kNoteMain, disc(of.muted ? "#ff453a" : "#3a3a3c", "1", microphone(of.muted))), at(callEnd, kNoteStop, down);
    }
    // The card: a round picture, two lines or the timer's digits, two round buttons.
    void noteLarge(const Frame& f, const Content& k) {
        if (f.look != Look::Large) return;   // on its way out it keeps what it says
        const bool timer = f.note == NoteKind::Timer, call = f.note == NoteKind::Call;
        if (!timer && !call && f.note != NoteKind::Meeting) return;
        if (call) callButtons(k.call);
        const std::wstring key = call ? L"c " + std::to_wstring((int)k.call.app) + std::to_wstring((int)k.call.kind) + std::to_wstring((int)k.call.stage) +
                                            std::to_wstring(f.callTime) + L" " + k.call.name
            : !timer ? L"m " + k.meeting + L"|" + k.meetingTime
            : std::to_wstring(f.timerLeft) + (f.timerEnded ? L"e" : f.timerPaused ? L"p" : L"") + std::to_wstring((int)(f.timerShare * 500));
        if (key == cardKey) return;
        cardKey = key;
        const bool rings = call && k.call.stage == CallStage::Rings;
        for (Button* b : { &noteMain, &noteStop }) b->node.IsVisible(!call);
        for (Button* b : { &callNo, &callYes }) b->node.IsVisible(rings);
        for (Button* b : { &callMic, &callEnd }) b->node.IsVisible(call && !rings);
        put(noteCard, 0, 0, 270, kNoteCard, [&](ID2D1DeviceContext* dc) {
            if (call) return callPicture(dc, k.call, f.callTime);
            if (!timer) {
                dc->FillEllipse({ { 44, 44 }, 24, 24 }, solid(dc, 0x1c1c1e).get());
                svg(dc, 32, 32, 24, 24, "24 24", kCalendar);
                fading(dc, oneLine(k.meeting), title, 80, 19.4f + title.baseline, 270);
                html(dc, oneLine(k.meetingTime), sub, 80, 44.4f + sub.baseline, 0x808080);
                return;
            }
            arc(dc, 44, 44, 22, 4, kOrange, f.timerEnded ? 0 : f.timerShare);
            if (f.timerEnded) html(dc, L"Timer ended", title, 80, 44 + .364f * title.size, 0xffffff);
            else cells(dc, minSec(f.timerLeft), 80, 44 + .364f * huge.size, kOrange, 1, &huge);
        });
        if (call) return;
        std::string main;
        if (!timer) main = disc("#30d158", "1", kArrowOut);
        else {
            const std::string orange = f.timerEnded ? kAgain
                : f.timerPaused ? "<g transform='translate(17 15.5) scale(.6)' fill='#ff9f0a'>" + std::string(kPlay) + "</g>"
                                : "<g transform='translate(17.75 15.65) scale(.55)' fill='#ff9f0a'>" + std::string(kPause) + "</g>";
            main = disc("#ff9f0a", ".3", orange);
        }
        iconAt(noteMain, kNoteMain, kNoteCard / 2, 48, 48, "48 48", main);
        iconAt(noteStop, kNoteStop, kNoteCard / 2, 48, 48, "48 48", disc("#3a3a3c", "1", kCross));
    }

    // What a note puts on the circle: the timer's ring with its time, the meeting's with its minutes, or the screenshot.
    void noteSignPicture() {
        onTheCircle(noteSign, shape::kPill, [&](ID2D1DeviceContext* dc) { signAt(dc, signed_, signedApp); });
    }
    void signAt(ID2D1DeviceContext* dc, const Frame& f, CallApp app = CallApp::WhatsApp) {
        const float mid = onCircle::kMid;
        if (f.sign == Sign::Call) {   // a running call put aside: its logo in a ring of the call's green
            dc->DrawEllipse({ { mid, mid }, 11.6f, 11.6f }, solid(dc, kGreen).get(), 2.5f);
            return appLogo(dc, app, mid - onCircle::kChatLogo / 2, mid - onCircle::kChatLogo / 2, onCircle::kChatLogo);
        }
        if (f.sign == Sign::Shot) return shotAt(dc, mid - 11, mid - 11, 22, 5.5f);
        // The minutes left, rounded up, while a minute or more is left, then the seconds alone, "0" at the end; from an hour
        // on "1h". Two signs are 12 px and three 10, which keeps them clear of the ring.
        const auto say = [&](const std::wstring& n, const Style& st) { html(dc, n, st, mid - textWidth(n, st) / 2, mid + .364f * st.size, 0xffffff); };
        if (f.sign == Sign::Meeting) {
            arc(dc, mid, mid, 13.75f, 2.5f, 0xffffff, std::min(1.f, f.meetingIn / 10.f));
            const std::wstring n = f.meetingIn > 0 ? std::to_wstring(f.meetingIn) + L"m" : L"now";
            return say(n, n.size() > 2 ? ten : bubble);
        }
        arc(dc, mid, mid, 13.75f, 2.5f, kOrange, f.timerEnded ? 0 : f.timerShare);
        if (f.timerLeft >= 3600) return say(L"1h", ring11);
        const std::wstring n = f.timerLeft < 60 ? std::to_wstring(f.timerLeft) : std::to_wstring((f.timerLeft + 59) / 60) + L"m";
        say(n, n.size() > 2 ? ten : bubble);
    }

    // the dot of the microphone or the camera: at a slim pill's right end, at the top of a card, the line's last 10
    void dotOf(const Frame& f) {
        speck.IsVisible(f.dot > 0);
        if (f.dot <= 0) return;
        const float pill = clamp01((f.h - 6) / (36.7f - 6)), card = clamp01((f.h - kClosed) / 35);   // from the line, to a card
        const float wide = lerp(10, 6, pill), high = lerp(f.h, 6, pill);
        const float x = lerp(lerp(f.w - 10, f.w - 15.4f, pill), f.w / 2 - 3, card), y_ = lerp(lerp(0, f.h / 2 - 3, pill), 9, card);
        speckShape.Offset({ half + (f.left + x) * s, (f.top + y_) * s });
        speckShape.Size({ wide * s, high * s });
        speckShape.CornerRadius({ 3 * pill * s, 3 * pill * s });
        speckInk.Color(rgba(f.dotGreen ? kGreen : kOrange));
        speck.Opacity(f.dot);
    }

    // ---------- the empty island: its slim pill and its card "Today" ----------
    static std::wstring degreesOf(const Sky& sky) { return std::to_wstring(sky.degrees) + L"\u00B0"; }
    static std::wstring skyKey(const Content& k) {
        return k.sky ? degreesOf(*k.sky) + std::to_wstring(k.sky->code) + (k.sky->day ? L"d" : L"n") : std::wstring();
    }
    // A time with its figures and colon in cells and the rest of it at its own width ("2:32 PM"), so that it stands still
    // as the minutes turn. dc null: only how wide it is.
    float figures(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, uint32_t colour) {
        float at = x;
        for (const wchar_t ch : str) {
            const std::wstring one(1, ch);
            const bool figure = (ch >= L'0' && ch <= L'9') || ch == L':';
            const float own = textWidth(one, st), w = figure ? cell(ch) * st.size / 11.62f : own;
            if (dc) text(dc, one, st, at + (w - own) / 2, baseline, colour);
            at += w;
        }
        return at - x;
    }
    // The left end stays by the left, the right one goes with the right: the time and the weather; with none the date and
    // the time; before a meeting its calendar, name and start. Painted when what it says changes; while the pill is there
    // (shown) a change of what it is about fades over.
    void todayPill(const Frame& f, const Content& k, bool shown) {
        const int kind = f.soon ? 2 : k.sky ? 1 : 0;
        const bool other = kind != faces[faceUp].kind;
        if (other) faceUp = 1 - faceUp, faces[faceUp].key.clear();
        Face& a = faces[faceUp];
        const std::wstring key = k.time + L"|" + (kind == 0 ? k.day : kind == 1 ? skyKey(k) : k.meeting + L"|" + k.meetingAt);
        if (key != a.key) {
            a.key = key, a.kind = kind;
            const std::wstring end = kind == 1 ? degreesOf(*k.sky) : kind == 2 ? k.meetingAt : k.time;
            const float lead = kind == 1 ? 22.f + 6 : 0;   // the weather's sign before the degrees
            const float w = lead + (kind == 1 ? textWidth(end, name) : figures(nullptr, end, name, 0, 0, 0));
            a.endIn = 14 + w / 2;
            a.nameEndIn = 12 + std::round(w) + 14;
            put(a.left, 0, 0, kMeetingPillMost, 36.7f, [&](ID2D1DeviceContext* dc) {
                const float line = 8.2f + name.baseline;
                if (kind == 2) meetingName(dc, k.meeting, a.nameEndIn);
                else if (kind == 1) figures(dc, k.time, name, 14, row_(dc, line, -.15f), 0xffffff);
                else html(dc, k.day, name, 14, line, 0x9a9a9f);
            });
            sprite(a.right, w + 2, 24, [&](ID2D1DeviceContext* dc) {
                const float line = -10.15f + name.baseline;
                if (kind != 1) {
                    figures(dc, end, name, -w / 2, row_(dc, line, -.15f), kind == 2 ? 0x9a9a9f : 0xffffff);
                    return;
                }
                svg(dc, -w / 2, -11, 22, 22, "24 24", skySign(*k.sky));
                html(dc, end, name, -w / 2 + lead, line, 0xffffff);
            });
        }
        if (!other) return;
        for (int i = 0; i < 2; i++)
            for (const Img* p : { &faces[i].left, &faces[i].right }) {
                if (shown) fadeTo(p->v, i == faceUp ? 1.f : 0.f, 200);
                else p->v.Opacity(i == faceUp ? 1.f : 0.f);
            }
    }
    // The weather's town, or where it has no name what a click there does; it ends where the degrees do and keeps 16 off
    // the date
    static std::wstring townWord(const Content& k) { return k.sky->town.empty() ? L"Set town" : oneLine(k.sky->town); }
    float townX(const Content& k) { return std::max(27 + textWidth(k.date, ask) + 16, 381 - textWidth(townWord(k), ask)); }

    // The town's page: the field with what is typed, its end seen, and under it the rows, or what is said instead
    void townCard(const Frame& f, const Content& k) {
        std::wstring key = std::to_wstring(f.marked) + L"|" + k.typed + L"|" + k.townsNote;
        for (const Found& a : k.towns) key += L"|" + a.town.name + L"|" + a.where;
        if (key == townKey) return;
        townKey = key;
        put(townPage, 0, 0, kLW, todayHeight(false, true), [&](ID2D1DeviceContext* dc) {
            const auto ground = [&](const MenuBox& b, float r) {
                dc->FillRoundedRectangle({ { b.x, b.y, b.x + b.w, b.y + b.h }, r, r }, solid(dc, 0x1c1c1e).get());
            };
            const float down = .364f * name.size, from = 43;   // a baseline under a row's middle
            ground(kTownField, 20);
            const float line = kTownField.y + 20 + down, end = kTownField.x + kTownField.w - 16;
            float caret = from - 3;
            if (k.typed.empty()) html(dc, L"Type your town", name, from, line, 0x8e8e93);
            else {
                const float w = textWidth(k.typed, name), x = std::min(from, end - w);
                dc->PushAxisAlignedClip({ from, kTownField.y, end, kTownField.y + kTownField.h }, D2D1_ANTIALIAS_MODE_ALIASED);
                html(dc, k.typed, name, x, line, 0xffffff);
                dc->PopAxisAlignedClip();
                caret = x + w + 1;
            }
            dc->FillRectangle({ caret, kTownField.y + 10, caret + 2, kTownField.y + 30 }, solid(dc, kBlue).get());
            if (k.towns.empty()) return html(dc, k.townsNote, name, from, townRow(0).y + 20 + down, 0x808080);
            for (int i = 0; i < std::min<int>(3, (int)k.towns.size()); ++i) {
                const MenuBox b = townRow(i);
                if (i == f.marked) ground(b, 12);
                const Found& a = k.towns[i];
                const std::wstring named = oneLine(a.town.name);
                const float base = row_(dc, b.y + 20 + down, -.15f), right = b.x + b.w, after = from + textWidth(named, name) + 8;
                fading(dc, named, name, from, base, right);
                if (!a.where.empty() && after < right) fading(dc, oneLine(a.where), ask, after, base, right, 0x808080);
            }
        });
    }

    // Time, date and weather; the next meeting's row, where there is one today; three round buttons and what they are, or
    // Timer's four. Or in place of all that the town's page.
    void todayCard(const Frame& f, const Content& k) {
        if (f.look != Look::Large || f.front != Front::None) return;   // on its way out it keeps what it says
        townPage.v.IsVisible(f.typing);
        todayHead.v.IsVisible(!f.typing), todayWords.v.IsVisible(!f.typing), todayNext.v.IsVisible(!f.typing && f.later);
        for (Button& b : today) b.node.IsVisible(!f.typing);
        townName.node.IsVisible(!f.typing && k.sky.has_value());
        if (f.typing) return townCard(f, k);
        forget(townPage), townKey.clear();
        const float right = 381;   // where the weather and the meeting's start end
        if (const std::wstring key = k.time + L"|" + k.date + L"|" + skyKey(k) + (k.sky ? L"|" + k.sky->town : L""); key != headKey) {
            headKey = key;
            put(todayHead, 0, 0, kLW, 90, [&](ID2D1DeviceContext* dc) {
                const float line = row_(dc, 21 + huge.baseline, -.15f);
                figures(dc, k.time, huge, 27, line, 0xffffff);
                html(dc, k.date, ask, 27, 78.3f, 0x808080);
                if (!k.sky) return;
                const std::wstring n = degreesOf(*k.sky);
                // the sign and the degrees have their middle on the middle of the time's figures
                const float at = right - textWidth(n, degrees), mid = line - .364f * huge.size;
                svg(dc, at - 9 - 40, mid - 20, 40, 40, "24 24", skySign(*k.sky));
                html(dc, n, degrees, at, mid + .364f * degrees.size, 0xffffff);
            });
            if (k.sky) {   // the place's name under them, on the date's line
                const float x = townX(k);
                fixed(townName, { x, 62, 388 - x, 26 }, [&](ID2D1DeviceContext* dc) {
                    const std::wstring town = townWord(k);
                    const float w = textWidth(town, ask);
                    fading(dc, town, ask, x, row_(dc, 78.3f, -.15f), x + w > right + .5f ? right : x + w + 16, 0x808080);
                });
            }
        }
        if (const std::wstring key = k.meeting + L"|" + k.meetingAt; f.later && key != nextKey) {
            nextKey = key;
            put(todayNext, 0, 96, kLW, 26, [&](ID2D1DeviceContext* dc) {
                svg(dc, 27, 100, 18, 18, "24 24", kCalendar);
                const std::wstring named = oneLine(k.meeting);
                const float w = figures(nullptr, k.meetingAt, name, 0, 0, 0), line = row_(dc, 99 + name.baseline, -.15f);
                const float end = right - w - 12, needs = textWidth(named, name);
                fading(dc, named, name, 54, line, needs > end - 54 ? end : 54 + needs + 16);
                figures(dc, k.meetingAt, name, right - w, line, 0x9a9a9f);
            });
        }
        const std::wstring key = std::to_wstring(f.picking * 2 + f.later);
        if (key == discKey) return;
        discKey = key;
        const float cy = todayY(f.later);
        put(todayWords, 0, cy + 28, kLW, 22, [&](ID2D1DeviceContext* dc) {
            const wchar_t* const labels[] = { L"Spotify", L"WhatsApp", L"Timer", L"Claude" };
            for (int i = 0; i < 4; i++) {
                const wchar_t* const word = f.picking ? L"min" : labels[i];
                html(dc, word, time, todayX(i) - textWidth(word, time) / 2, cy + 41.2f, 0x8e8e93);
            }
        });
        for (int i = 0; i < 4; i++) {
            const float cx = todayX(i);
            fixed(today[i], { cx - 24, cy - 24, 48, 48 }, [&](ID2D1DeviceContext* dc) {
                dc->FillEllipse({ { cx, cy }, 24, 24 }, solid(dc, 0x1c1c1e).get());
                if (f.picking) {   // the timer's minutes, in the same places
                    const wchar_t* const n[] = { L"5", L"10", L"25", L"60" };
                    html(dc, n[i], title, cx - textWidth(n[i], title) / 2, cy + .364f * title.size, 0xffffff);
                    return;
                }
                if (i == 0) return svg(dc, cx - 12, cy - 12, 24, 24, "24 24", kSpotifyMark);
                if (i == 1) return svg(dc, cx - 11, cy - 11, 22, 22, "20 20", whatsapp());
                if (i == 2) return svg(dc, cx - 11, cy - 11, 22, 22, "24 24", kStopwatch);
                svg(dc, cx - 10, cy - 10, 20, 20, "20 20", burst());
            });
        }
    }

    // ---------- the Claude card's words, part by part ----------
    // The small line: of "Claude is working" the last word is blue. The same line for both parts, what is not its turn clear.
    void headLine(ID2D1DeviceContext* dc, ClaudeState state, Part part, uint32_t atWork = kBlue, float strength = 1) {
        const std::wstring line = stateLine(state);
        const auto l = layout(line, small_);
        const auto grey = solid(dc, 0x848484), clear = solid(dc, 0, 0), blue = solid(dc, atWork, strength);
        if (state == ClaudeState::Working && part != Part::All) {
            const UINT32 word = (UINT32)line.rfind(L' ') + 1;
            check_hresult(l->SetDrawingEffect((part == Part::Blue ? blue : clear).get(), { word, (UINT32)line.size() - word }));
        }
        dc->DrawTextLayout({ 85.5f, row_(dc, 23.34f + small_.baseline, -.15f) - small_.baseline }, l.get(),
            (part == Part::Blue ? clear : grey).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    // the card's top part but for the arrow: the logo in its disc, that line, the project's name
    void headPicture(ID2D1DeviceContext* dc, const Session& first, Part part, uint32_t atWork = kBlue) {
        dc->FillEllipse({ { 48.5f, 41.5f }, 25, 25 }, solid(dc, 0x1c1c1e).get());
        svg(dc, 35, 28, 27, 27, "20 20", burst());
        headLine(dc, first.state, part, atWork);
        dc->PushAxisAlignedClip({ 85.5f, 36, 339.5f, 64 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        html(dc, oneLine(first.project), title, 85.5f, 39.09f + title.baseline, 0xffffff);
        dc->PopAxisAlignedClip();
    }
    void arrow(ID2D1DeviceContext* dc, ClaudeState state) {
        dc->FillEllipse({ { 362, 41.5f }, 22.5f, 22.5f }, solid(dc, state == ClaudeState::Working ? 0x3a3a3c : stateColour(state)).get());
        svg(dc, 351, 32.5f, 22, 18, "22 18", "<path d='M2 9h17M12 2l7 7-7 7' fill='none' stroke='#fff' stroke-width='2.6' stroke-linecap='round' stroke-linejoin='round'/>");
    }
    // a finished one's OK: a check and the word, dark on green, in the middle of (cx, cy)
    void okWord(ID2D1DeviceContext* dc, float cx, float cy, const Style& st) {
        const float side = .76f * st.size, gap = 5, x = cx - (side + gap + textWidth(L"OK", st)) / 2;
        svg(dc, x, cy - side / 2, side, side, "11 11", "<path d='M1.5 6l2.8 2.8L9.5 2.5' fill='none' stroke='#00320f' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'/>");
        html(dc, L"OK", st, x + side + gap, cy + .364f * st.size, 0x00320f);
    }
    // the small capsules of the pill and the rows; z: as the card's, what is on it alone that much larger
    void okPicture(ID2D1DeviceContext* dc, const MenuBox& b, const Style& st, float z = 1) {
        dc->FillRoundedRectangle({ { b.x, b.y, b.x + b.w, b.y + b.h }, b.h / 2, b.h / 2 }, solid(dc, 0x30d158).get());
        const float cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        zoom(dc, z, cx, cy);
        okWord(dc, cx, cy, st);
    }
    static void pinPicture(ID2D1DeviceContext* dc, const MenuBox& b, float side, bool on) {
        svg(dc, b.x + (b.w - side) / 2, b.y + (b.h - side) / 2, side, side, "24 24", pinShape(on));
    }
    // A button that stays where it is: draw() paints it in `box`, its other picture grown about the box's middle.
    template <class F> void fixed(Button& b, const MenuBox& box, F draw) {
        const float cx = box.x + box.w / 2, cy = box.y + box.h / 2;
        for (int g = 0; g < sizes(); g++) {
            const float z = g ? kGrown : 1;
            put(b.pic[g], cx - box.w * z / 2, cy - box.h * z / 2, box.w * z, box.h * z, [&](ID2D1DeviceContext* dc) {
                zoom(dc, z, cx, cy);
                draw(dc);
            });
        }
        b.node.CenterPoint({ cx * s, cy * s + phase, 0 });
    }
    // one row, 30 high from y. ran: how long its session has been in this state; a: less while it is pressed
    void rowPicture(ID2D1DeviceContext* dc, const Session& r, float y, const std::wstring& ran, float a, Part part, uint32_t atWork = kBlue) {
        const bool works = r.state == ClaudeState::Working;
        if (part == Part::All || works == (part == Part::Blue)) {   // the dot and the word
            dc->FillEllipse({ { 27.5f, y + 15 }, 4, 4 }, solid(dc, works ? atWork : stateColour(r.state), a).get());
            // a finished one's OK stands where its word would
            if (r.state != ClaudeState::Done) html(dc, stateWord(r.state), small_, kRowWord, y + 7.12f + small_.baseline, works ? atWork : 0x848484, a);
        }
        if (part == Part::Blue) return;
        dc->PushAxisAlignedClip({ 41.5f, y, kRowWord - 10, y + 30 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        html(dc, oneLine(r.project), ask, 41.5f, y + 4.85f + lyric.baseline, 0xffffff, a);
        dc->PopAxisAlignedClip();
        cells(dc, ran, 360.5f - cellsWidth(ran), row_(dc, y + 6.87f + time.baseline, .2f), 0x848484, a);
    }

    // ---------- a question's or an answer's lines, Deny and Allow, Claude's limits ----------
    float askStep() const { return std::round(19 * s) / s; }   // lines step by whole pixels, as the browser's do
    // What a request asks keeps its line breaks: what is approved is shown as it is. Each break has a return sign
    // (U+21B5) at the end of its line, so that none is taken for a line that only wraps; no request brings one of its
    // own (asks.cpp).
    static std::wstring cardWords(const Session& of) {
        std::wstring words = oneLine(of.ask, of.request != 0);
        if (of.request)
            for (size_t i = words.find(L'\n'); i != words.npos; i = words.find(L'\n', i + 2)) words.insert(i, 1, L'\u21b5');
        return words;
    }
    // A request's words are drawn character for character, none joined or exchanged (the font makes an arrow of "->" and a
    // times sign of "1x2"), and one too long for a line is broken inside, so that none is wider than the box.
    com_ptr<IDWriteTextLayout> cardText(const Session& of, const std::wstring& t, float high = 100000) {
        auto l = layout(t, ask, kLW - 47, high);
        l->SetWordWrapping(of.request ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK : DWRITE_WORD_WRAPPING_WRAP);
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, askStep(), ask.baseline);
        if (of.request) {
            com_ptr<IDWriteTypography> plain;
            check_hresult(dw->CreateTypography(plain.put()));
            for (const auto feature : { DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES,
                DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES })
                check_hresult(plain->AddFontFeature({ feature, 0 }));
            check_hresult(l->SetTypography(plain.get(), { 0, (UINT32)t.size() }));
        }
        return l;
    }
    // The layout that is painted, `lines` high: what does not fit is trimmed, a question's ending in dots.
    com_ptr<IDWriteTextLayout> paintedText(const Session& of, const std::wstring& t, int lines) {
        auto l = cardText(of, t, lines * askStep() + .5f);
        com_ptr<IDWriteInlineObject> dots;
        if (of.state == ClaudeState::Needs) check_hresult(dw->CreateEllipsisTrimmingSign(ask.format.get(), dots.put()));
        const DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        l->SetTrimming(&trim, dots.get());
        return l;
    }
    // none of its lines trimmed, and none wider than the box without the blanks it ends in
    static bool whole(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS m{};
        check_hresult(l->GetMetrics(&m));
        std::vector<DWRITE_LINE_METRICS> each(m.lineCount);
        UINT32 count = 0;
        check_hresult(l->GetLineMetrics(each.data(), m.lineCount, &count));
        return m.width <= m.layoutWidth && std::none_of(each.begin(), each.end(), [](const DWRITE_LINE_METRICS& line) { return line.isTrimmed; });
    }
    // how many lines that takes, all of them; 0: the card has none. A request that is not all there to see, on the very
    // layout that is painted, counts as more than the 8 the card shows, and so has no Allow.
    int textLines(const Session& of) {
        if (of.state == ClaudeState::Working || (of.ask.empty() && (of.state == ClaudeState::Done || of.request))) return 0;
        const std::wstring shown = cardWords(of);
        DWRITE_TEXT_METRICS m{};
        check_hresult(cardText(of, shown)->GetMetrics(&m));
        const int lines = (int)m.lineCount;
        const bool seen = !of.request || (of.ask.size() <= 4000 && lines <= 8 && whole(paintedText(of, shown, lines).get()));
        return seen ? lines : std::max(9, lines);
    }
    // The first `lines` of them. A question's that does not fit ends in dots; an answer's third line fades out over its
    // last 24.
    void textPicture(ID2D1DeviceContext* dc, const Session& of, int lines) {
        const float step = askStep(), right = kLW - 23.5f, foot = 81 + lines * step;
        std::wstring shown = cardWords(of);
        auto l = paintedText(of, shown, lines);
        // DirectWrite's dots are lost where the cut falls on a line break, and then nothing would say that there is more
        std::vector<DWRITE_LINE_METRICS> each(shown.size() + 1);
        UINT32 count = 0;
        check_hresult(l->GetLineMetrics(each.data(), (UINT32)each.size(), &count));
        if (of.state == ClaudeState::Needs && count > (UINT32)lines && each[lines - 1].newlineLength) {
            size_t end = 0;
            for (int i = 0; i < lines; i++) end += each[i].length;
            l = paintedText(of, shown.substr(0, end - each[lines - 1].newlineLength) + L"\u2026", lines);
        }
        dc->PushAxisAlignedClip({ 23.5f, 81, right, foot }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        dc->DrawTextLayout({ 23.5f, 81 }, l.get(), solid(dc, 0xebebf5, .6f).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        if (of.state == ClaudeState::Done && lines == 3) {   // black over the black card: the words go out
            const D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(0, 0.f) }, { 1, D2D1::ColorF(0, 1.f) } };
            com_ptr<ID2D1GradientStopCollection> ramp;
            com_ptr<ID2D1LinearGradientBrush> out;
            check_hresult(dc->CreateGradientStopCollection(stops, 2, ramp.put()));
            check_hresult(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ right - 24, 0 }, { right, 0 }), ramp.get(), out.put()));
            dc->FillRectangle({ right - 24, 81 + 2 * step, right, foot }, out.get());
        }
        dc->PopAxisAlignedClip();
    }
    // Deny, Allow, or a finished one's OK and Open: a capsule with its word; z: what is on it alone that much larger
    void answerPicture(ID2D1DeviceContext* dc, Control is, const MenuBox& b, float z) {
        const bool allow = is == Control::Allow, ok = is == Control::Ok, open = is == Control::Open;
        const bool yes = is == Control::HelpOk, green = allow || ok || yes;
        dc->FillRoundedRectangle({ { b.x, b.y, b.x + b.w, b.y + b.h }, b.h / 2, b.h / 2 }, solid(dc, green ? 0x30d158 : 0x3a3a3c).get());
        const float cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        zoom(dc, z, cx, cy);
        if (ok) return okWord(dc, cx, cy, name);
        const std::wstring word = allow ? L"Allow" : open ? L"Open" : yes ? L"OK" : is == Control::HelpStop ? L"Stop" : L"Deny";
        const float wide = textWidth(word, name), x = cx - (wide + (open ? 20 : 0)) / 2;
        html(dc, word, name, x, cy + .364f * name.size, allow || yes ? 0 : 0xffffff);
        if (open) svg(dc, x + wide + 6, cy - 5.5f, 14, 11, "22 18", "<path d='M2 9h17M12 2l7 7-7 7' fill='none' stroke='#fff' stroke-width='3' stroke-linecap='round' stroke-linejoin='round'/>");
    }
    // A limit's colour: white, orange from 80 %, red from 95.
    static uint32_t hue(long n) { return n >= 95 ? kRed : n >= 80 ? kOrange : 0xffffffu; }
    // Its ring, 14 across around (x, mid), filling clockwise to n percent; 0: the track alone.
    static void dial(ID2D1DeviceContext* dc, float x, float mid, long n) {
        dc->DrawEllipse({ { x, mid }, 6, 6 }, solid(dc, 0x3a3a3c).get(), 2);
        const float turn = std::min(1.f, n / 100.f) * 6.2831853f;
        if (turn <= 0) return;
        if (n >= 100) return dc->DrawEllipse({ { x, mid }, 6, 6 }, solid(dc, hue(n)).get(), 2);
        com_ptr<ID2D1Factory> factory;
        com_ptr<ID2D1PathGeometry> arc;
        com_ptr<ID2D1GeometrySink> sink;
        dc->GetFactory(factory.put());
        check_hresult(factory->CreatePathGeometry(arc.put()));
        check_hresult(arc->Open(sink.put()));
        sink->BeginFigure({ x, mid - 6 }, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc({ { x + 6 * std::sin(turn), mid - 6 * std::cos(turn) }, { 6, 6 }, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE,
            turn > 3.1415927f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL });
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        check_hresult(sink->Close());
        dc->DrawGeometry(arc.get(), solid(dc, hue(n)).get(), 2);
    }
    // 24 high from y: at the left the 5 hours and when they end, at the right the week, each with its ring.
    void limitPicture(ID2D1DeviceContext* dc, const Limits& used, float y) {
        const float mid = y + 12, baseline = mid + .364f * small_.size;
        if (used.hours >= 0) {
            const long n = std::lround(used.hours);
            const std::wstring label = L"5 h " + std::to_wstring(n) + L" %";
            dial(dc, 30.5f, mid, n);
            html(dc, label, small_, 41.5f, baseline, hue(n));
            if (!used.until.empty()) html(dc, L"until " + used.until, small_, 41.5f + textWidth(label, small_) + 8, baseline, 0x808080);
        }
        if (used.week >= 0) {
            const long n = std::lround(used.week);
            const std::wstring label = L"Week " + std::to_wstring(n) + L" %";
            const float x = kLW - 23.5f - textWidth(label, small_);
            dial(dc, x - 11, mid, n);
            html(dc, label, small_, x, baseline, hue(n));
        }
    }

    // ---------- the two limits in the slim pill: the 5 hours, then the week, each a ring and its number ----------
    static std::wstring figure(float used) { return used < 0 ? L"\u2013" : std::to_wstring(std::lround(used)); }
    // What they take of the pill: ring 14, 5, number, 10, ring 14, 5, number, and 12 to the state word. 0: none known.
    float tallyWidth(const Limits& used) const {
        if (used.hours < 0 && used.week < 0) return 0;
        return std::ceil(14 + 5 + cellsWidth(figure(used.hours), strong.size) + 10 + 14 + 5 + cellsWidth(figure(used.week), strong.size)) + 12;
    }
    // Around its own middle, `wide` across; the numbers in cells of one width, on the name's and the state word's baseline.
    void tallyPicture(ID2D1DeviceContext* dc, const Limits& used, float wide) {
        const float baseline = row_(dc, -10.15f + name.baseline, -.15f);
        float x = -wide / 2;
        for (const float u : { used.hours, used.week }) {
            const long n = u < 0 ? 0 : std::lround(u);
            const std::wstring of = figure(u);
            dial(dc, x + 7, 0, n);
            cells(dc, of, x + 19, baseline, u < 0 ? 0x808080 : hue(n), 1, &strong);
            x += 19 + cellsWidth(of, strong.size) + 10;
        }
    }
    // nothing to show in it: no surface is held for it
    void forget(Img& i) {
        if (!i.brush.Surface()) return;   // holds none
        if (freezing) unfreeze();
        std::erase(pictures, &i), std::erase(held, &i);
        i.brush.Surface(nullptr), i.surface = nullptr;
    }
    // Claude's limits, the card's last row and the slim pill's rings: all that new numbers alone paint anew.
    void spent(const Content& k) {
        if (k.sessions.empty()) return;
        const bool ends = limited(cardsTop, k.limits);
        claudeH = claudeHeight(cardsTop.lines, std::min<int>(4, (int)k.sessions.size() - 1), cardsTop.buttons(), ends);
        limit.v.IsVisible(ends);
        if (ends) put(limit, 23.5f, claudeH - 38, kLW - 47, 24, [&](ID2D1DeviceContext* dc) { limitPicture(dc, k.limits, claudeH - 38); });
        tallyTake = tallyWidth(k.limits);
        tally.v.IsVisible(tallyTake > 0);
        if (tallyTake == 0) return forget(tally);
        sprite(tally, tallyTake - 10, 22, [&](ID2D1DeviceContext* dc) { tallyPicture(dc, k.limits, tallyTake - 12); });
    }

    void claude(const Content& k) {
        for (Img* i : { &head, &question, &mark, &project, &status })
            i->v.IsVisible(!k.sessions.empty());
        const auto works = [&](size_t i) { return i < k.sessions.size() && k.sessions[i].state == ClaudeState::Working; };
        headWord.v.IsVisible(works(0));
        for (size_t i = 0; i < 4; i++) rowBlue[i].v.IsVisible(works(i + 1));
        for (Button* b : { &go, &glyph, &pillOk, &topPinned }) b->node.IsVisible(!k.sessions.empty());
        pinMark.v.IsVisible(!k.sessions.empty());
        if (k.sessions.empty()) {
            for (int i = 0; i < 4; i++) rowOks[i].node.IsVisible(false), rowPins[i].node.IsVisible(false);
            claudeH = 200;
            for (Button& r : row) r.node.IsVisible(false);
            for (Button& b : answer) b.node.IsVisible(false);
            limit.v.IsVisible(false);
            tally.v.IsVisible(false);
            return;
        }
        const Session& first = k.sessions[0];
        const uint32_t colour = stateColour(first.state);
        const std::wstring who = oneLine(first.project), state = stateWord(first.state);

        put(head, 0, 0, kLW, 83, [&](ID2D1DeviceContext* dc) { headPicture(dc, first, Part::Rest); });
        if (works(0)) put(headWord, 85.5f, 20, 150, 24, [&](ID2D1DeviceContext* dc) { headLine(dc, first.state, Part::Blue); });
        for (int g = 0; g < sizes(); g++) {
            const float z = g ? kGrown : 1, r = 22.5f * z;
            put(go.pic[g], 362 - r, 41.5f - r, 2 * r, 2 * r, [&](ID2D1DeviceContext* dc) {
                zoom(dc, z, 362, 41.5f);
                arrow(dc, first.state);
            });
        }
        go.node.CenterPoint({ 362 * s, 41.5f * s + phase, 0 });

        const CardTop top = cardTop(first, textLines(first));
        go.node.IsVisible(!top.done);   // a finished one has OK and Open under its answer
        fixed(topPinned, topPin(!top.done), [&](ID2D1DeviceContext* dc) { pinPicture(dc, topPin(!top.done), 16, first.pinned); });
        question.v.IsVisible(top.lines > 0);
        if (top.lines) put(question, 23.5f, 81, kLW - 47, top.lines * askStep(), [&](ID2D1DeviceContext* dc) { textPicture(dc, first, top.lines); });
        answer[0].is = top.done ? Control::Ok : Control::Deny;
        answer[1].is = top.done ? Control::Open : Control::Allow;
        for (Button& a : answer) {
            const bool there = top.done || (a.is == Control::Allow ? top.allow : top.deny);
            a.node.IsVisible(there);
            if (!there) continue;
            const MenuBox box = answerBox(a.is, top);
            for (int g = 0; g < sizes(); g++)
                put(a.pic[g], box.x, box.y, box.w, box.h, [&](ID2D1DeviceContext* dc) { answerPicture(dc, a.is, box, g ? kGrown : 1); });
        }
        const int others = std::min<int>(4, (int)k.sessions.size() - 1);
        for (int i = 0; i < 4; i++) {
            row[i].node.IsVisible(i < others);
            rowKey[i].clear();
        }
        cardsTop = top;
        rowsTop = claudeRows(top.lines, top.buttons());
        for (int i = 0; i < 4; i++) {
            const bool done = i < others && k.sessions[i + 1].state == ClaudeState::Done;
            rowOks[i].node.IsVisible(done);
            rowPins[i].node.IsVisible(i < others);
            const float y = rowsTop + i * 30;
            const MenuBox ok = rowOk(y);
            for (int g = 0; done && g < sizes(); g++)
                put(rowOks[i].pic[g], ok.x, ok.y, ok.w, ok.h, [&](ID2D1DeviceContext* dc) { okPicture(dc, ok, strong, g ? kGrown : 1); });
            if (i < others) fixed(rowPins[i], rowPin(y), [&](ID2D1DeviceContext* dc) { pinPicture(dc, rowPin(y), 14, k.sessions[i + 1].pinned); });
        }
        spent(k);

        // the slim pill and the circle
        nameW = textWidth(who, name);
        stateW = textWidth(state, name);
        // what those below the top one say is a dot on the logo, as an app's badge: orange they ask, green they have finished
        const ClaudeState others_ = urgent(k.sessions, 1);
        put(mark, 10, 6, 24, 23, [&](ID2D1DeviceContext* dc) {
            svg(dc, 10, 8.35f, 20, 20, "20 20", burst());
            if (others_ == ClaudeState::Working) return;
            dc->FillEllipse({ { 28, 11.5f }, 5, 5 }, solid(dc, 0).get());
            dc->FillEllipse({ { 28, 11.5f }, 4, 4 }, solid(dc, stateColour(others_)).get());
        });
        pillDone = top.done, pillPinned = first.pinned;
        pinMark.v.IsVisible(first.pinned);
        if (first.pinned) sprite(pinMark, 12, 12, [&](ID2D1DeviceContext* dc) { pinPicture(dc, { -6, -6, 12, 12 }, 12, true); });
        pillOk.node.IsVisible(top.done);
        if (top.done)
            for (int g = 0; g < sizes(); g++)
                sprite(pillOk.pic[g], kOkWidth, kOkHigh, [&](ID2D1DeviceContext* dc) {
                    okPicture(dc, { -kOkWidth / 2, -kOkHigh / 2, kOkWidth, kOkHigh }, name, g ? kGrown : 1);
                });
        put(project, 38, 0, std::min(nameW + 2, 600.f), 36.7f, [&](ID2D1DeviceContext* dc) { html(dc, who, name, 38, 8.2f + name.baseline, 0xffffff); });
        sprite(status, stateW + 2, 22, [&](ID2D1DeviceContext* dc) { html(dc, state, name, -stateW / 2, -10.15f + name.baseline, colour); });
        ringColour = stateColour(urgent(k.sessions));   // beside a song: the most urgent of all
        glyphPicture();
    }

    void rows(const Content& k, const Frame& f) {
        for (int i = 0; i < 4 && i + 1 < (int)k.sessions.size(); i++) {
            const Session& r = k.sessions[i + 1];
            const bool pressed = f.pressed == (Control)((int)Control::Row0 + i);
            const std::wstring ran = minSec(f.now - r.since), key = ran + (pressed ? L"!" : L"");
            if (key == rowKey[i]) continue;
            // the blue dot and word do not count the seconds: painted when the row is new, or pressed or let go
            const bool anew = rowKey[i].empty() || (rowKey[i].back() == L'!') != pressed;
            rowKey[i] = key;
            const float y = rowsTop + i * 30, a = pressed ? .6f : 1;
            put(row[i].pic[0], 0, y, kLW, 30, [&](ID2D1DeviceContext* dc) { rowPicture(dc, r, y, ran, a, Part::Rest); });
            if (anew && r.state == ClaudeState::Working)
                put(rowBlue[i], 0, y, kLW, 30, [&](ID2D1DeviceContext* dc) { rowPicture(dc, r, y, ran, a, Part::Blue); });
        }
    }

    // two lines with round ends: a chevron, or the tick before "Works"
    void bent(ID2D1DeviceContext* dc, D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_POINT_2F c_, uint32_t colour) {
        com_ptr<ID2D1StrokeStyle> ends;
        check_hresult(d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, ends.put()));
        const auto ink = solid(dc, colour);
        dc->DrawLine(a, b, ink.get(), 1.8f, ends.get());
        dc->DrawLine(b, c_, ink.get(), 1.8f, ends.get());
    }

    // The right-click menu: 300 wide, in the middle of the large look's 408. Redrawn only when it says something else. Its
    // API keys page is on the same card, in the place of its rows.
    void drawMenu(const MenuText& m, const KeysPage& p, Updating update) {
        const int key = ((((m.size * 8 + m.paused * 4 + m.startup * 2 + m.demo) * 8 + m.screens) * 8 + m.screen + 1) * 4 + m.choosing * 2 + m.choosingAsk) * 2 + m.weather;
        const bool several = m.screens > 1;   // and only then the row of the monitors
        std::wstring keys = m.key + L"\n" + m.askKey + (p.open ? L"\n" + std::to_wstring(p.sure) : L"");
        keys += L"\n" + std::to_wstring(static_cast<int>(update)) + m.found;
        if (p.open) for (const KeyLine l : p.line) keys += static_cast<wchar_t>(L'0' + static_cast<int>(l));
        if (p.open) keys += p.id ? L'i' : L'-';
        if (key == menuDrawn && keys == menuKey) return;
        menuDrawn = key, menuKey = keys;
        constexpr float x0 = (kLW - kMenuWidth) / 2;
        const std::wstring looking = updateWords(update, m.found);
        const wchar_t* const labels[kChoices] = { L"80%", L"90%", L"100%", L"110%", L"5", L"10", L"25", L"60", L"1", L"2", L"3", L"4",
            m.paused ? L"Resume the island" : L"Pause the island", L"Start with Windows", L"Weather", L"Dictation key", L"Assistant key", L"API keys", looking.c_str(), L"Quit",
            L"With lyrics", L"No lyrics", L"Long title", L"Playing", L"Paused", L"No music", L"Working", L"Needs you", L"Done", L"Two sessions", L"No Claude" };
        // the baseline that puts capitals in the middle of a box
        auto middle = [](const Style& st, float y, float high) { return y + high / 2 + .364f * st.size; };
        keysBack.node.IsVisible(p.open);
        for (Button* b : { keyWord, keyGet, keyDo })
            for (int i = 0; i < kKeys; i++) b[i].node.IsVisible(p.open);
        sizeWord.node.IsVisible(!p.open), timerWord.node.IsVisible(!p.open), screenWord.node.IsVisible(several && !p.open);
        if (p.open) {
            for (Button& b : choice) b.node.IsVisible(false);
            put(keysBack.pic[0], x0, 16, kMenuWidth, 40, [&](ID2D1DeviceContext* dc) {
                bent(dc, { x0 + 29, 31.5f }, { x0 + 24.5f, 36 }, { x0 + 29, 40.5f }, 0x808080);
                html(dc, L"API keys", lyric, x0 + 38, middle(lyric, 16, 40), 0xffffff);
            });
            const wchar_t* const names[kKeys] = { L"Groq", L"Claude", L"Spotify", L"Calendar" };
            const wchar_t* const unset[kKeys] = { L"For your voice", L"For the assistant", L"Only for the \x201C+\x201D", L"For meetings" };
            const wchar_t* const copy[kKeys] = { L"Copy the key first", L"Copy the key first", L"Copy the ID first", L"" };   // the calendar: no Paste
            for (int i = 0; i < kKeys; i++) {
                const float y = 56 + 54.f * i;
                const KeyLine l = p.line[i];
                // in the order of KeyLine
                // (Spotify's Saved is its Client ID alone, and beside its two buttons there is room for less)
                const wchar_t* const under[] = { unset[i], L"Checking\x2026", i < kSpotifyKey ? L"Works" : L"Connected",
                    i == kSpotifyKey ? unset[i] : L"Saved", i == kSpotifyKey ? L"In the browser" : L"Finish in the browser",
                    L"Not connected", L"Connect again", copy[i], L"Not accepted", L"Needs one workspace" };
                put(keyWord[i].pic[0], x0, y, 168, 54, [&](ID2D1DeviceContext* dc) {
                    html(dc, names[i], lyric, x0 + 23.5f, middle(lyric, y + 8, 20), 0xffffff);
                    float x = x0 + 23.5f;
                    if (l == KeyLine::Works) bent(dc, { x + 1, y + 38 }, { x + 4, y + 41 }, { x + 9.5f, y + 34.5f }, 0x30d158), x += 14;
                    html(dc, under[static_cast<int>(l)], small_, x, middle(small_, y + 30, 16),
                         l == KeyLine::Copy ? 0xffffff : l == KeyLine::Failed || l == KeyLine::Ended || l >= KeyLine::Refused ? 0xff9f0a : 0x808080);
                });
                for (Button* b : { &keyGet[i], &keyDo[i] }) {
                    const MenuBox r = keysBox(b->is, p);
                    b->node.IsVisible(r.w > 0);
                    if (r.w <= 0) continue;
                    const wchar_t* const word = b == &keyGet[i] ? (i == kSpotifyKey && p.id ? L"Paste" : L"Get")
                                                : hasRemove(i, l) ? (p.sure == i ? L"Sure?" : L"Remove")
                                                : connects(i, p) ? L"Connect" : L"Paste";
                    put(b->pic[0], x0 + r.x, r.y, r.w, r.h, [&](ID2D1DeviceContext* dc) {
                        dc->FillRoundedRectangle({ { x0 + r.x, r.y, x0 + r.x + r.w, r.y + r.h }, r.h / 2, r.h / 2 }, solid(dc, 0x3a3a3c).get());
                        html(dc, word, lyric, x0 + r.x + (r.w - textWidth(word, lyric)) / 2, middle(lyric, r.y, r.h), 0xffffff);
                    });
                }
            }
            return;
        }
        put(sizeWord.pic[0], x0, 16, 100, 40, [&](ID2D1DeviceContext* dc) { html(dc, L"Size", lyric, x0 + 23.5f, middle(lyric, 16, 40), 0xffffff); });
        put(timerWord.pic[0], x0, 56, 112, 40, [&](ID2D1DeviceContext* dc) { html(dc, L"Timer (min)", lyric, x0 + 23.5f, middle(lyric, 56, 40), 0xffffff); });
        if (several)
            put(screenWord.pic[0], x0, 96, 100, 40, [&](ID2D1DeviceContext* dc) { html(dc, L"Monitor", lyric, x0 + 23.5f, middle(lyric, 96, 40), 0xffffff); });
        for (int i = 0; i < kChoices; i++) {
            Button& b = choice[i];
            const bool sizing = b.is <= Control::Size110, timing = b.is >= Control::Timer5 && b.is <= Control::Timer60;
            const int screen = static_cast<int>(b.is) - static_cast<int>(Control::Screen1);
            const bool screening = several && screen >= 0 && screen < std::min(m.screens, 4);
            const bool onRow = b.is >= Control::Pause && b.is <= Control::Quit, made = m.demo && b.is >= Control::Demo;
            b.node.IsVisible(sizing || timing || screening || onRow || made);
            if (!sizing && !timing && !screening && !onRow && !made) continue;
            const MenuBox r = menuBox(b.is, several);
            const float x = x0 + r.x;
            const Style& st = made ? small_ : lyric;
            const bool chosen = (sizing && m.size == 80 + 10 * i) || (screening && m.screen == screen);
            put(b.pic[0], x, r.y, r.w, r.h, [&](ID2D1DeviceContext* dc) {
                const float field = x + (r.w - 42) / 2;   // the white field is narrower than its choice, so that neighbours keep apart
                if (chosen) dc->FillRoundedRectangle({ { field, r.y, field + 42, r.y + r.h }, r.h / 2, r.h / 2 }, solid(dc, 0xffffff).get());
                // up to date: with the green tick of the API keys page before it
                const bool ticked = b.is == Control::CheckUpdates && update == Updating::UpToDate;
                if (ticked) bent(dc, { x + 24.5f, r.y + 20 }, { x + 27.5f, r.y + 23 }, { x + 33, r.y + 16.5f }, 0x30d158);
                html(dc, labels[i], st, onRow ? x + (ticked ? 37.5f : 23.5f) : x + (r.w - textWidth(labels[i], st)) / 2, middle(st, r.y, r.h), chosen ? 0 : 0xffffff);
                if (b.is == Control::CheckUpdates) {   // this island's version, where the switch ends
                    const wchar_t* const ours = L"" ISLAND_VERSION;
                    html(dc, ours, st, x + 280 - textWidth(ours, st), middle(st, r.y, r.h), 0x808080);
                }
                if (b.is == Control::ApiKeys)   // to its page: a chevron that ends where the switch ends
                    bent(dc, { x + 274.5f, r.y + 15.5f }, { x + 279, r.y + 20 }, { x + 274.5f, r.y + 24.5f }, 0x808080);
                if (b.is == Control::Key || b.is == Control::AskKey) {   // its key at the right, where the switch ends; being chosen: what to do
                    const bool talk = b.is == Control::Key, choosing = talk ? m.choosing : m.choosingAsk;
                    const std::wstring at = choosing ? L"Press a key" : talk ? m.key : m.askKey;
                    html(dc, at, st, x + 280 - textWidth(at, st), middle(st, r.y, r.h), choosing ? 0xffffff : 0x808080);
                }
                if (b.is != Control::Startup && b.is != Control::Weather) return;
                const bool on = b.is == Control::Startup ? m.startup : m.weather;
                const float left = x + 240, top = r.y + 8;   // the switch ends where the last size's field ends
                dc->FillRoundedRectangle({ { left, top, left + 40, top + 24 }, 12, 12 }, solid(dc, on ? 0x30d158 : 0x3a3a3c).get());
                dc->FillEllipse({ { left + (on ? 28.f : 12.f), top + 12 }, 10, 10 }, solid(dc, 0xffffff).get());
            });
        }
    }

    // elapsed, remaining, the time bar, its dot and its label: painted anew only when they would look different
    void times(const Frame& f) {
        // a length that is not known (an advert) has nothing left to count down: no "-0:00"
        const std::wstring elapsed = minSec(f.pos), remain = f.dur > 0 ? L"-" + minSec(std::floor(f.dur) - std::floor(f.pos)) : L"";
        const auto along = [&](double t) { return f.dur > 0 ? lerp(kBarLeft, kBarRight, clamp01((float)(t / f.dur))) : kBarLeft; };
        const bool can = seekable(f.extras, f.dur);
        const float dot = along(f.pos);
        if (f.hover >= 0) pointed = along(f.hover), said = minSec(f.hover);
        knob.node.IsVisible(can);
        centre(knob, dot, kBarY);
        const std::wstring key = elapsed + remain + (can ? L"!" : L" ") + std::to_wstring((int)(dot * s * 4)) + L" " +
            std::to_wstring((int)(pointed * s * 4)) + said;
        if (key != timesKey) {
            timesKey = key;
            // 4 thick with round ends, on whole pixels so that the green lies exactly on the white. Nothing is painted under
            // the dot: stepped back, the bar would shine through it.
            const float left = can ? dot - 5.7f : dot, right = can ? dot + 5.7f : kBarLeft;
            auto stretch = [&](ID2D1DeviceContext* dc, float a, float b, uint32_t colour) {
                const D2D1_ROUNDED_RECT r{ { kBarLeft, row_(dc, kBarY - 2, .5f), kBarRight, row_(dc, kBarY + 2, .5f) }, 2, 2 };
                com_ptr<ID2D1RoundedRectangleGeometry> g;
                check_hresult(d2f->CreateRoundedRectangleGeometry(r, g.put()));
                dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), g.get()), nullptr);
                if (b > a) dc->FillRectangle({ a, r.rect.top, b, r.rect.bottom }, solid(dc, colour).get());
                dc->PopLayer();
            };
            put(seek.pic[0], 20, 100, 368, 24, [&](ID2D1DeviceContext* dc) {
                cells(dc, elapsed, 23.8f, 117.2f, 0x808080);
                cells(dc, remain, kLW - 25.7f - cellsWidth(remain), 117.2f, 0x808080);
                stretch(dc, right, kBarRight, 0x4d4d4d);
                stretch(dc, kBarLeft, left, 0xffffff);
            });
            put(over, 20, 100, 368, 24, [&](ID2D1DeviceContext* dc) {
                stretch(dc, right, pointed, 0xcacaca);   // as far as the mouse, where that is further on
                stretch(dc, kBarLeft, left, 0x1db954);
            });
            if (!said.empty()) {
                const float len = textWidth(said, bubble), w = said.size() > 4 ? len + 21 : 44;
                sprite(tag, w, 24, [&](ID2D1DeviceContext* dc) {
                    dc->FillRoundedRectangle({ { -w / 2, -12, w / 2, 12 }, 4, 4 }, solid(dc, 0x2a2a2a).get());
                    html(dc, said, bubble, -len / 2, .364f * bubble.size, 0xffffff);
                });
            }
        }
        // 24 high, its foot 4 above the bar. After the painting, which gives the picture its size.
        centre(tag, pointed, kBarY - 18 + 50 * f.ly);
    }

    // ---------- the assistant ----------
    // its sentence as the card has it: wrapped beside the logo, lines a whole number of pixels apart, `lines` of them
    com_ptr<IDWriteTextLayout> helpText(const std::wstring& say, int lines) {
        auto l = layout(oneLine(say), ask, kHelpWords, lines * askStep() + .5f);
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, askStep(), ask.baseline);
        ending(l.get(), ask);
        return l;
    }
    int helpLines(const std::wstring& say) {
        DWRITE_TEXT_METRICS m{};
        check_hresult(helpText(say, 100)->GetMetrics(&m));
        return std::clamp((int)m.lineCount, 1, 3);
    }
    // what the one-line pill says, and how wide that makes it: at its right end the small OK where it asks, the round Stop
    // where it looks or works
    static std::wstring helpOne(const Help& h) { return h.asks ? oneLine(h.ask) : h.works && h.say.empty() ? L"Looking" : oneLine(h.say); }
    static float helpEnd(const Help& h) { return h.asks ? 8 + kOkWidth + kOkInset : h.works ? 8 + kOkHigh + kOkInset : 14; }
    float helpWide(const Help& h) { return std::clamp(std::ceil(38 + textWidth(helpOne(h), name) + helpEnd(h)), 193.f, 340.f); }

    // The slim pill: Claude's logo, then the wave while it listens, else its words: what it says or asks, or, in the blue of a
    // session at work, which pulsates, what it does.
    void helpSlimPill(const Frame& f, const Content& k, float pillW) {
        const bool listens = f.helping == Helping::No, works = f.helping == Helping::Looking || f.helping == Helping::Doing;
        const bool asks = f.helping == Helping::Asking;
        put(helpMark, 10, 6, 24, 23, [&](ID2D1DeviceContext* dc) { svg(dc, 10, 8.35f, 20, 20, "20 20", burst()); });
        talkHelp.v.IsVisible(listens);
        // the middle of what is right of the logo
        if (listens) talking(talkHelp, f, 1, std::round((pillW + 24) / 2 * s), 18.35f * s + phase, 5.4f, 23);
        helpSaid.v.IsVisible(!listens);
        helpSaid.v.Opacity(works ? f.pulse : 1);
        helpSmall.node.IsVisible(asks);
        helpRound.node.IsVisible(works);
        if (listens || f.look != Look::Slim) return;   // on its way out it keeps what it says
        const std::wstring told = helpOne(k.help);
        const float end = helpEnd(k.help), room = helpWide(k.help) - 38 - end;
        if (const std::wstring key = std::to_wstring((int)f.helping) + told; key != saidKey) {
            saidKey = key;
            put(helpSaid, 38, 0, room + 2, 36.7f, [&](ID2D1DeviceContext* dc) { trimmed(dc, told, name, 38, 8.2f + name.baseline, room + .5f, works ? kBlue : 0xffffff); });
            if (asks)
                for (int g = 0; g < sizes(); g++)
                    sprite(helpSmall.pic[g], kOkWidth, kOkHigh, [&](ID2D1DeviceContext* dc) {
                        okPicture(dc, { -kOkWidth / 2, -kOkHigh / 2, kOkWidth, kOkHigh }, name, g ? kGrown : 1);
                    });
            if (works)   // round, and under the mouse its square alone grows, as a capsule's word does
                for (int g = 0; g < sizes(); g++)
                    sprite(helpRound.pic[g], kOkHigh, kOkHigh, [&](ID2D1DeviceContext* dc) {
                        dc->FillEllipse({ { 0, 0 }, kOkHigh / 2, kOkHigh / 2 }, solid(dc, 0x3a3a3c).get());
                        zoom(dc, g ? kGrown : 1);
                        dc->FillRoundedRectangle({ { -4, -4, 4, 4 }, 2, 2 }, solid(dc, 0xffffff).get());
                    });
        }
        // What it says begins after the logo. What it does ends before Stop, where Claude's pill says what it is at. On a
        // pill still growing both end before what is at its right.
        const float x = std::floor((works ? std::max(38.f, pillW - end - std::min(room, textWidth(told, name))) : 38.f) * s);
        helpSaid.v.Offset({ x, 0, 0 });
        helpSaid.v.Size({ std::min((float)helpSaid.w, std::round(std::max(38.f, pillW - end + 2) * s) - x), (float)helpSaid.h });
    }
    // The card: the logo in its disc, the sentence, a grey line, and where it asks Stop and OK.
    void helpLargeCard(const Frame& f, const Content& k) {
        if (f.look != Look::Large) return;   // on its way out it keeps what it says
        const Help& h = k.help;
        const std::wstring key = h.say + L"\n" + h.ask + L"\n" + h.key + (h.asks ? L"a" : L"") + (h.ringed ? L"r" : L"") + (h.theirs ? L"t" : L"");
        if (key == askedKey) return;
        askedKey = key;
        const int lines = helpLines(h.say);
        const bool grey = h.asks || h.ringed;
        helpCardH = helpHeight(lines, grey, h.asks);
        put(helpCard, 0, 0, kLW, helpHeight(lines, grey, false), [&](ID2D1DeviceContext* dc) {
            dc->FillEllipse({ { 44, 44 }, 24, 24 }, solid(dc, 0x1c1c1e).get());
            svg(dc, 30.5f, 30.5f, 27, 27, "20 20", burst());
            const float top = helpTop(lines, grey);
            dc->DrawTextLayout({ 80, top }, helpText(h.say, lines).get(), solid(dc, 0xffffff).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            if (!grey) return;
            const std::wstring tap = h.asks && !h.key.empty() ? L" or tap " + h.key : L"";
            const std::wstring under = h.asks ? oneLine(h.ask) : h.theirs ? L"This one is yours to click" : L"Click it, or Esc to close";
            // the key is never cut off: a long question is
            const float room = std::min(textWidth(under, small_) + .5f, kHelpWords - textWidth(tap, small_));
            const float baseline = top + lines * askStep() + 1.5f + small_.baseline;
            trimmed(dc, under, small_, 80, baseline, room, 0x848484);
            html(dc, tap, small_, 80 + room - (tap.empty() ? 0 : .5f), baseline, 0x848484);
        });
        for (Button* b : { &helpStop, &helpYes }) {
            b->node.IsVisible(h.asks);
            if (!h.asks) continue;
            const MenuBox box = helpBox(b->is, lines);
            for (int g = 0; g < sizes(); g++)
                put(b->pic[g], box.x, box.y, box.w, box.h, [&](ID2D1DeviceContext* dc) { answerPicture(dc, b->is, box, g ? kGrown : 1); });
        }
    }

    void covers() {
        auto draw = [&](Img& i, float side, float radius) {
            const int px = (int)std::ceil(side * s);
            paint(i, px, px, scaled(0, 0), [&](ID2D1DeviceContext* dc) { onCircle::cover(dc, d2f.get(), *pixels, { pixelW, pixelH }, 0, side, radius); });
        };
        draw(coverLarge, 64.7f, 16);
        draw(coverSlim, 23.4f, 5.7f);
        badgePicture();
    }

    // ---------- every frame ----------
    float X(float x) const { return std::round(half + x * s); }

    // A dictation's wave about (cx, cy), px of its parent: the middle bar is the voice now, further out is a moment ago,
    // every `step`th of Frame::voice. Round ends, as wide as the song's wave has them; a silent one is a dot, on whole pixels.
    void talking(Talk& t, const Frame& f, int step, float cx, float cy, float pitch, float high) {
        const float wide = std::max(1.f, std::round(2.333f * s)), apart = std::round(pitch * s);
        const int side = (int)t.bar.size() / 2;
        const float left = std::round(cx - wide / 2) - side * apart, middle = std::round(cy - wide / 2) + wide / 2;
        for (int i = 0; i < (int)t.bar.size(); i++) {
            const float h = std::max(wide, f.voice[std::abs(i - side) * step] * high * s);
            t.bar[i].Offset({ left + i * apart, middle - h / 2 });
            t.bar[i].Size({ wide, h });
            t.bar[i].CornerRadius({ wide / 2, wide / 2 });
        }
    }

    void show(Group& g, float opacity, float blurDip, float w, float h) {
        const bool visible = opacity > .01f, soft = visible && blurDip > .2f;
        g.on = visible;
        g.node.IsVisible(visible);
        if (soft != g.isSoft) {
            g.node.Children().RemoveAll();
            if (soft) g.node.Children().InsertAtTop(g.soft);
            else {
                g.node.Children().InsertAtTop(g.content);
                // Windows' screen process keeps what it drew off screen for the blur, some 20 MB, while this has a size
                g.source.SourceSize({ 0, 0 });
            }
            g.isSoft = soft;
        }
        if (!visible) return;
        g.node.Opacity(opacity);
        if (soft) {
            const float pad = std::ceil(32 * s);
            const float2 whole{ std::ceil(w * s) + 2 * pad, std::ceil(h * s) + 2 * pad };
            g.source.SourceOffset({ -pad, -pad });
            g.source.SourceSize(whole);
            g.soft.Offset({ -pad, -pad, 0 });
            g.soft.Size(whole);
            g.brush.Properties().InsertScalar(L"blur.BlurAmount", blurDip * s);
        }
    }

    void shapeOf(const Frame& f) {
        const bool same = haveShape && f.left == shaped.left && f.top == shaped.top && f.w == shaped.w && f.h == shaped.h &&
            f.rTop == shaped.rTop && f.rBottom == shaped.rBottom && f.split == shaped.split && f.stretch == shaped.stretch && f.torn == shaped.torn &&
            f.look == shaped.look;   // the outline goes by it too
        if (same) return;
        shaped = f;
        haveShape = true;
        const auto g = shape::geometry(d2f.get(), shape::outline(f));
        com_ptr<ID2D1TransformedGeometry> px;
        check_hresult(d2f->CreateTransformedGeometry(g.get(), scaled((float)half, 0), px.put()));
        outline.Path(compositionPath(px));

        if (dark && f.h > 20) {
            // the mockup strokes 3.2 and clips to the outline: the inner 1.6 is what shows
            com_ptr<ID2D1PathGeometry> wide, inner;
            com_ptr<ID2D1GeometrySink> sink;
            check_hresult(d2f->CreatePathGeometry(wide.put()));
            check_hresult(wide->Open(sink.put()));
            check_hresult(px->Widen(3.2f * s, nullptr, nullptr, sink.get()));
            check_hresult(sink->Close());
            sink = nullptr;
            check_hresult(d2f->CreatePathGeometry(inner.put()));
            check_hresult(inner->Open(sink.put()));
            check_hresult(wide->CombineWithGeometry(px.get(), D2D1_COMBINE_MODE_INTERSECT, nullptr, sink.get()));
            check_hresult(sink->Close());
            ring.Path(compositionPath(inner));
        }
    }

    // One light down both halves of the top edge, drawn pixel by pixel: a brightness without a step, at any head.
    void sparkOf(const Frame& f) {
        sparkWas = f.spark < .9f;
        spark.v.IsVisible(sparkWas);
        if (!sparkWas) {
            painted = true;   // trim once, now that it is over
            lit = {}, litFor = {};   // the light's pixels, 0.3 MB at 150 %, are worked out again for the next spark
            return;
        }
        const std::array<float, 7> edge{ f.left, f.top, f.w, f.h, f.rTop, f.rBottom, s };
        if (edge != litFor) lit = shape::sparkLight(f, s), litFor = edge;
        const std::vector<uint32_t> picture = shape::sparkPicture(lit, f.spark);
        const bool drew = painted;
        paint(spark, lit.width, lit.height, Matrix3x2F::Identity(), [&](ID2D1DeviceContext* dc) {
            com_ptr<ID2D1Bitmap1> bitmap;
            check_hresult(dc->CreateBitmap({ (UINT32)lit.width, (UINT32)lit.height }, picture.data(), lit.width * 4,
                D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bitmap.put()));
            dc->DrawBitmap(bitmap.get(), nullptr, 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        });
        painted = drew;   // no trim between the spark's own frames
        spark.v.Size({ (float)lit.width, (float)lit.height });
        spark.v.Offset({ (float)(half + lit.left), (float)lit.top, 0 });
    }

    // an opacity on its way, on the curve of the mockup's press
    void fadeTo(Visual const& v, float to, int ms = 100) {
        auto a = c.CreateScalarKeyFrameAnimation();
        a.InsertKeyFrame(1, to, c.CreateCubicBezierEasingFunction({ 0, 0 }, { .58f, 1 }));
        a.Duration(std::chrono::milliseconds(ms));
        v.StartAnimation(L"Opacity", a);
    }

    // The button the mouse is on grows and the others step back; one held down shrinks. All in 100 ms, on the curve of the
    // mockup's press. A button added to the list in build() takes part without a rule of its own.
    void mouse(const Frame& f) {
        const auto curve = [&] { return c.CreateCubicBezierEasingFunction({ 0, 0 }, { .58f, 1 }); };
        for (Button* b : buttons) {
            // a row is as wide as the card, and the time bar nearly so: they never grow
            const bool wide = b == &seek || (b->is >= Control::Row0 && b->is <= Control::Row3);
            const bool item = menuItem(b->is) && !b->round;   // the menu's are text too: they never grow, and dim when held
            const bool text = item || b->is == Control::None;   // the word "Size" has no control: "nothing lit" must not be it
            // these keep the press they had; the time bar's dot is held, not pressed, and does not shrink
            const bool own = wide || text || b == &knob || b->is == Control::Open || b->is == Control::Circle;
            const bool off = dead(b->is, f.hasLyrics, f.extras);
            // The card's two, Deny and Allow or OK and Open, the small OKs and the pill's round Stop are capsules: under the mouse the word or the square alone grows, which is its other picture; held they darken
            const bool capsule = b == &answer[0] || b == &answer[1] || b == &pillOk || b == &helpSmall || b == &helpRound || b == &helpStop || b == &helpYes ||
                (b->is >= Control::Ok0 && b->is <= Control::Ok3);
            if (capsule) {
                const bool grown = f.lit == b->is && !reduced;
                b->pic[0].v.IsVisible(!grown);
                b->pic[1].v.IsVisible(grown);
                opacity(*b, f.pressed == b->is ? .84f : 1);
            }
            const float size = off || capsule ? 1 : f.pressed == b->is && !own ? .84f : f.lit == b->is && !wide && !text && !reduced ? kGrown : 1;
            // the circle never steps back, a dead button is dim already, and "Size" is part of its row
            const bool sizeRow = (b == &sizeWord && f.lit >= Control::Size80 && f.lit <= Control::Size110) ||
                (b == &timerWord && f.lit >= Control::Timer5 && f.lit <= Control::Timer60) ||
                (b == &screenWord && f.lit >= Control::Screen1 && f.lit <= Control::Screen4);
            bool part = sizeRow;   // and so are an entry's name and line of the API keys page, while a button of it is lit
            for (int i = 0; i < kKeys; i++) part |= b == &keyWord[i] && (f.lit == keyGet[i].is || f.lit == keyDo[i].is);
            const float dim = off ? .3f : f.lit != Control::None && f.lit != b->is && b->is != Control::Circle && !part ? .5f : 1;
            if (item) opacity(*b, f.pressed == b->is ? .6f : 1);
            if (size != b->size) {
                const float was = b->size == kGrown ? kGrown : 1, drawn = size == kGrown ? kGrown : 1;   // each picture's own size
                auto a = c.CreateVector3KeyFrameAnimation();
                // the other picture takes over from what showed, stretched on the way only
                if (was != drawn) a.InsertExpressionKeyFrame(0, was < drawn ? L"this.StartingValue * 0.9090909" : L"this.StartingValue * 1.1");
                a.InsertKeyFrame(1, { size / drawn, size / drawn, 1 }, curve());
                a.Duration(std::chrono::milliseconds(100));
                b->node.StartAnimation(L"Scale", a);
                b->pic[0].v.IsVisible(drawn != kGrown);
                b->pic[1].v.IsVisible(drawn == kGrown);
                b->size = size;
            }
            if (dim != b->dim) fadeTo(b->node, b->dim = dim);
        }
        // the time bar's green and its label come and go as the others step back
        if (const bool on = f.hover >= 0; on != barLit) {
            barLit = on;
            fadeTo(over.v, on ? 1.f : 0.f), fadeTo(tag.v, on ? 1.f : 0.f);
        }
        opacity(go, f.pressed == Control::Open ? .6f : 1);
    }

    // two pictures in one place change over (play and pause, "+" and check): the old one shrinks away in 100 ms, the new
    // one pops in over the next 400. g: seconds since the change
    static void flip(Button& on, Button& off, float g) {
        float offK = .3f, offA = 0, onK = 1, onA = 1;
        if (g < .1f) { offK = lerp(1, .3f, g / .1f); offA = 1 - g / .1f; }
        const float u = (g - .06f) / .4f;
        if (g < .46f) {
            if (u < 0) { onK = .3f; onA = 0; }
            else if (u < .42f) { onK = lerp(.3f, 1.08f, u / .42f); onA = u / .42f; }
            else onK = lerp(1.08f, 1, (u - .42f) / .58f);
        }
        for (Img& p : on.pic) p.v.Scale({ onK, onK, 1 });
        for (Img& p : off.pic) p.v.Scale({ offK, offK, 1 });
        opacity(on, onA);
        opacity(off, offA);
    }
    static void toggleGlyphs(Button& pauseG, Button& playG, const Frame& f) {
        const bool paused = f.music == Music::Paused;
        flip(paused ? playG : pauseG, paused ? pauseG : playG, f.glyph);
    }

    void frame(const Frame& f, const Content& k) {
        painted = false;
        const bool line = lineAlone(f);
        if (line && !atRest) restIn(kRest);   // what a freeze still holds of what went is let go then
        atRest = line;
        singing = f.lyrics && f.music == Music::Playing && f.look != Look::Strip;
        if (!hovered && f.lit != Control::None) hovered = dirty = true;   // paint it all again, grown ones too
        // another name is taken while the pill is there; as it goes, the last one stays on it
        const bool renamed = f.front == Front::Chat && k.who != onChat;
        if (renamed) onChat = k.who;
        if (dirty) {
            timesKey.clear();
            markKey.clear(), cardKey.clear(), signKey.clear(), saidKey.clear(), askedKey.clear();
            headKey.clear(), nextKey.clear(), discKey.clear(), messageKey.clear(), townKey.clear();
            for (Face& a : faces) a.key.clear();
            menuDrawn = callDrawn = markDrawn = -1;
            haveShape = false;
            chatPictures();
            onLines[2] = onLines[3] = L"\n";   // no line has a break in it: painted when next seen
        } else if (renamed) chatNamePicture();
        if (dirty || k.version != version) {
            words_(k);
            if (dirty) buttonPictures();
            // Claude's pill and card too: a lyric line is a new version, and the sessions are as they were
            if (dirty || k.sessions != onCard) claude(k);
            else if (k.limits != onLimits) spent(k);
            onCard = k.sessions, onLimits = k.limits;
            version = k.version;
        }
        if ((f.largeMusic.opacity > .01f && f.ly > .5f) || (f.slimMusic.opacity > .01f && f.lm > .5f)) lines_(k);
        if (dirty || k.cover != coverDrawn) {
            covers();
            coverDrawn = k.cover;
        }
        // with another card in front the frame has no lyrics: the microphone keeps its look while ours fades out
        if (f.front == Front::Music) micGreen = f.lyrics;
        const int shown = (f.extras.shuffle ? 1 : 0) | (f.extras.loop != Repeat::Off ? 2 : 0) | (f.extras.loop == Repeat::One ? 4 : 0) | (micGreen ? 8 : 0);
        if (dirty || shown != drawnSigns) signs(drawnSigns = shown);
        colour(shuf, f.extras.shuffle ? 0x1ed760 : 0x808080);
        colour(rep, f.extras.loop != Repeat::Off ? 0x1ed760 : 0x808080);
        for (Button* b : { &big[4], &mini[0] }) colour(*b, micGreen ? 0x1ed760 : 0xffffff);
        dirty = false;

        shapeOf(f);
        // the wheel's squish: all of it as one picture, about the island's top edge and the screen's middle; 1 at rest
        stage.CenterPoint({ (float)half, f.top * s, 0 });
        stage.Scale({ 1 + f.squish / std::max(1.f, f.w + shape::kFar * f.split), 1 - f.squish / std::max(1.f, f.h), 1 });
        const float right = f.left + f.w, mid = f.left + f.w / 2;
        const float y = std::round(f.top * s - phase);
        const float shade = clamp01((f.h - 40) / 100);
        caster.IsVisible(shade > 0);
        shadow.Opacity(shade);
        ringShape.FillBrush().as<CompositionColorBrush>().Color(rgba(0x3e3e3e, dark && f.h > 20 ? 1.f : 0.f));

        // large: a fixed layout, scaled with the island around its top centre
        const float ly = f.ly;
        auto large = [&](Group& g, const Layer& l, float height) {
            show(g, l.opacity, l.blur, kLW, height);
            if (l.opacity <= .01f) return;
            float k_ = reduced ? 1 : std::clamp(f.h / height, .8f, 1.04f);
            if (std::fabs(k_ - 1) < .003f) k_ = 1;   // at rest the pixels must map one to one
            g.node.Offset({ X(mid - kLW / 2), y, 0 });
            g.node.CenterPoint({ kLW / 2 * s, 0, 0 });
            g.node.Scale({ k_, k_, 1 });
        };
        large(lg, f.largeMusic, 200.5f + 50 * ly);
        above.IsVisible(f.largeMusic.opacity > .01f);
        above.Offset(lg.node.Offset()), above.CenterPoint(lg.node.CenterPoint()), above.Scale(lg.node.Scale()), above.Opacity(lg.node.Opacity());
        if (f.largeMusic.opacity > .01f) {
            lower.Offset({ 0, std::floor(50 * ly * s), 0 });
            words.Opacity(clamp01(ly * 2 - 1));
            const float run = (titleW + 28) / 31, ph = std::fmod(f.marquee, 2.8f + run);
            const float off = titleW > kVis && ph > 2.8f ? (ph - 2.8f) * 31 : 0;
            titleText.img.brush.Offset({ -off * s, 0 });
            titleText.stop[0].Color(rgba(0xffffff, off > .5f ? 0.f : 1.f));
            const float rise = f.lineAge < .32f ? easeLine(std::max(0.f, f.lineAge) / .32f) : 1;
            for (Fade* t : { &nowText, &nextText }) {
                t->img.brush.Offset({ 0, (1 - rise) * 9 * s });
                t->img.v.Opacity(rise);
            }
            times(f);
            toggleGlyphs(big[1], big[2], f);
            const bool saved = f.extras.saved == Saved::Yes;
            for (Button* b : { &plus, &check }) b->node.IsVisible(f.extras.saved != Saved::Off);
            flip(saved ? check : plus, saved ? plus : check, f.saveAge);
        }
        large(cg, f.largeClaude, claudeH);
        if (f.largeClaude.opacity > .01f) rows(k, f);
        large(mg, f.largeMenu, f.keys.open ? kKeysHeight : menuHeight(k.menu.demo, k.menu.screens > 1));
        if (f.largeMenu.opacity > .01f) drawMenu(k.menu, f.keys, f.update);
        large(nl, f.largeNote, kNoteCard);
        if (f.largeNote.opacity > .01f) noteLarge(f, k);
        if (f.largeHelp.opacity > .01f) helpLargeCard(f, k);   // first: it says how high the card is
        large(hl, f.largeHelp, helpCardH);
        for (int i = 0; i < 4; i++) today[i].is = todayButton(i, f.picking);
        large(tc, f.today, todayHeight(f.later, f.typing));
        if (f.today.opacity > .01f) todayCard(f, k);
        if (f.largeChat.opacity > .01f) messageCard(f, k);   // first: it says how high the card is
        else if (k.words.empty()) forget(message), messageKey.clear();   // no message: no picture of one is held
        large(mc, f.largeChat, messageH);

        // slim
        // what is at a slim pill's right end keeps its distance from the left one while the dot takes its room
        const float pillW = f.w - 12 * f.dot;
        show(nt, f.slimNote.opacity, f.slimNote.blur, f.w, 36.7f);
        if (f.slimNote.opacity > .01f) {
            nt.node.Offset({ X(f.left), y, 0 });
            notePill(f, k);
            centre(noteEnd, pillW - endIn, 18.35f);
            // on a pill still growing a meeting's name ends before the time
            if (f.note == NoteKind::Meeting)
                noteMark.v.Size({ std::min((float)noteMark.w, std::round(std::max(38.f, pillW - nameEndIn) * s)), (float)noteMark.h });
        }
        show(sm, f.slimMusic.opacity, f.slimMusic.blur, f.w, 38);
        if (f.slimMusic.opacity > .01f) {
            sm.node.Offset({ X(f.left), y, 0 });
            const float x0 = lerp(pillW / 2 - 40, pillW - 104, f.lm);
            centre(mini[0], x0, .35f + 18);
            centre(mini[1], x0 + 40, .35f + 18);
            centre(mini[2], x0 + 40, .35f + 18);
            centre(mini[3], x0 + 80, .35f + 18);
            toggleGlyphs(mini[1], mini[2], f);
            clip(lineText, pillW - 120 - 42.8f - 6, false);
            const float rise = f.lineAge < .32f ? easeLine(std::max(0.f, f.lineAge) / .32f) : 1;
            lineText.img.brush.Offset({ 0, (1 - rise) * 9 * s });
            lineText.img.v.Opacity(clamp01(f.lm * 2 - 1) * rise);
        }
        show(cl, f.slimClaude.opacity, f.slimClaude.blur, f.w, 36.7f);
        if (f.slimClaude.opacity > .01f) {
            cl.node.Offset({ X(f.left), y, 0 });
            // what is at the right of the state's word: the padding, or a finished one's OK
            const float end = pillDone ? kOkInset + kOkWidth + 8 + 4 * f.dot : 14, pin = pillPinned ? kPillPin : 0;
            const float room = std::max(0.f, pillW - 38 - 12 - stateW - end - tallyTake - pin);
            project.v.Size({ std::min((float)project.w, std::round((38 + room) * s) - std::floor(38 * s)), (float)project.h });
            centre(pinMark, 38 + std::min(nameW, room) + 10, 8.2f + 10.15f);
            const MenuBox ok = okBox(f.w, f.dot);
            centre(pillOk, ok.x + ok.w / 2, ok.y + ok.h / 2);
            centre(status, pillW - end - stateW / 2, 8.2f + 10.15f);
            if (tallyTake > 0) {   // on a pill still growing they wait until they are clear of the logo
                const float left = pillW - end - stateW - tallyTake;
                centre(tally, left + (tallyTake - 12) / 2, 8.2f + 10.15f);
                tally.v.Opacity(clamp01((left - 32) / 10));
            }
        }
        const bool there = sn.on;
        show(sn, f.slimNone.opacity, f.slimNone.blur, f.w, 36.7f);
        if (f.slimNone.opacity > .01f) {
            sn.node.Offset({ X(f.left), y, 0 });
            todayPill(f, k, there);
            for (Face& a : faces) {
                centre(a.right, pillW - a.endIn, 18.35f);
                // on a pill still growing a meeting's name ends before the time
                if (a.kind == 2) a.left.v.Size({ std::min((float)a.left.w, std::round(std::max(38.f, pillW - a.nameEndIn) * s)), (float)a.left.h });
            }
        }
        show(sw, f.slimChat.opacity, f.slimChat.blur, f.w, 36.7f);
        if (f.slimChat.opacity > .01f) {
            sw.node.Offset({ X(f.left), y, 0 });
            // on a pill still growing the name ends before the words at the right
            const float room = std::max(0.f, pillW - 38 - 12 - chatStateW - 14);
            chatName.v.Size({ std::min((float)chatName.w, std::round((38 + room) * s) - std::floor(38 * s)), (float)chatName.h });
            centre(chatState, pillW - 14 - chatStateW / 2, 8.2f + 10.15f);
        }

        show(hs, f.slimHelp.opacity, f.slimHelp.blur, f.w, 36.7f);
        if (f.slimHelp.opacity > .01f) {
            hs.node.Offset({ X(f.left), y, 0 });
            helpSlimPill(f, k, pillW);
            const MenuBox ok = okBox(f.w, f.dot), round = stopBox(f.w, f.dot);
            centre(helpSmall, ok.x + ok.w / 2, ok.y + ok.h / 2);
            centre(helpRound, round.x + round.w / 2, round.y + round.h / 2);
        }

        show(vw, f.slimVoice.opacity, f.slimVoice.blur, f.w, 36.7f);
        if (f.slimVoice.opacity > .01f) {
            vw.node.Offset({ X(f.left), y, 0 });
            talking(talkPill, f, 1, pillW / 2 * s, 18.35f * s + phase, 7, 23);
        }

        // cover and wave: the same elements in both looks, always in the top left and top right corners
        const float p = clamp01(f.p), here = f.shared.opacity * clamp01((f.h - 14) / 16);
        {
            const float side = lerp(23.4f, 64.7f, p);
            const bool slim = p < .001f;
            show(art, here * (1 - .56f * f.paused * p), f.shared.blur, side, side);
            art.node.Offset({ std::round(half + (f.left + lerp(9.4f, 24, p)) * s), std::round((f.top + lerp(6.65f, 24, p)) * s), 0 });
            art.node.CenterPoint({ side * s / 2, side * s / 2, 0 });
            const float k_ = 1 - .22f * f.paused * p;
            art.node.Scale({ k_, k_, 1 });
            Img& from = slim ? coverSlim : coverLarge;
            from.brush.Stretch(slim ? CompositionStretch::None : CompositionStretch::Fill);
            coverView.Brush(from.brush);
            coverView.Size(slim ? float2{ (float)coverSlim.w, (float)coverSlim.h } : float2{ side * s, side * s });
        }
        {
            const float bw = lerp(2.33f, 2.667f, p), pitch = lerp(3.667f, 4.667f, p), high = lerp(18, 33, p), cy = f.top + lerp(18.35f, 39.7f, p);
            const float x0 = right - 12 * f.dot * (1 - p) - lerp(9.7f, 27.6f, p) - (5 * pitch + bw);
            const float2 box{ 5 * pitch + bw + 4, high + 4 };
            show(wave, here * (1 - clamp01(f.lm) * (1 - p)), f.shared.blur, box.x, box.y);
            if (here > .01f) {
                const float ox = std::floor(half + (x0 - 2) * s), oy = std::floor((cy - high / 2 - 2) * s);
                const float dx = half + x0 * s - ox, dy = cy * s - oy;
                wave.node.Offset({ ox, oy, 0 });
                bars.Size({ std::ceil(box.x * s) + 2, std::ceil(box.y * s) + 2 });
                for (int i = 0; i < 6; i++) {
                    const float wd = lerp(2, bw, f.amp), bh = lerp(2, std::max(bw, f.bars[i] * high), f.amp);
                    barShape[i].Offset({ dx + (i * pitch + (bw - wd) / 2) * s, dy - bh / 2 * s });
                    barShape[i].Size({ wd * s, bh * s });
                    barShape[i].CornerRadius({ wd / 2 * s, wd / 2 * s });
                }
                barColour.StartPoint({ 0, dy - high / 2 * s });
                barColour.EndPoint({ 0, dy + high / 2 * s });
                auto mix = [&](const float (&colour)[3]) {   // grey #787878 when paused
                    auto ch = [&](int i) { return (uint8_t)std::lround(255 * lerp(120 / 255.f, colour[i], clamp01(f.amp))); };
                    return winrt::Windows::UI::Color{ 255, ch(0), ch(1), ch(2) };
                };
                barTop.Color(mix(k.waveTop));
                barFoot.Color(mix(k.waveFoot));
            }
        }
        // the second circle: its black disc is part of the outline, this is what sits on it
        {
            const float r2 = shape::circleRadius(f), born = clamp01((f.split - .15f) / .55f) * clamp01(r2 / 18.35f);
            show(circle, born, reduced ? 0 : (1 - born) * 6, shape::kPill, shape::kPill);
            // The node follows the circle's true place; its pictures are not painted again until that lies still. On a low
            // pill the circle is as high as the pill, and what sits on it shrinks with it about its middle.
            const float low = std::min(1.f, f.h / shape::kPill);
            const float x = half + (right - shape::kPill + shape::kFar * f.split - (1 - low) * (shape::kFar * f.split - onCircle::kMid)) * s;
            circle.node.Offset({ x - across, (f.top + (shape::circleMiddle(f) - onCircle::kMid)) * s - phase, 0 });
            circle.node.CenterPoint({ onCircle::kMid * s + across, onCircle::kMid * s + phase, 0 });
            circle.node.Scale({ low, low, 1 });
            if (x != circleX) circleX = x, still.Stop(), still.Start();
            opacity(glyph, (1 - f.circleCover) * (1 - f.circleSign));
            opacity(badge, f.circleCover * (1 - f.circleSign));
            opacity(chatSign, f.sign == Sign::Chat ? f.circleSign : 0);
            const bool voice = f.sign == Sign::Voice;
            talkCircle.v.Opacity(voice ? f.circleSign : 0);
            if (voice) talking(talkCircle, f, 4, onCircle::kMid * s + across, onCircle::kMid * s + phase, 3.667f, 18);
            const bool ours = f.sign != Sign::None && f.sign != Sign::Chat && !voice;
            if (ours) {
                const std::wstring key = std::to_wstring((int)f.sign) + L" " + std::to_wstring(f.timerLeft) + (f.timerEnded ? L"e" : L"") + L" " +
                    std::to_wstring((int)(f.timerShare * 500)) + L" " + std::to_wstring(f.meetingIn) + L" " + std::to_wstring(k.shot) +
                    std::to_wstring((int)k.call.app);
                if (key != signKey) signKey = key, signed_ = f, signedApp = k.call.app, noteSignPicture();
            }
            opacity(noteSign, ours ? f.circleSign : 0);
        }

        // The blue of a session at work pulsates: opacities alone, nothing is painted for a step. Any other state is at full.
        const float beat = !k.sessions.empty() && k.sessions[0].state == ClaudeState::Working ? f.pulse : 1;
        status.v.Opacity(beat);
        for (Img& i : orbit) i.v.Opacity(!k.sessions.empty() && urgent(k.sessions) == ClaudeState::Working ? f.pulse : 1);
        headWord.v.Opacity(f.pulse);   // these are only shown for a session at work
        for (Img& i : rowBlue) i.v.Opacity(f.pulse);

        dotOf(f);
        if (f.spark < .9f || sparkWas) sparkOf(f);
        mouse(f);
        // Seen now and not when a freeze on its way began: broken off, as its pictures were not copied
        if (freezing && std::any_of(groups.begin(), groups.end(), [](const Group* g) { return g->on && !g->was; })) unfreeze();
        // Is something to be painted, or seen, that was let go? Then the frame is drawn once more, on a new device. All of
        // it reaches the screen at once, when the thread pumps. No device to be had: it stays stale, and the next frame tries
        // again (the island must not end for it).
        if (!freezing && !line && (stale || std::any_of(groups.begin(), groups.end(), [](const Group* g) { return g->on && g->lost; }))) {
            try { thaw(); } catch (...) { d2d = nullptr, d3d = nullptr; return; }
            return frame(f, k);
        }
        if (painted) trim();
    }
};

Renderer::Renderer(HWND picture, float pxPerDip) : d(std::make_unique<Impl>()) {
    d->s = pxPerDip;
    d->start(picture);
}
Renderer::~Renderer() {
    if (d->still) d->still.Stop();
    if (d->quiet) d->quiet.Stop();
    if (d->rest) d->rest.Stop();
    if (d->loader) d->dw->UnregisterFontFileLoader(d->loader.get());
}

unsigned Renderer::cover(std::shared_ptr<const std::vector<uint32_t>> bgra, int width, int height) {
    // keep at most about 200 px: the largest it is ever shown is 64.7 DIP
    const int step = std::max(1, std::min(width, height) / 192), w = width / step, h = height / step;
    if (step > 1) {
        std::vector<uint32_t> shrunk((size_t)w * h, 0);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                unsigned sum[4] = {};
                for (int j = 0; j < step; j++)
                    for (int i = 0; i < step; i++) {
                        const uint32_t v = (*bgra)[(size_t)(y * step + j) * width + x * step + i];
                        for (int k = 0; k < 4; k++) sum[k] += v >> (8 * k) & 255;
                    }
                for (int k = 0; k < 4; k++) shrunk[(size_t)y * w + x] |= (sum[k] / (step * step)) << (8 * k);
            }
        bgra = std::make_shared<const std::vector<uint32_t>>(std::move(shrunk));
    }
    d->pixels = std::move(bgra);
    d->pixelW = w;
    d->pixelH = h;
    return ++d->coverId;
}

unsigned Renderer::cover(const uint32_t* bgra, int width, int height) {
    return cover(std::make_shared<const std::vector<uint32_t>>(bgra, bgra + (size_t)width * height), width, height);
}

unsigned Renderer::shot(const uint32_t* bgra, int side) {
    d->shotPixels.assign(bgra, bgra + (size_t)side * side);
    d->shotSide = side;
    return ++d->shotId;
}

float Renderer::lineWidth(const std::wstring& line) { return d->textWidth(oneLine(line), d->lyric); }

Metrics Renderer::measure(const Content& c) {
    Metrics m;
    m.title = d->textWidth(oneLine(c.title), d->title);
    m.widestLine = std::max(lineWidth(c.line), lineWidth(c.nextLine));
    if (!c.sessions.empty()) {
        const Session& s = c.sessions[0];
        const float who = d->textWidth(oneLine(s.project), d->name), state = d->textWidth(stateWord(s.state), d->name);
        const float take = d->tallyWidth(c.limits);   // the limits use the spare room first, then widen the pill
        // a finished one's OK and a pinned one's pin take their own room
        const float more = std::ceil((s.state == ClaudeState::Done ? kOkInset + kOkWidth + 8 - 14 : 0) + (s.pinned ? kPillPin : 0));
        m.claudeSlim = std::clamp(10 + 20 + 8 + std::ceil(who) + 12 + std::round(state) + 14 + 12 + take + more, 230.f, 300.f + take + more);
        m.claudeLines = d->textLines(s);
        const CardTop top = cardTop(s, m.claudeLines);
        m.claudeLimit = limited(top, c.limits);
        m.claudeLarge = claudeHeight(top.lines, std::min<int>(4, (int)c.sessions.size() - 1), top.buttons(), m.claudeLimit);
    }
    if (c.sky) m.townX = d->townX(c);
    if (!c.words.empty()) {
        m.chatLines = m.chatBubbles = 0;
        for (const auto& [one, all] : d->spokenBubbles(c.words)) m.chatLines += std::clamp(all, 1, 4), ++m.chatBubbles;
    }
    if (!c.help.say.empty() || c.help.asks) m.helpLines = d->helpLines(c.help.say), m.helpSlim = d->helpWide(c.help);
    if (!c.who.empty()) {   // laid out as Claude's; "WhatsApp" fits the pill as it is
        const float who = d->textWidth(oneLine(c.who), d->name), news = d->textWidth(L"New message", d->name);
        m.chatSlim = std::clamp(10 + 20 + 8 + std::ceil(who) + 12 + std::round(news) + 14 + 12, kChatPill, kChatPillMost);
    }
    if (!c.meeting.empty()) {   // calendar, name and time
        const float named = 38 + std::ceil(d->textWidth(oneLine(c.meeting), d->name));
        m.meetingSlim = std::clamp(named + d->afterName(), 193.f, kMeetingPillMost);
        // the empty island's before it: 12, the start and 14
        m.soonSlim = std::clamp(named + 12 + std::round(d->figures(nullptr, c.meetingAt, d->name, 0, 0, 0)) + 14, 193.f, kMeetingPillMost);
    }
    return m;
}

void Renderer::draw(const Frame& f, const Content& c) { d->frame(f, c); }

unsigned Renderer::draws() const { return d->surfaces; }
unsigned Renderer::emptied() const { return d->emptyings; }
bool Renderer::awake() const { return d->gfx != nullptr; }
int Renderer::offscreen() const {
    return (int)std::count_if(d->sources.begin(), d->sources.end(), [](CompositionVisualSurface const& v) { return v.SourceSize().x > 0; });
}
void Renderer::moving(bool on) { d->inMotion = on; }
void* Renderer::stage() const { return winrt::get_abi(d->stage); }

static int seen(Visual const& v, float at) {
    if (!v.IsVisible() || v.Opacity() == 0) return 0;
    int n = v.Opacity() == at;
    if (const auto parent = v.try_as<ContainerVisual>())
        for (auto&& child : parent.Children()) n += seen(child, at);
    return n;
}
int Renderer::seenAt(float opacity) const { return seen(d->root, opacity); }

void Renderer::paintSlim(ID2D1DeviceContext* dc, float width, const Session* claude, uint32_t atWork, float strength) {
    Impl d;   // the text styles are all that painting words takes: no window, no compositor
    d.fonts();
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->SetTextRenderingParams(d.textParams.get());
    if (!claude) {
        d.chatLogo(dc);
        d.chatWho(dc);
        d.chatNews(dc, width - 14 - d.textWidth(L"New message", d.name), 8.2f);
    } else {   // as claude() has it
        const wchar_t* const word = stateWord(claude->state);
        svg(dc, 10, 8.35f, 20, 20, "20 20", burst());
        d.html(dc, claude->project, d.name, 38, 8.2f + d.name.baseline, 0xffffff);
        const bool works = claude->state == ClaudeState::Working;
        d.html(dc, word, d.name, width - 14 - d.textWidth(word, d.name), 8.2f + d.name.baseline,
            works ? atWork : stateColour(claude->state), works ? strength : 1);
    }
    d.dw->UnregisterFontFileLoader(d.loader.get());
}

void Renderer::paintCard(ID2D1DeviceContext* dc, const std::vector<Session>& sessions, uint32_t atWork, float strength, bool whole, const Limits& limits) {
    Impl d;
    d.fonts();
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->SetTextRenderingParams(d.textParams.get());
    const Part still = whole ? Part::All : Part::Rest;
    d.headPicture(dc, sessions[0], still, atWork);
    if (sessions[0].state != ClaudeState::Done) d.arrow(dc, sessions[0].state);
    if (!whole) d.headLine(dc, sessions[0].state, Part::Blue, atWork, strength);
    D2D1_MATRIX_3X2_F place;
    dc->GetTransform(&place);
    d.s = place._11;   // the lines step by this picture's whole pixels
    const CardTop top = cardTop(sessions[0], d.textLines(sessions[0]));
    if (top.lines) d.textPicture(dc, sessions[0], top.lines);
    d.pinPicture(dc, topPin(!top.done), 16, sessions[0].pinned);
    for (const Control c : { Control::Deny, Control::Allow, Control::Ok, Control::Open }) {
        const bool there = c == Control::Deny ? top.deny : c == Control::Allow ? top.allow : top.done;
        if (there) d.answerPicture(dc, c, answerBox(c, top), 1);
    }
    if (limited(top, limits))
        d.limitPicture(dc, limits, claudeHeight(top.lines, (int)sessions.size() - 1, top.buttons(), true) - 38);
    for (size_t i = 1; i < sessions.size(); i++) {
        const float y = claudeRows(top.lines, top.buttons()) + 30.f * (i - 1);
        d.rowPicture(dc, sessions[i], y, L"1:15", 1, still, atWork);   // any time will do
        if (sessions[i].state == ClaudeState::Done) d.okPicture(dc, rowOk(y), d.strong);
        d.pinPicture(dc, rowPin(y), 14, sessions[i].pinned);
        if (!whole) d.rowPicture(dc, sessions[i], y, L"1:15", strength, Part::Blue, atWork);
    }
    d.dw->UnregisterFontFileLoader(d.loader.get());
}

void Renderer::paintSign(ID2D1DeviceContext* dc, const Frame& f) {
    Impl d;
    d.fonts();
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->SetTextRenderingParams(d.textParams.get());
    com_ptr<ID2D1Factory> factory;   // rings and rounded corners are geometries
    dc->GetFactory(factory.put());
    d.d2f = factory.as<ID2D1Factory1>();
    d.signAt(dc, f);
    d.dw->UnregisterFontFileLoader(d.loader.get());
}

void Renderer::redraw(float pxPerDip) {
    d->s = pxPerDip;
    d->size();
}
void Renderer::darkBehind(bool dark) {
    d->dark = dark;
    d->haveShape = false;
}
void Renderer::reducedMotion(bool on) { d->reduced = on; }
