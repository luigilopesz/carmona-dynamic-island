// The pictures of docs\readme, made by the program's own Logic and Renderer on a window that is never shown. What the
// renderer's stage holds is read back with its transparency; docs\readme\make.py lays it on a backdrop and draws the
// pointer. Everything in them is made up, and nothing comes on the screen. Time is made up too, so a run is like the last.
//   readme_shots <folder>
#include "../src/render.cpp"   // whole, as its stage visual is what is read back
#include "../src/demo.h"
#include "../src/logic.h"
#include <dwmapi.h>
#include <wincodec.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <cstdio>
#include <filesystem>
#include <memory>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

// The stage is private to the renderer; naming it in an explicit instantiation is the one way in that changes nothing there.
ContainerVisual stageOf(Renderer&);
template <auto Inside> struct Peek { friend ContainerVisual stageOf(Renderer& r) { return (r.*Inside)->stage; } };
template struct Peek<&Renderer::d>;

namespace {

namespace fs = std::filesystem;

// ---------------------------------------------------------------- what is made up

const Song kHarbour{ L"Slow Harbour", L"Marin Vale", 232, 84, true, 0xffc27a, 0xff5d8f,
    "<defs><linearGradient id='sky' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#2a1d6e'/><stop offset='.55' stop-color='#d94f86'/>"
    "<stop offset='1' stop-color='#ffb566'/></linearGradient><linearGradient id='sea' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#4a2a78'/>"
    "<stop offset='1' stop-color='#140f3a'/></linearGradient></defs>"
    "<rect width='64' height='64' fill='url(#sky)'/><circle cx='32' cy='39' r='15' fill='#ffe0a3'/><rect y='39' width='64' height='25' fill='url(#sea)'/>"
    "<g fill='#ffc98a'><rect x='18' y='42' width='28' height='2.2' rx='1.1'/><rect x='23' y='47' width='18' height='2.2' rx='1.1' opacity='.75'/>"
    "<rect x='27' y='52' width='10' height='2.2' rx='1.1' opacity='.5'/><rect x='30' y='57' width='4' height='2.2' rx='1.1' opacity='.3'/></g>" };
const Song kLanterns{ L"Paper Lanterns", L"Isla Fenn", 205, 61, true, 0x7dffd1, 0x2fb4ff,
    "<defs><linearGradient id='night' x1='0' y1='0' x2='1' y2='1'><stop offset='0' stop-color='#0c4a5e'/><stop offset='1' stop-color='#07142e'/></linearGradient>"
    "<radialGradient id='warm'><stop offset='0' stop-color='#fff2c4'/><stop offset='.6' stop-color='#ffb35c'/><stop offset='1' stop-color='#f06a4e'/></radialGradient>"
    "<radialGradient id='cool'><stop offset='0' stop-color='#d6fff1'/><stop offset='1' stop-color='#22b8a6'/></radialGradient></defs>"
    "<rect width='64' height='64' fill='url(#night)'/><circle cx='22' cy='25' r='14' fill='url(#warm)'/><circle cx='45' cy='38' r='11' fill='url(#cool)' opacity='.92'/>"
    "<circle cx='27' cy='50' r='6' fill='url(#warm)' opacity='.8'/><circle cx='47' cy='14' r='4' fill='url(#cool)' opacity='.6'/>" };
const Song kGlasswing{ L"Glasswing", L"Juno Marsh", 251, 112, true, 0xcfa4ff, 0xff6fc4,
    "<defs><linearGradient id='ground' x1='0' y1='1' x2='1' y2='0'><stop offset='0' stop-color='#120c3c'/><stop offset='1' stop-color='#4b2aa6'/></linearGradient>"
    "<linearGradient id='one' x1='0' y1='0' x2='1' y2='1'><stop offset='0' stop-color='#ff9ad5'/><stop offset='1' stop-color='#8b5cff'/></linearGradient>"
    "<linearGradient id='two' x1='0' y1='0' x2='1' y2='1'><stop offset='0' stop-color='#8ff3ff'/><stop offset='1' stop-color='#4d7bff'/></linearGradient></defs>"
    "<rect width='64' height='64' fill='url(#ground)'/><path d='M32 34C26 14 12 8 7 14s2 24 25 20z' fill='url(#one)'/>"
    "<path d='M32 34C40 16 54 10 58 17S52 38 32 34z' fill='url(#two)' opacity='.95'/><path d='M32 34C18 34 13 46 18 52s15-3 14-18z' fill='url(#two)' opacity='.8'/>"
    "<path d='M32 34c13 2 19 12 15 18s-15 0-15-18z' fill='url(#one)' opacity='.85'/><circle cx='32' cy='34' r='2.6' fill='#fff'/>" };

const wchar_t* const kAsk = L"npm test";   // a Bash command: its card has Deny and Allow

Session session(const char* id, const wchar_t* project, ClaudeState state, double since) {
    const bool asks = state == ClaudeState::Needs;
    return { id, project, asks ? kAsk : L"", state, since, asks ? 1u : 0u, asks };
}

// A wave that comes round again after `period` seconds (a whole number of half seconds): two swells for each bar, each a
// whole number of times in it, and a beat twice a second.
void wave(double t, double period, float (&bars)[6]) {
    constexpr double outline[6] = { .63, .38, .81, .58, .47, .16 }, tau = 6.283185307179586;
    const double beat = std::exp(-5 * std::fmod(t * 2, 1.0));
    for (int i = 0; i < 6; i++) {
        const double slow = std::round(period * (1.1 + .23 * i)) / period, fast = std::round(period * (2.9 + .41 * i)) / period;
        bars[i] = (float)std::clamp(outline[i] * (.6 + .34 * std::sin(tau * slow * t + 2.1 * i) + .24 * std::sin(tau * fast * t + i))
            + (i % 2 ? .18 : .34) * beat, 0.0, 1.0);
    }
}

// ---------------------------------------------------------------- the island, joined as App joins it

unsigned g_version = 0;   // one renderer for every scene: each content is a new one to it

struct Island {
    Renderer& renderer;
    const Song& song;
    Logic logic;
    Content content;
    std::vector<Session> sessions;
    Extras extras{ false, true, Repeat::Off, true, Saved::No, true };
    double start, widest;

