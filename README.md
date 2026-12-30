<div align="center">

# Dynamic Island for Windows

**Your music, your Claude Code sessions and an assistant that can use your PC,<br>in one living black pill at the top of the screen.**

</div>

https://github.com/user-attachments/assets/9ea69a6b-6d5c-4aab-9d12-bd05304abe70

<div align="center">

<sub>23 seconds, in Portuguese, with sound</sub>

`Windows 11` · `C++20` · `one 1.6 MB file` · `about 6 MB of memory with a song` · `no framework`

**[What it does](#what-it-does)** · **[Get started](#get-started)** · **[Set-up guide](docs/setup.md)** · **[Your keys](#your-keys-pasted-not-typed)** · **[What leaves your PC](#what-leaves-your-pc)** · **[How it works](#how-it-works)**

</div>

A phone's island hides a camera. A PC has no camera to hide, so this one has to earn its place. It shows the song you are listening to, tells you the moment Claude Code needs you and lets you answer from there, types what you say, clicks what you ask for, and gets out of the way the rest of the time.

The film is a drawing. **This is the real one,** painted by the island's own code:

<div align="center">
<img src="docs/readme/hero.webp" width="900" alt="The island plays a song, opens into a player, lets Claude's circle go, and shows Claude's question with Deny and Allow">
</div>

## What it does

### Your music

| | |
|:---:|:---:|
| <img src="docs/readme/slim.png" alt="The song's slim pill: cover, microphone, pause, next and wave"> | <img src="docs/readme/lyrics.png" alt="The slim pill with a line of lyrics and a green microphone"> |
| **The slim pill.** The wave follows the song you hear, bass on the left, treble on the right. | **Lyrics in time,** one click on the microphone away. No timed lyrics for a song? The wave stays. |
| <img src="docs/readme/player.png" alt="The large player: cover, title, time bar, shuffle, back, pause, next and loop"> | <img src="docs/readme/player-lyrics.png" alt="The large player with the line being sung and the next one"> |
| **Rest the mouse on it** and it opens into a full player. Drag the bar to jump. | **The same player** with the line being sung and the next one. The "+" saves the song. |

### Claude Code

| | |
|:---:|:---:|
| <img src="docs/readme/both.png" alt="The song's pill with Claude's circle beside it"> | <img src="docs/readme/needs-you.png" alt="Claude's pill: my-app, Needs you; the song waits in the circle beside it"> |
| **Two things at once.** While Claude works, it has a circle of its own beside the song. Click it to swap. | **Claude needs you:** a white spark of light runs along the edge every 5 seconds until you answer. |
| <img src="docs/readme/card.png" alt="Claude asks to run npm test: the open card with Deny and Allow, and a second session at work"> | <img src="docs/readme/limits.png" alt="A finished session on the open card: the start of the answer, and rings for the 5-hour and the weekly limit"> |
| **Deny or Allow, right there.** Allow is offered only when you can read the whole command on the card. You can always answer in Claude Code as well. | **Claude is done:** the start of the answer, your other sessions, and how much of your limits is used. **OK** clears it without opening any window, **Open** takes you there. |

**Pin the conversation that matters:** it keeps the pill, also over your song, and what the others say is a green or an orange dot on Claude's logo.

### Ask, and it is done

<div align="center">
<img src="docs/readme/assistant.png" width="720" alt="The assistant's pill says Clicking Attach, with a round Stop; below, its card asks before it clicks Send, with Stop and OK">
</div>

Hold a key and say what you want.

- **"How do I attach a file here?"** It answers, and draws a ring round the button on your screen.
- **"Open my downloads and sort them by date."** It does it: it clicks, types, scrolls and opens things on its own, and the pill says what it is doing.
- **It stops for your OK** before it sends, posts or deletes something. Paying, passwords, signing in, installing and giving permissions stay yours. <kbd>Esc</kbd> or Stop ends it at once.
- **It picks the model by itself:** Claude Haiku for a simple task, Sonnet for a harder one, Opus for the hardest. "Open Spotify" needs none of them.

Its way of working follows [BUA Dive](https://github.com/AliSharjeell/BUADive), with thanks.

### Say it, and it is typed

| | |
|:---:|:---:|
| <img src="docs/readme/dictation.png" alt="A white sound wave fills the pill"> | <img src="docs/readme/dictation-song.png" alt="A white sound wave in the circle beside the song's pill"> |
| **Hold a key, speak, let go:** your words are typed where the cursor is. Tap it twice to keep your hands free. | **With a song or Claude in the pill,** the white wave keeps to the circle. |

### When nothing is running

<div align="center">
<img src="docs/readme/today.png" width="720" alt="The small pill with the time and the weather; below, the card it opens: time, date, weather with the town it is for, the next meeting, and round buttons for Spotify, WhatsApp, a timer and Claude">
</div>

The pill shows **the time and the weather**, and in the hour before a meeting its name. Rest the mouse on it, or click, and the rest of your day opens, with Spotify, WhatsApp, a timer and Claude one click away. The weather is off until you switch it on in the right-click menu. If it is for the wrong town, click the town's name and type yours.

### The rest of your day

| | |
|:---:|:---:|
| <img src="docs/readme/whatsapp.png" alt="WhatsApp's card: Marin Vale, and what they wrote in a green bubble"> | <img src="docs/readme/timer.png" alt="A timer with 18 minutes left as the circle beside the song's pill"> |
| **A WhatsApp message** opens as a card: who wrote and what, long enough to read it, with their last three messages one under the other. Then the circle is green: rest on it to read again, click to open WhatsApp. | **A timer** of 5, 10, 25 or 60 minutes, two clicks away in the menu. |
| <img src="docs/readme/headphones.png" alt="A short pill: Headphones, battery at 80 percent"> | <img src="docs/readme/meeting.png" alt="The card of the next meeting: Design review, 14:00 to 14:30, with buttons to open and to close it"> |
| **Bluetooth headphones, charger, low battery:** a few seconds in the pill, then the song is back. | **Your next meeting,** from ten minutes before it starts. The arrow joins a Google Meet, Zoom or Teams call, or else opens your calendar. |

And the small things: a new screenshot waits in the circle for a minute, ready to be dragged into another window. A dot shows that a program uses your microphone or camera. And if you lose the mouse pointer, shake the mouse: the pointer grows into the Mac's arrow, and shrinks back 2 seconds after you stop.

## Get started

<div align="center">

### [⬇ Download island.exe](https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/island.exe)

<sub>1.6 MB, for Windows 11. Nothing to install, no account.</sub>

</div>

1. **Put it where it can stay** and double-click it.
2. **Windows warns you,** because the file is not signed: **More info**, then **Run anyway**. Rather not? Build it yourself, below: it is the same code.
3. **Play something in the Spotify app,** and it is there. A right-click on the island has everything there is to set, and Quit.

**A new version later?** Right-click, **Check for updates**. The island fetches it and starts again by itself.

<details>
<summary><b>Build it yourself</b></summary>

You need git and the [Visual C++ build tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) with **Desktop development with C++**. The build takes about a minute.

```powershell
git clone https://github.com/luigilopesz/carmona-dynamic-island
cd carmona-dynamic-island
.\build.cmd
.\build\island.exe
```

</details>

**The rest is up to you.** Each of these takes a few minutes, and the [set-up guide](docs/setup.md) goes through it step by step:

| Add | What it takes |
|---|---|
| [Claude Code](docs/setup.md#2-claude-code) | one more small download |
| [Deny and Allow](docs/setup.md#2-claude-code) | the program in the `Program Files` folder |
| [WhatsApp](docs/setup.md#3-whatsapp) | Windows' notifications, switched on |
| [Dictation](docs/setup.md#5-dictation) | a Groq key |
| [The assistant](docs/setup.md#6-the-assistant) | a Groq key and a Claude key |
| [The "+" that saves a song](docs/setup.md#7-the--that-saves-a-song) | an app of your own at Spotify, and Premium |
| [The weather](docs/setup.md#1-the-island) | a click on **Weather** in the menu, and Windows' yes to your location |
| [Meetings](docs/setup.md#8-meetings) | a click on **Connect** and Google's own sign-in |

Only curious? Start it as `island.exe --demo`: it plays made-up songs and Claude sessions, without Spotify.

### Your keys: pasted, not typed

<div align="center">
<img src="docs/readme/keys.png" width="440" alt="The API keys page of the island's menu: Groq and Claude work, Spotify is connected, and Calendar has its Connect button">
</div>

Right-click the island, **API keys**. **Get** opens the page where a key is made, **Paste** takes it from the clipboard, and the island tries it at once and says whether it works. No hidden files, no environment variables. The Groq and the Claude key lie encrypted in Windows' own Credential Manager, and the island never shows them again. Google Calendar needs no key: **Connect** opens Google's own sign-in. Spotify is on that page for one thing only, the "+" that saves a song; everything else about your music comes from Windows.

## Is it for you?

**Yes,** if you live between Spotify and Claude Code and want something that looks right, moves right and costs next to nothing.

**No,** if you want notes or themes. [Atoll](https://github.com/Fuwni/dynamic-island-windows) is a Windows island that has them. This one does few things on purpose, and has no settings beyond its menu.

## So light you forget it

| | |
|---|---:|
| Program | one file, 1.6 MB |
| Memory, scrolled away into the line | 4.5 MB |
| Memory, a song plays, with the wave | 5.7 MB |
| Memory, a song plays, with lyrics | 9.4 MB |
| Memory, while you open and use it | about 13 MB |
| Processor, nothing going on | 0 % |
| Processor, a song plays | under 1 % of one core |
| Frameworks, runtimes, browsers inside | none |

When there has been nothing new to paint for 5 seconds, and no lyrics run along, the island hands its picture over to Windows and **lets go of its whole drawing engine**. The pill stays on the screen, and Windows itself goes on drawing the bars of the wave. The engine is back in about 33 milliseconds when it is needed.

Measured on one Windows 11 PC, 1080p at 120 Hz. Memory is the "Memory" column of Task Manager. As with every window, Windows spends some memory and processor time of its own to put the island on the screen; that is not in the table. The island draws without the dedicated graphics card.

## A drop, not a box

<div align="center">
<img src="docs/readme/split.webp" width="720" alt="The circle comes out of the pill in slow motion">
</div>

When Claude starts to work beside a song, its circle leaves the pill like a drop of ink: stretched while it still hangs on its neck, faster as the neck thins, a little past its place, and back.

It follows Apple's own animation, measured **frame by frame**.

<div align="center">
<img src="docs/readme/split.png" alt="Eight moments of the split, side by side">
</div>

The same care is in the parts nobody notices:

- **Corners** are Apple's continuous curve, not a rounded rectangle.
- **Springs** for opening, closing and the split start from Apple's own footage: how fast, and how far past the goal.
- **The ring in the circle** sits within a tenth of a pixel of the exact middle, in every size and display scale we tested.
- **Scroll down on it** and it squishes and bounces back. It does nothing useful. It is lovely.

[The design guide](docs/apple-design-guide.md) has the numbers for the pill, the player and the motion, and where they come from.

## Never in the way

<div align="center">
<img src="docs/readme/line.png" width="720" alt="Only a thin line at the top edge, with the spark glowing on it">
</div>

Scroll up on it, or go full screen, and only a line of about 4 pixels is left at the top edge. Even there the spark finds you when Claude needs an answer, and a WhatsApp call that rings still opens its card.

| You | The island |
|---|---|
| rest the mouse on it | opens |
| scroll up on it or near it | slips into the thin line, at once |
| scroll down there, or on the line | comes back |
| hold <kbd>Ctrl</kbd> over it | turns see-through, and clicks go to the window below |
| click the circle | swaps the song and Claude, or opens what the circle stands for |
| right-click | size from 80 to 110 %, timer, monitor (if you have several), pause, start with Windows, weather, dictation key, assistant key, API keys, check for updates, quit |
| go full screen | is that thin line until you come back |

Scrolling works a little beside and below the island too, and on a touchpad it goes by the way your fingers move.

It never takes the keyboard from the window you type in, and a click beside the pill reaches the window under it. Only the thin line takes clicks a few pixels past what it shows.

<div align="center">
<img src="docs/readme/menu.png" width="440" alt="The right-click menu inside the island: size, timer, monitor, pause, start with Windows, weather, dictation key, quit">
</div>

## How it works

```mermaid
flowchart LR
    S[Spotify app] -->|Windows media controls| L
    S -->|its own sound only| W[Wave] --> L
    Y[LRCLIB] -->|timed lyrics| L
    C[Claude Code] -->|small add-on, one local file| L
    N[Windows] -->|WhatsApp, battery, headphones,<br>microphone, camera| L
    V[Your voice, while you hold the key] -->|Groq writes it down| L
    G[Google Calendar] -->|next meetings| L
    O[Open-Meteo] -->|weather| L
    B[BigDataCloud] -->|the town's name| L
    Q[Your question and a picture<br>of the screen] -->|Claude answers| L
    L["Logic<br>what is shown, when, for how long"] -->|one frame| D[Shape and drawing] --> Z[Windows compositor]
```

- **One brain, no Windows in it.** Everything about *which look, when, for how long* is a plain C++ part that a test can step through, frame by frame. `test\build.cmd` builds and runs those tests.
- **One outline.** Pill, neck and circle are a single path, calculated anew for each frame while it moves and not at all while it rests.
- **Sharp at every size.** What sits still is painted for exactly the pixels it lands on, so text stays crisp at 80 % as at 110 %.

## What leaves your PC

No account, no statistics, and nothing that you did not switch on, apart from the first line ([privacy](docs/privacy.md)):

| | Goes to | When |
|---|---|---|
| Title, artist, album and length of a song | [LRCLIB](https://lrclib.net), to find its lyrics | each new song |
| What you say | [Groq](https://groq.com), which writes it down | only while you dictate or ask |
| Your question, **a picture of the whole screen**, and the names of the buttons and text fields in the window in front with what stands in them, never a password | Anthropic, which keeps them for 30 days | with a question to the assistant, and again after each round of its steps, up to 20 times |
| A key of yours | the service it belongs to | to try it, when you paste it or open the **API keys** page, then with each request |
| "Is this song saved?", "save it" | Spotify | with the "+" set up |
| "Is there a newer version?" | GitHub | only when you click **Check for updates** |
| "What are my next meetings?" | Google | every 5 minutes, with your calendar connected |
| Roughly where you are, to about 10 km | [Open-Meteo](https://open-meteo.com), which answers with the weather | every 30 minutes, with **Weather** switched on |
| The same rough place | [BigDataCloud](https://www.bigdatacloud.com), which answers with the town's name | once, and again when it changes, with **Weather** switched on and no town typed |
| The letters of a town you type for the weather | Open-Meteo, which looks it up | while you type it |

**What stays:**

- **Your microphone** is on during a dictation or a question to the assistant and at no other time. The song's wave hears Spotify only.
- **Your keyboard:** with a key chosen for either, the island watches for those keys, and for <kbd>Esc</kbd> while a question is open, and notes no other.
- **Your screen:** the picture is only ever in memory.
- **Your clipboard:** a dictated text is pasted through it, and it gets back what it held.
- **WhatsApp:** the island reads who wrote or calls (or the group's name) and what the messages say, as far as Windows' notification has it. It shows them on your screen, so whoever looks at it sees them too, keeps them in memory only until you have opened WhatsApp, and neither saves nor sends them. While a call rings, and for as long as a voice call accepted on the island then runs, it keeps that window of WhatsApp's off the screen. If that window had taken your keyboard and Windows does not let the island give it back, your typing goes there unseen.
- **Claude's questions** stay in a file on your own disk, and only a real mouse can press Allow or the assistant's OK (a tap of its key is OK too).

## Status and licence

Young and still changing: in use since 23 December 2026, on one PC with one screen. A second monitor is untested. The assistant's clicking is its newest part and has seen little real use so far: watch it, and keep a finger near <kbd>Esc</kbd>. [The plan](docs/plan.md) says exactly how everything should behave, and its last section lists what has not been tried for real yet.

No licence has been chosen so far, so normal copyright applies: read it and learn from it, but ask before you reuse the code. The download is there to be used.

Imagined, judged and nitpicked down to half a pixel by [luigilopesz](https://github.com/luigilopesz). Designed, written and tested with [Claude Code](https://claude.com/claude-code), which now tells its owner through this very island when it needs an answer.

<sub>Not affiliated with Apple, Spotify, Anthropic, Google or Meta; their names and logos belong to them. Weather data by [Open-Meteo.com](https://open-meteo.com/) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), rounded to whole degrees. Text is set in [Inter](https://rsms.me/inter/) (SIL Open Font License). Songs, artists, projects and meetings in the pictures are made up.</sub>
