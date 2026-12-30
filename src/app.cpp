#include "app.h"
#include "files.h"
#include <dwmapi.h>
#include <mmsystem.h>
#include <winrt/base.h>
#include <algorithm>
#include <chrono>
#include <string>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "winmm.lib")

namespace {

constexpr double Never = std::numeric_limits<double>::infinity();
constexpr double Poll = .05;   // the pointer is read 20 times a second while it matters
constexpr uint32_t NoCover = 0xff2c2c2e, GreyTop = 0xd6d6d6, GreyFoot = 0x8c8c8c;   // until a song's cover is there

bool same(const std::vector<Session>& a, const std::vector<Session>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Session& x, const Session& y) {
        return x.id == y.id && x.project == y.project && x.ask == y.ask && x.state == y.state && x.since == y.since &&
               x.request == y.request && x.canAllow == y.canAllow && x.pinned == y.pinned;
    });
}

void rgb(float (&to)[3], uint32_t colour) {
    for (int i = 0; i < 3; ++i) to[i] = (colour >> (16 - 8 * i) & 255) / 255.f;
}

// The program's own entry among those Windows starts at sign-in.
constexpr wchar_t kRun[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", kEntry[] = L"DynamicIsland";

bool down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

// Windows' own setting of the touchpad, only read. 0 or missing: the page follows the fingers ("Down motion scrolls up").
DWORD readScrollDirection() {
    DWORD way = 0, size = sizeof way;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\PrecisionTouchPad", L"ScrollDirection",
                 RRF_RT_REG_DWORD | RRF_ZEROONFAILURE, nullptr, &way, &size);
    return way;
}

bool readStartup() { return RegGetValueW(HKEY_CURRENT_USER, kRun, kEntry, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }

void writeStartup(bool on) {
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, kEntry);
        return;
    }
    wchar_t exe[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return;   // a cut path would start nothing
    const std::wstring line = L"\"" + std::wstring(exe, n) + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, kRun, kEntry, REG_SZ, line.c_str(), static_cast<DWORD>((line.size() + 1) * sizeof(wchar_t)));
}

}  // namespace

double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

HANDLE claimIsland(unsigned wait) {
    for (const ULONGLONG until = GetTickCount64() + wait;; Sleep(50)) {
        const HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\CarmonaIsland");
        if (mutex && GetLastError() != ERROR_ALREADY_EXISTS) return mutex;
        if (mutex) CloseHandle(mutex);   // else this program's own would keep the claim there
        if (GetTickCount64() >= until) return nullptr;
    }
}