    Island(Renderer& r, const Song& s, double now, const wchar_t* line = L"", const wchar_t* next = L"", bool lyrics = false)
        : renderer(r), song(s), start(now) {
        content.title = s.title;
        content.artist = s.artist;
        content.line = line;
        content.nextLine = next;
        content.menu = { 100, false, true, false };
        for (int i = 0; i < 3; i++) {
            content.waveTop[i] = (s.waveTop >> (16 - 8 * i) & 255) / 255.f;
            content.waveFoot[i] = (s.waveFoot >> (16 - 8 * i) & 255) / 255.f;
        }
        content.cover = r.cover(art(s).data(), 192, 192);
        widest = std::max(r.lineWidth(line), r.lineWidth(next));
        logic.mode(lyrics);
        logic.newSong(now);
        measure();
        tell(now);
    }
    void measure() {
        content.version = ++g_version;
        Metrics m = renderer.measure(content);
        m.widestLine = (float)widest;
        logic.metrics(m);
    }
    bool refill() {
        std::vector<Session> shown = logic.shown();
        if (shown.empty()) shown = content.sessions;   // the last ones stay on the surfaces while they fade out
        const bool same = std::equal(shown.begin(), shown.end(), content.sessions.begin(), content.sessions.end(), [](const Session& a, const Session& b) {
            return a.id == b.id && a.state == b.state && a.since == b.since;
        });
        if (same) return false;
        content.sessions = std::move(shown);
        measure();
        return true;
    }
    // the player or the sessions did something
    void tell(double now) {
        refill();
        logic.music(Music::Playing, true, now);
        logic.track(song.pos + now - start, song.dur, now);
        logic.sessions(sessions, now);
        logic.player(extras, now);
    }
    Frame draw(double now, double period) {
        float bars[6];
        wave(now, period, bars);
        logic.levels(bars);
        Frame f = logic.step(now);
        if (refill()) f = logic.step(now);
        renderer.draw(f, content);
        return f;
    }
    // thirty frames a second from `from` to `to`, none of them kept; the last one is returned
    Frame play(double from, double to, double period = 4) {
        Frame f;
        for (double t = from; t <= to + 1e-9; t += 1.0 / 30) f = draw(t, period);
        return f;
    }
};

// ---------------------------------------------------------------- reading the stage back

void pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) TranslateMessage(&msg), DispatchMessageW(&msg);
        DwmFlush();
    } while (GetTickCount64() < end);
}

struct Camera {
    com_ptr<ID3D11Device> d3d;
    com_ptr<ID3D11DeviceContext> context;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice device{ nullptr };
    com_ptr<IWICImagingFactory> wic;

    Camera() {
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
            D3D11_SDK_VERSION, d3d.put(), nullptr, context.put()));
        com_ptr<IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(d3d.as<IDXGIDevice>().get(), inspectable.put()));
        device = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), wic.put_void()));
    }

    // That part of the stage, in its own pixels, as a PNG whose colours are not multiplied by their alpha.
    void shoot(Renderer& renderer, const RECT& part, const fs::path& file) {
        using namespace winrt::Windows::Graphics::Capture;
        pump(1);
        pump(1);   // what was just drawn is composed
        const auto item = GraphicsCaptureItem::CreateFromVisual(stageOf(renderer));
        const auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(device,
            winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, item.Size());
        const auto capture = pool.CreateCaptureSession(item);
        capture.StartCapture();
        Direct3D11CaptureFrame frame{ nullptr };
        for (const ULONGLONG began = GetTickCount64(); !(frame = pool.TryGetNextFrame());) {
            if (GetTickCount64() - began > 5000) throw winrt::hresult_error(E_FAIL, L"no frame captured");
            pump(1);
        }
        com_ptr<ID3D11Texture2D> texture, staging;
        check_hresult(frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()->GetInterface(
            winrt::guid_of<ID3D11Texture2D>(), texture.put_void()));
        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ, desc.MiscFlags = 0;
        check_hresult(d3d->CreateTexture2D(&desc, nullptr, staging.put()));
        context->CopyResource(staging.get(), texture.get());
        if (part.left < 0 || part.top < 0 || part.right > (LONG)desc.Width || part.bottom > (LONG)desc.Height)
            throw winrt::hresult_error(E_FAIL, L"the stage is smaller than the picture");
        D3D11_MAPPED_SUBRESOURCE map;
        check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &map));
        const int w = part.right - part.left, h = part.bottom - part.top;
        std::vector<uint32_t> px((size_t)w * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint32_t p = *(const uint32_t*)((const BYTE*)map.pData + (part.top + y) * map.RowPitch + (part.left + x) * 4), a = p >> 24;
                uint32_t out = a << 24;
                for (int shift : { 0, 8, 16 })
                    if (a) out |= std::min(255u, ((p >> shift & 255) * 255 + a / 2) / a) << shift;
                px[(size_t)y * w + x] = out;
            }
        context->Unmap(staging.get(), 0);
        capture.Close();
        pool.Close();

        com_ptr<IWICStream> stream;
        com_ptr<IWICBitmapEncoder> encoder;
        com_ptr<IWICBitmapFrameEncode> picture;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check_hresult(wic->CreateStream(stream.put()));
        check_hresult(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE));
        check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        check_hresult(encoder->CreateNewFrame(picture.put(), nullptr));
        check_hresult(picture->Initialize(nullptr));
        check_hresult(picture->SetSize(w, h));
        check_hresult(picture->SetPixelFormat(&format));
        check_hresult(picture->WritePixels(h, w * 4, w * h * 4, (BYTE*)px.data()));
        check_hresult(picture->Commit());
        check_hresult(encoder->Commit());
    }
};

fs::path numbered(const fs::path& folder, int i) {
    wchar_t name[16];
    swprintf_s(name, L"%03d.png", i);
    return folder / name;
}

fs::path emptied(const fs::path& folder) {
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder;
}