// The window reports reduced motion, full screen and the dark line while it is made, so those only set a flag here.
App::App(const wchar_t* player, const std::filesystem::path& settingsFolder)
    : folder(settingsFolder), kept(readPrefs(folder)), window(events(), kept.size / 100.f, kept.monitor),
      renderer(window.picture(), window.pxPerDip()) {
    monitor = kept.monitor;
    town = kept.town;
    timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    content.menu.size = kept.size;   // the monitors are in already, from the window
    content.menu.weather = kept.weather;
    content.menu.demo = !player;     // the demo choices, where everything is made up
    logic.size(kept.size / 100.0, seconds());
    logic.mode(lyrics = kept.lyrics);
    talkKeys = demo.dictation.keys = kept.keys;
    askKeys = demo.dictation.askKeys = kept.askKeys;
    startsWithWindows = readStartup;
    startWithWindows = writeStartup;
    // one of Windows' sounds, once; silent where the scheme has none
    ring = [] { PlaySoundW(L"Notification.Looping.Alarm", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT); };
    if (!player) return;
    // called from their own threads: a message, and the island's thread does the rest
    const auto news = [to = window.input()] { PostMessageW(to, kNews, 0, 0); };
    spotify = std::make_unique<Spotify>(seconds, news, player);
    claude = std::make_unique<ClaudeSessions>(seconds, news, folder / L"claude");
    library = std::make_unique<Library>(folder, news);
    sound = std::make_unique<Sound>(player);
    openSession = [this](const std::string& id) { claude->open(id); };
    // Only the real one, never a test's: its songs go to the lyrics service, it hears of the owner's messages, devices,
    // screenshots, meetings and Claude's questions, and it grows their pointer
    if (std::wstring_view(player) != L"Spotify.exe") return;
    keyStore = L"Dynamic Island/";   // from here on Key::read looks in the Credential Manager first
    apiKeys = std::make_unique<Keys>(folder, news);
    openPage = [](const wchar_t* url) { shellOpen(url); };
    checkUpdate = [this, news] {
        AllowSetForegroundWindow(ASFW_ANY);   // so that Windows' question for an administrator may come to the front
        if (!updater) {
            UpdateSetup setup;
            setup.self = self, setup.window = window.input();
            updater = std::make_unique<Update>(news, std::move(setup));
        }
        updater->start();
    };
    texts = std::make_unique<Lyrics>(folder / L"lyrics", news);
    whatsapp = std::make_unique<WhatsApp>(news);
    calls = std::make_unique<Calls>(news);
    calling = [this] { return calls->now(); };
    pressCall = [this](unsigned id, CallDo what) { calls->press(id, what); };
    restCalls = [this](bool on) { calls->rest(on); };
    pointer = std::make_unique<BigPointer>([to = window.input()](int delta, bool touchpad, POINT at) {
        PostMessageW(to, kWheel, MAKEWPARAM(delta, touchpad), MAKELPARAM(at.x, at.y));
    });
    allowPointer = [this](bool on) { pointer->allow(on); };
    openWhatsApp = [this] { whatsapp->open(); };
    openClaude = [] {
        std::thread([] {   // the disk may take its time
            std::wstring entry = appEntry(L"Claude_", L"Claude");
            // not installed that way: its address, if Windows knows a program for it, else its page
            if (entry.empty())
                entry = RegGetValueW(HKEY_CLASSES_ROOT, L"claude", L"URL Protocol", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS
                            ? L"claude:" : L"https://claude.ai/";
            shellOpen(std::move(entry));
        }).detach();
    };
    weather = std::make_unique<Weather>(seconds, news, windowsPlace, usMeasures());
    weather->use(kept.weather, town);
    askPlace = askForPlace;
    signals = std::make_unique<Signals>(news);
    screenshots = std::make_unique<Shots>(news);
    meetings = std::make_unique<Meetings>(seconds, news, folder);
    asks = std::make_unique<Asks>(news);
    assistant = std::make_unique<Assistant>(news, std::vector<HWND>{ window.picture(), window.input() });
    // what the dictation's hook and recording hear for it, on their threads
    Dictation::Ears ears;
    ears.asked = [to = assistant.get()](std::wstring words) { to->ask(std::move(words)); };
    ears.tapped = [to = assistant.get()] { to->ok(); };
    ears.escaped = [to = assistant.get()] { to->stop(); };
    dictation = std::make_unique<Dictation>(news, DictationSetup{}, std::move(ears));
    dictation->use(kept.keys);
    dictation->useAsk(kept.askKeys);
    openShot = [this] { screenshots->open(); };
    dragShot = [this] { screenshots->drag(window.input()); };
    openMeeting = [this](const std::string& id) { meetings->open(id); };
    requests = [this] { return asks->now(); };
    answer = [this](unsigned id, bool allow) { asks->answer(id, allow); };
}

App::~App() { CloseHandle(timer); }

Events App::events() {
    Events e;
    e.move = [this](float x, float y) { logic.pointer(x, y, seconds(), window.real()); lookAtKeys(); pointing = dirty = true; };
    e.press = [this](float x, float y) { logic.press(x, y, seconds(), window.real()); lookAtKeys(); pointing = dirty = true; };
    e.wheel = [this](float x, float y, int delta) {
        if (!pointer || !pointer->hears()) wheel(x, y, delta, window.touchpad());   // else raw input brings this step too
    };
    e.release = [this](float x, float y) { logic.release(x, y, seconds(), window.real()); pointing = dirty = true; };
    e.cancel = [this] { logic.cancel(seconds()); dirty = true; };
    // no e.leave: Windows also says that when the shape shrinks away from a still pointer. Reading the pointer knows.
    e.seen = [this](float x, float y) { logic.pointerSeen(x, y); };
    e.menu = [this](int x, int y) { lookAtKeys(); if (!logic.seeThrough()) rightClick(x, y); };
    e.fullScreen = [this](bool on) { fullScreen = on; settings = dirty = true; };
    e.deskFull = [this](bool on) { deskFull = on; settings = dirty = true; };   // the big pointer's: it is where the hand is, not only here
    e.darkBehind = [this](bool on) { darkBehind = on; settings = dirty = true; };
    e.reducedMotion = [this](bool on) { reducedMotion = on; settings = dirty = true; };
    e.redraw = [this](float pxPerDip) { renderer.redraw(pxPerDip); dirty = true; };
    e.screens = [this](int count, int at) {
        content.menu.screens = count, content.menu.screen = at;
        logic.screens(count, at, seconds());
        dirty = true;
    };
    e.resumed = [this] { if (signals) signals->resumed(); if (meetings) meetings->resumed(); if (weather) weather->resumed(); dirty = true; };
    e.key = [this](wchar_t ch, int vk) { typeTown(ch, vk); };
    e.lostFront = [this] { logic.townKey(TownKey::Esc, seconds()); dirty = true; };   // the town's page goes, as by Esc
    return e;
}

// The window only reports moves over itself, and the logic must also know where the pointer is outside the shape.
void App::poll(double now) {
    pollAt = now + Poll;
    POINT p;
    if (!GetCursorPos(&p)) {   // the screen is locked or the session is not the one in front: the pointer is gone
        logic.pointerGone(now);
        polled = {};
        dirty = true;
        return;
    }
    if (p.x != polled.x || p.y != polled.y) {
        polled = p;
        // as the window does, but read and not heard from the mouse: a program can have put the pointer there
        const POINTFLOAT at = window.local(p);
        logic.pointer(at.x, at.y, now, false);
        dirty = true;
    }
    lookAtKeys();   // Ctrl can go down under a pointer that lies still
}

// A step of the wheel on the island or near it, from raw input or else from the window's own message.
void App::wheel(float x, float y, int delta, bool touchpad) {
    const double now = seconds();
    if (now - wheeledAt >= .3) scrollDirection = readScrollDirection();   // as a turn begins: a change counts at once
    wheeledAt = now;
    logic.pointer(x, y, now, false);   // a turn also says where the pointer is; it is no move of the mouse
    lookAtKeys();                      // with Ctrl down on the island it is see-through, and the turn is not its own
    const bool held = down(VK_CONTROL) || down(VK_MENU) || down(VK_LBUTTON) || down(VK_RBUTTON) || down(VK_MBUTTON) ||
                      down(VK_XBUTTON1) || down(VK_XBUTTON2);
    logic.wheel(handWay(delta, touchpad, scrollDirection), now, touchpad, held);
    pointing = dirty = true;
}

// Ctrl and Alt are only looked at, and only with the pointer on the island: no hook, no focus, nothing at rest.
void App::lookAtKeys() {
    if (logic.seeThrough() || !logic.onShape()) return;
    logic.keys(down(VK_CONTROL), down(VK_MENU), seconds());
    if (logic.seeThrough()) pointing = dirty = true, polled = {};   // the next poll reports whatever it reads
}

// What a click asks for. With the real player nothing changes here: the island follows what Spotify then says.
void App::act(const Action& a, double now) {
    switch (a.kind) {
        case Action::Toggle: if (spotify) spotify->toggle(); else demo.play(demo.music == Music::Playing ? Music::Paused : Music::Playing, now); break;
        case Action::Next: if (spotify) spotify->next(); else demo.pick((demo.song + 1) % 3, now); break;
        case Action::Prev: if (spotify) spotify->previous(); else demo.pick((demo.song + 2) % 3, now); break;
        case Action::OpenSpotify: if (spotify) openSpotify(); else demo.play(Music::Playing, now); break;
        case Action::OpenSession: if (claude) openSession(a.session); else demo.open(a.session, now); break;
        case Action::OpenWhatsApp: if (openWhatsApp) openWhatsApp(); break;   // made up: there is no WhatsApp to open
        case Action::OpenClaude: if (openClaude) openClaude(); break;
        case Action::ModeChanged: lyrics = !lyrics, remember(); break;
        case Action::TypeTown:   // the town's page has opened on a click: the keys come to the island
            content.typed.clear();
            askTowns(now);
            if (!window.takeFront()) logic.townKey(TownKey::Esc, now);
            break;
        case Action::TakeTown:
            if (content.typed.empty()) town.reset();   // its one row then: "Use Windows' location"
            else if (a.request < content.towns.size()) town = content.towns[a.request].town;
            useWeather(true);
            break;
        case Action::CloseTown:
            window.giveFront();
            if (weather) weather->search({});
            break;
        case Action::Shuffle: if (spotify) spotify->shuffle(a.shuffle); else extras.shuffle = a.shuffle; break;
        case Action::Loop: if (spotify) spotify->loop(a.loop); else extras.loop = a.loop; break;
        // track is what the frame on screen was made from, so this is the song the "+" was shown for
        case Action::Save: if (library) library->click(track.song); else extras.saved = extras.saved == Saved::Yes ? Saved::No : Saved::Yes; break;
        case Action::Seek: if (spotify) spotify->seek(a.at); else demo.seek(a.at, now); break;
        case Action::Menu: pick(a.item, now); break;
        case Action::GetKey: if (openPage) openPage(kGetPages[a.request]); break;
        case Action::CheckUpdate: if (checkUpdate) checkUpdate(); break;
        case Action::Connect:   // the browser comes. Made up (--demo): connected at once
            if (a.request == kSpotifyKey) {
                if (apiKeys) library->connect();
                logic.apiKey(kSpotifyKey, apiKeys ? library->line() : KeyLine::Works, now);
                logic.shutMenu(now);   // after a Paste it is still open
            } else if (meetings) meetings->connect();
            else logic.apiKey(kCalendarKey, KeyLine::Works, now), logic.notice(NoteKind::Connected, 5, now);
            break;
        case Action::PasteKey: case Action::RemoveKey: {
            const int i = static_cast<int>(a.request);
            const bool paste = a.kind == Action::PasteKey;
            if (i == kCalendarKey) {   // only its Remove comes here
                if (meetings) meetings->disconnect();
                logic.apiKey(i, KeyLine::None, now);
                break;
            }
            KeyLine is;
            if (!apiKeys)   // made up (--demo): whatever is pasted is good
                is = i == kSpotifyKey ? KeyLine::Saved : paste ? KeyLine::Works : KeyLine::None;
            else if (paste) is = apiKeys->paste(i, window.input());
            else if (i == kSpotifyKey) library->disconnect(), is = library->line();   // signed out, and the ID stays
            else is = apiKeys->remove(i);
            logic.apiKey(i, is, now);
            // a Client ID has been pasted: the sign-in begins at once
            if (paste && i == kSpotifyKey && is == KeyLine::Saved) act({ .kind = Action::Connect, .request = kSpotifyKey }, now);
            break;
        }
        case Action::TryKeys:   // the API keys page has opened: the keys that are there are tried
            if (!apiKeys) break;
            apiKeys->look();
            for (int i = 0; i < kSpotifyKey; ++i) logic.apiKey(i, apiKeys->line(i), now);
            break;
        case Action::Ring: if (ring) ring(); break;
        case Action::OpenShot: if (openShot) openShot(); break;
        case Action::DragShot: if (dragShot) dragShot(); break;   // afterwards all is read again, as after any click
        case Action::ShotGone: if (screenshots) screenshots->gone(); break;
        case Action::OpenMeeting: if (openMeeting) openMeeting(a.session); break;
        case Action::Allow: case Action::Deny: if (answer) answer(a.request, a.kind == Action::Allow); break;
        // the five of a call's card, in the order of CallDo
        case Action::Accept: case Action::Decline: case Action::HangUp: case Action::Mute: case Action::ShowCall:
            if (pressCall) pressCall(a.request, static_cast<CallDo>(a.kind - Action::Accept));
            break;
        case Action::Finish: if (dictation) dictation->finish(); else demo.dictation.state = Dictating::No; break;
        case Action::ChooseKey: case Action::StopChoosing:
            if (dictation) dictation->choose(a.kind == Action::ChooseKey);
            else demo.dictation.choosing = a.kind == Action::ChooseKey;
            break;
        case Action::HelpOk: if (assistant) assistant->ok(); break;   // made up: there is nothing to click
        case Action::HelpStop: if (assistant) assistant->stop(); else demo.assistant.state = Helping::No; break;
        case Action::ChooseAskKey: case Action::StopChoosingAsk:
            if (dictation) dictation->chooseAsk(a.kind == Action::ChooseAskKey);
            else demo.dictation.choosingAsk = a.kind == Action::ChooseAskKey;
            break;
        case Action::Move:   // the island is its line: nothing jumps
            window.moveTo(monitor);
            logic.fullScreen(fullScreen, now);   // the new monitor's: with a film there it stays the line
            logic.moved(now);
            break;
    }
    changed = dirty = true;
}

void App::choose(Command command) {
    const double now = seconds();
    switch (command) {
        case Command::Pause:
            logic.pauseIsland(islandPaused = !islandPaused, now);
            if (restCalls) restCalls(islandPaused);
            if (allowPointer) allowPointer(!deskFull && !islandPaused);
            if (dictation) dictation->allow(!islandPaused);
            if (weather) weather->pause(islandPaused);
            if (assistant && islandPaused) assistant->stop();
            break;
        case Command::Quit: PostQuitMessage(0); break;
        case Command::SongLyrics: case Command::SongPlain: case Command::SongLong:
            demo.pick(static_cast<int>(command) - static_cast<int>(Command::SongLyrics), now);
            break;
        case Command::Playing: demo.play(Music::Playing, now); break;
        case Command::Paused: demo.play(Music::Paused, now); break;
        case Command::NoMusic: demo.play(Music::None, now); break;
        case Command::Working: case Command::Needs: case Command::Done: case Command::TwoSessions: case Command::NoClaude:
            demo.claude(static_cast<Claude>(static_cast<int>(command) - static_cast<int>(Command::Working)), now);
            break;
    }
    changed = dirty = true;
}

// What is typed is the app's, the marked row the logic's.
void App::typeTown(wchar_t ch, int vk) {
    if (!logic.typing()) return;
    const double now = seconds();
    std::wstring& typed = content.typed;
    if (vk) logic.townKey(vk == VK_UP ? TownKey::Up : TownKey::Down, now);
    else if (ch == L'\r') logic.townKey(TownKey::Enter, now);
    else if (ch == 27) logic.townKey(TownKey::Esc, now);
    else if (ch == L'\b' && !typed.empty()) {
        typed.pop_back();
        if (!typed.empty() && IS_HIGH_SURROGATE(typed.back())) typed.pop_back();
        askTowns(now);
    } else if (!std::iswcntrl(ch) && typed.size() < (IS_HIGH_SURROGATE(ch) ? 39u : 40u)) {
        typed += ch;
        if (!IS_HIGH_SURROGATE(ch)) askTowns(now);   // else its second half is on its way
    }
    dirty = true;
}

// From two letters on the towns are asked for, and what was there stays meanwhile. With nothing typed and a chosen town
// there is the way back to Windows' place.
void App::askTowns(double now) {
    const bool ask = content.typed.size() >= 2;
    if (weather) weather->search(ask ? content.typed : std::wstring());
    if (!ask) {
        content.towns.clear(), content.townsNote.clear();
        if (content.typed.empty() && town) content.towns.push_back({ { 0, 0, L"Use Windows' location" }, {} });
    }
    logic.towns(static_cast<int>(content.towns.size()), ask, now);
}

// What the player and the sessions are now.
void App::tell(double now) {
    changed = false;
    if (spotify) {
        track = spotify->now();
        library->song(track.song, track.title, track.artist);   // it asks once for each new one
        if (texts && track.music != Music::None) texts->song(track.song, track.title, track.artist, track.album, track.dur);
    }
    refill(now);   // first: a new song's widest line, before the logic sizes anything for it
    if (weather)
        if (auto got = weather->found()) {   // for what is typed: a search for other letters drops it
            content.townsNote = got->failed ? L"No connection" : got->towns.empty() ? L"No town of that name" : L"";
            content.towns = std::move(got->towns);
            logic.towns(static_cast<int>(content.towns.size()), false, now);
        }
    if (apiKeys) {
        for (int i = 0; i < kSpotifyKey; ++i)   // the try of a key has ended
            if (const KeyLine came = apiKeys->came(i); came != KeyLine::None) {
                logic.apiKey(i, apiKeys->line(i), now);
                if (came >= KeyLine::Copy) logic.apiKey(i, came, now);
            }
        logic.apiKey(kSpotifyKey, library->line(), now);
    }
    if (updater) {   // where looking for a newer island stands; once one is in place, this one quits as with Quit
        const Update::Now found = updater->now();
        content.menu.found = found.version;
        logic.update(found.state, now);
        if (found.state == Updating::Ready && !updated) updated = true, choose(Command::Quit);
    }
    const auto asked = requests ? requests() : std::vector<Asks::Request>();
    if (spotify) {
        logic.music(track.music, hasLyrics, now);
        logic.track(track.pos + (track.music == Music::Playing ? now - track.at : 0), track.dur, now);   // it stops at the end
        logic.sessions(told = withRequests(claude->now(), asked, told, now), now);
        logic.player({ track.shuffle, track.canShuffle, track.loop, track.canLoop, library->now(), track.canSeek }, now);
    } else {
        logic.music(demo.music, kSongs[demo.song].lyrics, now);
        logic.track(demo.pos(now), kSongs[demo.song].dur, now);
        logic.sessions(told = withRequests(demo.sessions, asked, told, now), now);
        Extras shown = extras;   // the long title stands for what Spotify does not allow, so that the demo has every state
        if (demo.song == 2) shown.canShuffle = shown.canLoop = shown.canSeek = false, shown.saved = Saved::Unknown;
        logic.player(shown, now);
    }
    if (whatsapp) {   // after the sources: its pill takes nothing from what came with them
        const WhatsApp::News news = whatsapp->now();
        // the pill and the card are measured for the name and the words before the logic sizes anything for them
        if (news.arrived != chats || news.who != content.who || news.words != content.words) {
            if (news.arrived != chats)
                chats = news.arrived, content.wrote = timeOfDay(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            content.who = news.who, content.words = news.words;
            ++content.version;
            metrics = renderer.measure(content);
            metrics.widestLine = widest;
            logic.metrics(metrics);
        }
        logic.chat(news.arrived, news.unread, now, news.who, news.words);
    }
    if (calling) {
        const Call c = calling();
        if (c.id) {   // with none, the last one's words stay while its card goes
            if (c.id != content.call.id) window.raise();   // once for each call: over the other topmost windows
            content.call = c;
        }
        logic.call(c, now);
    }
    if (signals) {
        const Signals::News n = signals->now();
        content.power = n.power, content.device = n.device, content.devicePercent = n.devicePercent;   // may come later
        if (n.plugged != plugged) logic.notice(NoteKind::Power, 4, now);
        if (n.low != low) logic.notice(NoteKind::Power, 8, now);
        if (n.connected != connected) logic.notice(NoteKind::Headphones, 5, now);
        plugged = n.plugged, low = n.low, connected = n.connected;
        logic.device(n.mic, n.camera, now);
    }
    if (screenshots) {
        const Shots::News n = screenshots->now();
        if (n.arrived != shots) content.shot = renderer.shot(n.picture->px.data(), n.picture->side), shots = n.arrived;
        logic.shot(n.arrived, n.waiting, now);
    }
    if (meetings) {
        logic.apiKey(kCalendarKey, meetings->line(), now);
        if (meetings->came()) logic.notice(NoteKind::Connected, 5, now);
        const Meetings::Next n = meetings->now();
        if (!n.id.empty()) {   // with none, the last one's words stay while its note goes
            const long long wall = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            // to the nearest minute: the island's clock and the day's agree to a second only
            const auto at = [&](double t) { return timeOfDay((wall + static_cast<long long>((t - now) * 1000) + 30000) / 60000 * 60000); };
            const std::wstring start = at(n.start);
            content.meetingTime = start + L" - " + at(n.end);
            if (n.title != content.meeting || start != content.meetingAt) {   // the pills are measured before the logic sizes anything for them
                content.meeting = n.title;
                content.meetingAt = start;
                ++content.version;
                metrics = renderer.measure(content);
                metrics.widestLine = widest;
                logic.metrics(metrics);
            }
        }
        SYSTEMTIME day;
        GetLocalTime(&day);
        // ponytail: a day of 23 or 25 hours is taken for one of 24
        logic.meeting(n.id, n.start, n.end, now, now + 86400 - (day.wHour * 3600 + day.wMinute * 60 + day.wSecond));
    }
    // after the sources: whether there is something in the pill decides where the wave goes
    const Dictation::News said = dictation ? dictation->now() : demo.dictation;
    // Read after the dictation's news: it says that it heard no more only once the assistant has the words. The logic hears
    // of the assistant first, so that the island does not go back for a moment between the two.
    const Assistant::News help = assistant ? assistant->now() : demo.assistant;
    if (said.keys != talkKeys || said.askKeys != askKeys) talkKeys = said.keys, askKeys = said.askKeys, remember();   // the owner chose another
    content.menu.key = keyWords(said.keys), content.menu.choosing = said.choosing;
    content.menu.askKey = keyWords(said.askKeys), content.menu.choosingAsk = said.choosingAsk;
    if (dictation) dictation->attend(help.state != Helping::No);   // a tap of its key and Esc are the assistant's
    if (help.state != Helping::No) {   // as it goes its pill and card keep what they say
        Help words{ help.say, help.ask, askKeys.empty() ? L"" : keyWords(askKeys), help.state == Helping::Asking, !IsRectEmpty(&help.target), help.theirs,
                    help.state == Helping::Looking || help.state == Helping::Doing };
        if (words != content.help) {   // the logic needs their sizes first
            content.help = std::move(words);
            ++content.version;
            metrics = renderer.measure(content);
            metrics.widestLine = widest;
            logic.metrics(metrics);
        }
    }
    Logic::Box target{};   // what is ringed, in the island's coordinates
    if (!IsRectEmpty(&help.target)) {
        const POINTFLOAT from = window.local({ help.target.left, help.target.top }), to = window.local({ help.target.right, help.target.bottom });
        target = { from.x, from.y, to.x, to.y };
    }
    logic.assistant(help, target, now);
    if (dictating == Dictating::No && said.state != Dictating::No) window.raise();   // over the other topmost windows
    dictating = said.state;
    logic.dictation(said, now);
    dirty = true;
}

// Gives the content what is on now. True if it changed, and then the logic has the new sizes too.
bool App::refill(double now) {
    std::vector<Session> sessions = logic.shown();
    // with none left, the last ones stay on the surfaces while they fade out, as in the mockup
    if (sessions.empty()) sessions = content.sessions;
    Limits used = claude ? claude->limits() : content.limits;
    const bool others = !same(sessions, content.sessions) || used != content.limits;
    if (!(spotify ? fillReal(now) : fillMadeUp(now)) && !others) return false;
    content.sessions = std::move(sessions);
    content.limits = std::move(used);
    ++content.version;
    metrics = renderer.measure(content);
    metrics.widestLine = widest;
    logic.metrics(metrics);
    return true;
}

// The song as Spotify has it. No Spotify, or nothing in it: the track is empty, and then so is the content.
bool App::fillReal(double now) {
    const bool on = track.music != Music::None, newSong = on && static_cast<int>(track.song) != song, had = hasLyrics;
    // the last song's lines never show for this one
    if (newSong) lines = nullptr, awaitUntil = texts ? now + 4 : 0;
    if (on && texts) {
        const bool coming = texts->coming(track.song);   // asked first: once it is not, what there is can be read
        if (const auto got = texts->now(track.song); got && got != lines) {
            lines = got;
            widest = 0;
            for (const Line& l : *lines) widest = std::max(widest, renderer.lineWidth(l.words));
        }
        if (lines || !coming || now >= awaitUntil) awaitUntil = 0;
    } else awaitUntil = 0;
    hasLyrics = lines || (hasLyrics && awaitUntil != 0);

    const int at = on && lines ? lineAt(*lines, logic.posAt(now)) : -1;   // where the dot is, so both change together
    const std::wstring words = !on || !hasLyrics ? L"" : at < 0 ? L"\u266A" : (*lines)[at].words;
    const std::wstring next = at >= 0 && at + 1 < static_cast<int>(lines->size()) ? (*lines)[at + 1].words : L"";
    const bool moved = at != line || words != content.line || next != content.nextLine;
    const bool picture = track.cover != cover || !content.cover;
    if (!newSong && !moved && !picture && hasLyrics == had && track.title == content.title && track.artist == content.artist) return false;

    content.title = track.title;
    content.artist = track.artist;
    content.line = words;
    content.nextLine = next;
    line = at;
    if (picture || newSong) {   // until this song's cover is here: a plain dark square and grey bars, never the last one's
        cover = track.cover;
        rgb(content.waveTop, cover ? cover->waveTop : GreyTop);
        rgb(content.waveFoot, cover ? cover->waveFoot : GreyFoot);
        content.cover = cover ? renderer.cover({ cover, &cover->pixels }, cover->width, cover->height)
                              : renderer.cover(std::vector<uint32_t>(64 * 64, NoCover).data(), 64, 64);
    }
    if (newSong) {   // once for each song, however late its cover
        song = static_cast<int>(track.song);
        logic.newSong(now);
    } else if (moved) logic.line(now);
    if (hasLyrics != had) logic.music(track.music, hasLyrics, now);   // the answer, or the end of the wait for it
    return true;
}

bool App::fillMadeUp(double now) {
    const Song& s = kSongs[demo.song];
    const bool newSong = demo.song != song;
    const int at = demo.line(now);
    if (!newSong && at == line) return false;
    if (newSong) {
        song = demo.song;
        content.title = s.title;
        content.artist = s.artist;
        rgb(content.waveTop, s.waveTop);
        rgb(content.waveFoot, s.waveFoot);
        content.cover = renderer.cover(art(s).data(), 192, 192);
        widest = 0;
        if (s.lyrics)
            for (const wchar_t* words : kWords) widest = std::max(widest, renderer.lineWidth(words));
        logic.newSong(now);
    } else if (at != line) logic.line(now);
    line = at;
    content.line = at < 0 ? L"" : kWords[at];
    content.nextLine = at < 0 ? L"" : kWords[(at + 1) % 8];
    return true;
}

// The time, the date and the weather of the empty island, as they are now. True if something changed, and then the logic
// has the new sizes too.
bool App::refillEmpty() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t day[32]{}, date[48]{};   // always English
    GetDateFormatEx(L"en-US", 0, &t, L"ddd d MMM", day, static_cast<int>(std::size(day)), nullptr);
    GetDateFormatEx(L"en-US", 0, &t, L"dddd, d MMMM", date, static_cast<int>(std::size(date)), nullptr);
    const std::wstring time =
        timeOfDay(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    const std::optional<Sky> sky = weather ? weather->now() : std::nullopt;
    if (time == content.time && day == content.day && sky == content.sky) return false;
    if (day != content.day) changed = dirty = true;   // midnight has moved: the logic hears of the meeting anew
    content.time = time, content.day = day, content.date = date, content.sky = sky;
    ++content.version;
    metrics = renderer.measure(content);
    metrics.widestLine = widest;
    logic.metrics(metrics);
    return true;
}

void App::frame(double now) {
    dirty = false;
    if (settings) {
        settings = false;
        logic.reducedMotion(reducedMotion);
        renderer.reducedMotion(reducedMotion);
        if (assistant) assistant->still(reducedMotion);
        logic.fullScreen(fullScreen, now);
        // told here and not by the window's event, which also comes while the window is made, before there is a pointer
        if (allowPointer) allowPointer(!deskFull && !islandPaused);
        renderer.darkBehind(darkBehind);
    }
    // The wave follows the player's sound, or is the made-up one's recording. With nothing heard the logic moves the bars.
    float bars[6];
    if (sound) {
        if (sound->levels(bars)) logic.levels(bars);
    } else if (demo.music == Music::Playing) {
        demo.levels(now, bars);
        logic.levels(bars);
    }
    if (dictation) logic.voice(dictation->level());
    Frame f = logic.step(now);
    // shown() and the lyric line change by themselves: new text and its sizes first, so no frame has one without the other
    if (refill(now)) f = logic.step(now);
    const bool empty = f.front == Front::None && f.look != Look::Strip;   // its pill or its card is there
    if (empty && refillEmpty()) f = logic.step(now);
    // it listens only while music plays and the wave can be seen: music in front, not the line, not the lyric pill
    if (sound) sound->listen(f.music == Music::Playing && f.front == Front::Music && f.look != Look::Strip && !(f.look == Look::Slim && f.lyrics));
    window.update(f);
    if (pointer) {   // where it hears the wheel also while the mouse moves
        const Logic::Box reach = logic.reach();
        const POINT from = window.onDesk(static_cast<float>(reach.l), static_cast<float>(reach.t)),
                    to = window.onDesk(static_cast<float>(reach.r), static_cast<float>(reach.b));
        pointer->listenIn({ from.x, from.y, to.x, to.y });
    }
    window.seeThrough(logic.seeThrough());
    renderer.draw(f, content);
    double due = demo.nextWake(now);
    if (spotify) {
        // while an answer is coming: a look ten times a second, as nothing says that there is none
        due = awaitUntil != 0 ? now + .1 : Never;
        // when the next line is sung; one past the song's end is not waited for, as the dot stops there
        if (f.lyrics && f.look != Look::Strip && track.music == Music::Playing && lines && line + 1 < static_cast<int>(lines->size()) &&
            (track.dur <= 0 || (*lines)[line + 1].at <= track.dur))
            due = std::min(due, now + (*lines)[line + 1].at - logic.posAt(now));
    }
    drawAt = std::min(logic.nextWake(now), due);
    if (empty) {   // as the minute turns; while the pill is not there nothing wakes for the time
        SYSTEMTIME t;
        GetSystemTime(&t);
        drawAt = std::min(drawAt, now + 60.01 - t.wSecond - t.wMilliseconds / 1000.0);
    }
    renderer.moving(drawAt <= now);
    if (drawn) drawn(f);
}

// The island opens into its menu, or the menu goes. x, y: screen pixels.
void App::rightClick(int x, int y) {
    content.menu.paused = islandPaused;
    content.menu.startup = startsWithWindows();   // as it is now: Windows' own settings change it too
    const POINTFLOAT at = window.local({ x, y });
    const double now = seconds();
    if (apiKeys)   // as they lie now, for the API keys page
        for (int i = 0; i < kSpotifyKey; ++i) logic.apiKey(i, apiKeys->line(i), now);
    if (meetings) logic.apiKey(kCalendarKey, meetings->line(), now);
    logic.rightClick(at.x, at.y, content.menu.demo, now);
    pointing = dirty = true;
}

// A choice in the menu.
void App::pick(Control item, double now) {
    if (item <= Control::Size110) {
        const int percent = 80 + 10 * (static_cast<int>(item) - static_cast<int>(Control::Size80));
        if (percent == content.menu.size) return;
        content.menu.size = percent;
        window.resize(percent / 100.f);
        logic.size(percent / 100.0, now);
        remember();
    } else if (item >= Control::Screen1 && item <= Control::Screen4) {   // the window goes once the island is the line
        if (std::wstring name = window.screenName(static_cast<int>(item) - static_cast<int>(Control::Screen1)); !name.empty())
            monitor = std::move(name), remember();
    } else if (item == Control::Startup) {
        startWithWindows(!content.menu.startup);
        content.menu.startup = startsWithWindows();
    } else if (item == Control::Weather) {
        // on: Windows is asked first whether the place may be had, and its answer comes as kPlace; a town needs none
        if (content.menu.weather || !askPlace || town) useWeather(!content.menu.weather);
        else askPlace([to = window.input()](bool allowed) { PostMessageW(to, kPlace, allowed, 0); });
    } else if (item == Control::Pause) choose(Command::Pause);
    else if (item == Control::Quit) choose(Command::Quit);
    else if (item >= Control::Demo) choose(static_cast<Command>(static_cast<int>(Command::SongLyrics) + static_cast<int>(item) - static_cast<int>(Control::Demo)));
}

void App::useWeather(bool on) {
    content.menu.weather = on;
    if (weather) weather->use(on, town);
    remember();
}

// Beside the drawing, as a disk can stall. A newer write waits for the one before, and the program's end for the last.
void App::remember() {
    if (folder.empty()) return;
    if (writer.joinable()) writer.join();
    const auto written = [](const std::vector<int>& from) {
        std::string out;
        for (const int key : from) out += (out.empty() ? "" : " ") + std::to_string(key);
        return out;
    };
    writer = std::jthread([to = folder, text = prefsText(content.menu.size, lyrics, winrt::to_string(monitor), written(talkKeys), written(askKeys),
                                                         content.menu.weather, town)] {
        std::error_code ignored;
        std::filesystem::create_directories(to, ignored);
        spill(to / L"settings.txt", text);
    });
}

bool App::pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) return false;
        if (m.message == kChosen && m.hwnd == window.input()) choose(static_cast<Command>(m.wParam));
        else if (m.message == kNews && m.hwnd == window.input()) changed = dirty = true;   // dirty: turn() must not sleep on it
        else if (m.message == kPlace && m.hwnd == window.input()) {   // not allowed: Weather stays off, and Windows' page comes
            if (m.wParam) useWeather(true);
            else if (openPage) openPage(L"ms-settings:privacy-location");
            changed = dirty = true;
        }
        else if (m.message == kWheel && m.hwnd == window.input()) {
            const POINTFLOAT at = window.local({ static_cast<short>(LOWORD(m.lParam)), static_cast<short>(HIWORD(m.lParam)) });
            wheel(at.x, at.y, static_cast<short>(LOWORD(m.wParam)), HIWORD(m.wParam) != 0);
        }
        else {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return true;
}

void App::sleep(double until) {
    const double wait = until - seconds();
    if (wait <= 0) return;
    DWORD handles = 0;
    if (wait < 1e9) {
        const LARGE_INTEGER due{ .QuadPart = -std::max(1LL, static_cast<long long>(wait * 1e7)) };
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        handles = 1;
    }
    MsgWaitForMultipleObjectsEx(handles, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
}

bool App::turn(double until) {
    if (!pump()) return false;
    double now = seconds();
    if (pointing && now >= pollAt) poll(now);
    for (const Action& a : logic.actions()) act(a, now);
    now = seconds();   // a drag is Windows' own loop, which returns only when the hand lets go
    if (!spotify && demo.tick(now)) changed = true;
    if (changed) tell(now);
    if (dirty || now >= drawAt) frame(now);
    if (!pump()) return false;   // the compositor takes the frame when the thread next pumps
    // off the island and the island back at rest: the pointer is no longer read
    pointing = pointing && logic.pointerMatters();
    if (dirty) return true;
    // something moves: one step per screen refresh. Otherwise asleep until a message or the next thing that is due.
    const bool moving = drawAt <= now;
    if (!moving || FAILED(DwmFlush())) sleep(std::min({ moving ? now + .008 : drawAt, until, pointing ? pollAt : Never }));
    ++wakes;
    return true;
}