FILE* list(const fs::path& file) {
    FILE* out = nullptr;
    if (_wfopen_s(&out, file.c_str(), L"w") || !out) throw winrt::hresult_error(E_FAIL, L"cannot write the list");
    return out;
}

// ---------------------------------------------------------------- the stills: one state each, as the logic gets there

constexpr float kScale = 2;       // 200 %
constexpr int kStageHalf = 520;   // the stage's middle, the screen's, at that scale: render.cpp's 260 DIP

void stills(Renderer& renderer, Camera& camera, const fs::path& folder) {
    const RECT all{ 0, 0, 2 * kStageHalf, 1080 };   // the menu is the tallest of them
    double now = 100;
    // `rest`: the pointer lies here from then on, and the island answers as to a mouse
    auto shoot = [&](const char* name, Island& island, double until, const Frame* last = nullptr) {
        Frame f = last ? *last : island.play(now, until);
        f.pulse = 1;   // what is blue pulsates: a still has it at its strongest
        renderer.draw(f, island.content);
        pump(400);   // the fades of the buttons, and the circle painted for where it lies
        camera.shoot(renderer, all, folder / (std::string(name) + ".png"));
    };
    auto rest = [&](Island& island, double from, float x, float y) {
        island.logic.pointer(x, y + 60, from);
        island.logic.pointer(x, y, from + .01);
    };
    const wchar_t* const sea = L"we let the harbour keep the light", *const home = L"and every tide comes home to me";
    const wchar_t* const boats = L"fold the evening into paper boats", *const town = L"and float them past the sleeping town";
    {
        Island i(renderer, kHarbour, now);
        shoot("slim", i, now + 2.13);
    }
    now += 100;
    {
        Island i(renderer, kHarbour, now, sea, home, true);
        shoot("lyrics", i, now + 2.13);
    }
    now += 100;
    {
        Island i(renderer, kHarbour, now);
        i.extras = { true, true, Repeat::Off, true, Saved::Yes, true };
        i.tell(now);
        i.play(now, now + 1);
        rest(i, now + 1, 70, 30);
        const Frame f = i.play(now + 1.1, now + 3.3);
        shoot("player", i, 0, &f);
    }
    now += 100;
    {
        Island i(renderer, kLanterns, now, boats, town, true);
        i.play(now, now + 1);
        rest(i, now + 1, -80, 30);   // on the words: the buttons are at the right end
        const Frame f = i.play(now + 1.1, now + 3.3);
        shoot("player-lyrics", i, 0, &f);
    }
    now += 100;
    {
        Island i(renderer, kLanterns, now);
        i.sessions = { session("a", L"my-app", ClaudeState::Working, now) };
        i.tell(now);
        shoot("both", i, now + 2.6);
    }
    now += 100;
    {
        Island i(renderer, kGlasswing, now);
        i.sessions = { session("a", L"my-app", ClaudeState::Needs, now) };
        i.tell(now);
        shoot("needs-you", i, now + 3.1);   // the spark is over and Claude has the pill
    }
    now += 100;
    {
        Island i(renderer, kGlasswing, now);
        i.sessions = { session("a", L"my-app", ClaudeState::Needs, now), session("b", L"garden-notes", ClaudeState::Working, now - 252) };
        i.tell(now);
        i.play(now, now + 2);
        rest(i, now + 2, 30, 30);
        const Frame f = i.play(now + 2.1, now + 4.3);
        shoot("card", i, 0, &f);
    }
    now += 100;
    {   // full screen: only the line, and the spark still runs on it
        Island i(renderer, kHarbour, now);
        i.logic.fullScreen(true, now);
        i.play(now, now + 2);
        i.sessions = { session("a", L"my-app", ClaudeState::Needs, now + 2) };
        i.tell(now + 2);
        const Frame f = i.play(now + 2, now + 2.2);   // the spark as it opens out from the middle
        shoot("line", i, 0, &f);
    }
    now += 100;
    {
        Island i(renderer, kHarbour, now);
        i.play(now, now + 1);
        i.content.menu.key = L"Right Ctrl";
        i.content.menu.screens = 2;   // two monitors, the island on the first
        i.logic.screens(2, 0, now + 1);
        i.logic.rightClick(0, 29, false, now + 1);
        const Frame f = i.play(now + 1, now + 2.6);
        shoot("menu", i, 0, &f);
    }
    now += 100;
    {   // the menu's API keys page: two keys that work, Spotify connected, no calendar yet
        Island i(renderer, kHarbour, now);
        i.play(now, now + 1);
        i.logic.rightClick(0, 29, false, now + 1);
        i.play(now + 1, now + 2);
        const float y = 11.3f + menuBox(Control::ApiKeys).y + 20;   // a click on that row of the menu
        i.logic.pointer(0, y, now + 2);
        i.logic.press(0, y, now + 2);
        i.logic.release(0, y, now + 2);
        const KeyLine has[kKeys] = { KeyLine::Works, KeyLine::Works, KeyLine::Works, KeyLine::None };
        for (int n = 0; n < kKeys; ++n) i.logic.apiKey(n, has[n], now + 2);
        const Frame f = i.play(now + 2, now + 3.6);
        shoot("keys", i, 0, &f);
    }
    for (const bool asks : { false, true }) {   // the assistant: its pill while it does a step, its card before it sends
        now += 100;
        Island i(renderer, kHarbour, now);
        Assistant::News news;
        news.state = asks ? Helping::Asking : Helping::Doing;
        news.say = asks ? L"Your message to Marin is written and the file is attached." : L"Clicking \x201C" L"Attach\x201D";
        news.ask = asks ? L"Click \x201CSend\x201D?" : L"";
        i.content.help = { news.say, news.ask, L"Right Alt", asks, true, false, !asks };
        i.measure();
        i.logic.assistant(news, { 300, 420, 360, 450 }, now);   // what is ringed: far from the island
        shoot(asks ? "assistant-card" : "assistant-pill", i, now + 2.6);
    }
    now += 100;
    {   // a message has come
        Island i(renderer, kGlasswing, now);
        i.content.who = L"Marin Vale";
        i.measure();
        i.logic.chat(1, true, now, i.content.who);
        shoot("whatsapp", i, now + 3.1);   // the spark is over, WhatsApp's pill is out
    }
    for (const bool song : { false, true }) {   // a dictation: the wave in the pill, and on the circle beside a song
        now += 100;
        Island i(renderer, kHarbour, now);
        if (!song) i.logic.music(Music::None, false, now);
        Dictation::News news;
        news.state = Dictating::Listening;
        i.logic.dictation(news, now + 1);
        Frame f{};
        for (double t = now + 1; t < now + 3; t += 1 / 60.) {
            i.logic.voice(.1f + .9f * (float)std::abs(std::sin(t * 9) * std::sin(t * 3.7)));
            f = i.play(t, t + 1 / 60.);
        }
        shoot(song ? "dictation-song" : "dictation", i, 0, &f);
    }
    now += 100;
    {   // 25 minutes chosen, seven of them gone
        Island i(renderer, kLanterns, now);
        i.logic.timer(25 * 60, now);
        now += 430, i.start = now;   // the song is where it was picked
        i.tell(now);
        shoot("timer", i, now + 2.6);
    }
    now += 100;
    {   // it starts in 5 minutes: its pill comes by itself, and the mouse resting on it opens the card
        Island i(renderer, kHarbour, now);
        i.content.meeting = L"Design review", i.content.meetingTime = L"14:00 - 14:30";
        i.measure();
        i.logic.meeting("m", now + 300, now + 2100, now);
        i.play(now, now + 2);
        rest(i, now + 2, 0, 30);
        const Frame f = i.play(now + 2.1, now + 4.3);
        shoot("meeting", i, 0, &f);
    }
    now += 100;
    {   // just connected: the short note borrows the pill
        Island i(renderer, kHarbour, now);
        i.content.device = L"Headphones", i.content.devicePercent = 80;
        i.measure();
        i.logic.notice(NoteKind::Headphones, 5, now);
        shoot("headphones", i, now + 2.13);
    }
    for (const bool open : { false, true }) {   // nothing on: the pill with the time and the weather, and the card a click opens
        now += 100;
        Island i(renderer, kHarbour, now);
        i.logic.music(Music::None, false, now);
        i.content.time = L"14:32", i.content.day = L"Mon 28 Dec", i.content.date = L"Monday, 28 December";
        i.content.sky = Sky{ 24, 2, true };
        i.content.meeting = L"Design review", i.content.meetingAt = L"15:30";
        i.measure();
        i.logic.meeting("m", now + 3 * 3600, now + 4 * 3600, now);
        i.play(now, now + 1);
        i.logic.pointer(0, 5, now + 1);   // to the top of the screen: the pill comes
        i.play(now + 1, now + 2);
        i.logic.pointer(0, 29, now + 2);
        if (open) i.logic.press(0, 29, now + 2), i.logic.release(0, 29, now + 2);
        i.play(now + 2, now + 3.5);
        i.logic.pointer(0, open ? 100.f : 29.f, now + 3.5);   // on the card, on nothing that lights
        const Frame f = i.play(now + 3.5, now + 4);
        shoot(open ? "today-card" : "today-pill", i, 0, &f);
    }
    now += 100;
    {   // the card ends in the limits where it has no Deny and Allow: here a finished one's answer
        Island i(renderer, kHarbour, now);
        i.content.limits = { 42, 61, L"22:40" };
        i.sessions = { { "a", L"my-app", L"The settings page follows the system theme now. All 42 tests pass.", ClaudeState::Done, now },
                       session("b", L"garden-notes", ClaudeState::Working, now - 252) };
        i.tell(now);
        i.play(now, now + 2);
        rest(i, now + 2, 30, 30);
        i.play(now + 2.1, now + 4.3);
        i.logic.pointer(0, 244, now + 4.3);   // down on the limits, where nothing lights up and greys the rest
        const Frame f = i.play(now + 4.4, now + 5.4);
        shoot("limits", i, 0, &f);
    }
}

// ---------------------------------------------------------------- the hero: one loop of the island's day

struct Point { float x, y; };
constexpr Point kAway{ 190, 300 };   // the pointer's rest: below the picture

// Where the pointer goes: from where it was to `to` between `from` and `until`, bowed a little, as a hand moves.
struct Move { double from, until; Point to; float bow; };
constexpr Move kMoves[] = {
    { .45, 1.35, { 72, 31 }, 14 },     // onto the pill: it rests there, and the player opens
    { 2.25, 2.85, { 122, 67 }, -6 },   // to the "+", clear of the time bar
    { 3.75, 4.55, { 300, 290 }, -14 }, // and away
    { 7.45, 8.25, { 44, 32 }, 14 },    // to Claude's pill: the card opens
    { 10.45, 11.15, kAway, 12 },
};
Point pointerAt(double u) {
    Point at = kAway;
    for (const Move& m : kMoves) {
        if (u <= m.from) break;
        const double k = std::min(1.0, (u - m.from) / (m.until - m.from)), e = k * k * k * (10 - 15 * k + 6 * k * k);   // no jerk
        const float dx = m.to.x - at.x, dy = m.to.y - at.y, side = (float)(m.bow * std::sin(3.14159265 * e) / std::max(1.f, std::hypot(dx, dy)));
        at = { at.x + (float)e * dx - side * dy, at.y + (float)e * dy + side * dx };
    }
    return at;
}

void hero(Renderer& renderer, Camera& camera, const fs::path& folder) {
    constexpr double kRound = 12.5;
    constexpr int kFrames = (int)(kRound * 30);
    const RECT all{ 0, 0, 2 * kStageHalf, 520 };
    const fs::path frames = emptied(folder / L"hero");
    FILE* const out = list(folder / L"hero.txt");   // the pointer's tip on each frame, in the stage's pixels
    Island island(renderer, kHarbour, 2000);
    island.play(1998, 1999.9);   // the pill is there before the first loop begins
    Control lit = Control::None;
    // twice round, and the second time is kept: it starts as it ends. One frame more shows that it does.
    for (int loop = 0; loop < 2; loop++)
        for (int i = 0; i < kFrames + loop; i++) {
            const double u = i / 30.0, now = 2000 + loop * kRound + u;
            auto happens = [&](double at, std::vector<Session> sessions) {
                if (i != (int)std::lround(at * 30)) return;
                island.sessions = std::move(sessions);
                island.tell(now);
            };
            happens(4.9, { session("a", L"my-app", ClaudeState::Working, now) });
            happens(6.3, { session("a", L"my-app", ClaudeState::Needs, now) });
            happens(11.15, {});   // answered, and done: the song has the island again
            const Point p = pointerAt(u);
            island.logic.pointer(p.x, p.y, now);
            const Frame f = island.draw(now, kRound);
            if (!loop) continue;
            // the buttons' own fades run in real time, 100 ms: let them end before the next look
            if (i == 0 || f.lit != lit) pump(200);
            lit = f.lit;
            camera.shoot(renderer, all, numbered(frames, i));
            fprintf(out, "%.2f %.2f\n", kStageHalf + p.x * kScale, p.y * kScale);
        }
    fclose(out);
}

// ---------------------------------------------------------------- the circle coming out, and going back

void split(Renderer& renderer, Camera& camera, const fs::path& folder) {
    constexpr float kBig = 4;
    constexpr double kRound = 2.5, kSlow = 4;   // seconds of the island, shown four times as long
    constexpr int kFrames = (int)(kRound * kSlow * 30);
    const fs::path frames = emptied(folder / L"split");
    FILE* const out = list(folder / L"split.txt");   // split, and the pill's right end in the picture's pixels
    renderer.redraw(kBig);
    const int half = (int)std::ceil(260 * kBig);   // as render.cpp's stage
    const RECT part{ half - (int)(130 * kBig), 0, half + (int)(130 * kBig), (int)(60 * kBig) };
    Island island(renderer, kHarbour, 3000);
    island.play(2998, 2999.9, kRound);
    for (int loop = 0; loop < 2; loop++)
        for (int i = 0; i < kFrames; i++) {
            const double u = i / (kSlow * 30), now = 3000 + loop * kRound + u;
            auto happens = [&](double at, std::vector<Session> sessions) {
                if (i != (int)std::lround(at * kSlow * 30)) return;
                island.sessions = std::move(sessions);
                island.tell(now);
            };
            happens(.3, { session("a", L"my-app", ClaudeState::Working, now) });
            happens(1.65, {});
            const Frame f = island.draw(now, kRound);
            if (!loop) continue;
            if (i == 0) pump(400);
            camera.shoot(renderer, part, numbered(frames, i));
            fprintf(out, "%.5f %.2f\n", f.split, half + (f.left + f.w) * kBig - part.left);
        }
    fclose(out);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 2) return printf("readme_shots <folder>\n"), 2;
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ReadmeShots";
        RegisterClassW(&wc);
        const HWND hidden = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP,
            0, 0, 800, 600, nullptr, nullptr, wc.hInstance, nullptr);   // never shown
        Renderer renderer(hidden, kScale);
        renderer.darkBehind(true);   // the backdrop is dark: the program would draw its thin inner line
        Camera camera;
        const fs::path folder = argv[1];
        fs::create_directories(folder);
        const ULONGLONG began = GetTickCount64();
        stills(renderer, camera, emptied(folder / L"still"));
        printf("stills  %.0f s\n", (GetTickCount64() - began) / 1000.0);
        hero(renderer, camera, folder);
        printf("hero    %.0f s\n", (GetTickCount64() - began) / 1000.0);
        split(renderer, camera, folder);
        printf("split   %.0f s\n", (GetTickCount64() - began) / 1000.0);
    } catch (const winrt::hresult_error& e) {
        printf("FAILED: hresult %08x %ls\n", (unsigned)e.code(), e.message().c_str());
        return 1;
    } catch (const std::exception& e) {
        printf("FAILED: %s\n", e.what());
        return 1;
    }
    return 0;
}
