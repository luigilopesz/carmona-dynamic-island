<div align="center">

# Dynamic Island for Windows

**Your music and your Claude Code sessions, in one living black pill at the top of the screen.**

<img src="docs/readme/hero.webp" width="900" alt="The island plays a song, opens into a player, lets Claude's circle go, and shows Claude's question with Deny and Allow">

`Windows 11` · `C++20` · `one 1.4 MB file` · `about 6 MB of memory at rest` · `no framework`

</div>

A phone's island hides a camera. A PC has no camera to hide, so this one has to earn its place: it shows the song you are listening to, tells you the moment Claude Code needs you, lets you answer from there, types what you say, and gets out of the way the rest of the time.

It is a young, personal project for Windows 11. There is no ready-made program to download: you build it yourself with one command.

## What it does

| | |
|:---:|:---:|
| <img src="docs/readme/slim.png" alt="The song's slim pill: cover, microphone, pause, next and wave"> | <img src="docs/readme/lyrics.png" alt="The slim pill with a line of lyrics and a green microphone"> |
| **The slim pill.** The wave follows the song you hear, bass on the left, treble on the right. | **Lyrics in time,** one click on the microphone away. No timed lyrics for a song? The wave stays. |
| <img src="docs/readme/player.png" alt="The large player: cover, title, time bar, shuffle, back, pause, next and loop"> | <img src="docs/readme/player-lyrics.png" alt="The large player with the line being sung and the next one"> |
| **Rest the mouse on it** and it opens into a full player. Drag the bar to jump. | **The same player** with the line being sung and the next one. The "+" saves the song. |
| <img src="docs/readme/both.png" alt="The song's pill with Claude's circle beside it"> | <img src="docs/readme/needs-you.png" alt="Claude's pill: my-app, Needs you; the song waits in the circle beside it"> |
| **Two things at once.** While Claude works, it has a circle of its own beside the song. Click it to swap. | **Claude needs you:** a white spark of light runs along the edge every 5 seconds until you answer. |
| <img src="docs/readme/card.png" alt="Claude asks to run npm test: the open card with Deny and Allow, and a second session at work"> | <img src="docs/readme/limits.png" alt="A finished session on the open card: the start of the answer, and rings for the 5-hour and the weekly limit"> |
| **Deny or Allow, right there.** Allow is offered only when you can read the whole command on the card. You can always answer in Claude Code as well. | **Claude is done:** the start of the answer, your other sessions, and how much of your limits is used. |
| <img src="docs/readme/whatsapp.png" alt="WhatsApp's pill: Marin Vale, New message"> | <img src="docs/readme/timer.png" alt="A timer with 18 minutes left as the circle beside the song's pill"> |
| **A WhatsApp message** says in the pill who wrote, for 5 seconds, then turns the circle green. A click opens WhatsApp. | **A timer** of 5, 10, 25 or 60 minutes, two clicks away in the menu. |
| <img src="docs/readme/headphones.png" alt="A short pill: Headphones, battery at 80 percent"> | <img src="docs/readme/meeting.png" alt="The card of the next meeting: Design review, 14:00 to 14:30, with buttons to open and to close it"> |
| **Bluetooth headphones, charger, low battery:** a few seconds in the pill, then the song is back. | **Your next meeting,** from ten minutes before it starts. The arrow joins a Google Meet, Zoom or Teams call, or else opens your calendar. |
| <img src="docs/readme/dictation.png" alt="A white sound wave fills the pill"> | <img src="docs/readme/dictation-song.png" alt="A white sound wave in the circle beside the song's pill"> |
| **Hold a key, speak, let go:** your words are typed where the cursor is. Tap it twice to keep your hands free. | **With a song or Claude in the pill,** the white wave keeps to the circle. |

And the small things: a finished Claude takes the pill in green, and one click brings you back to it: to the conversation in the desktop app, to the window of a terminal. A new screenshot waits in the circle for a minute, ready to be dragged into another window. A dot shows that a program uses your microphone or camera. And if you lose the mouse pointer, shake the mouse: the pointer grows into the Mac's arrow, and shrinks back 2 seconds after you stop.

## Try it

You need Windows 11, git, the Spotify app (the island listens to no other player) and the [Visual C++ build tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) with **Desktop development with C++**.

```bat
git clone https://github.com/luigilopesz/carmona-dynamic-island
cd carmona-dynamic-island
.\build.cmd
.\build\island.exe
```

The build takes about a minute. Then play something in the Spotify app and it is there: no login, no setup. A right-click on the island has everything there is to set, and Quit.

To look around without Spotify, quit it and start `.\build\island.exe --demo`: it plays a made-up song, and its right-click menu brings in others and made-up Claude sessions.

Everything else is optional:

| For | Do this once |
|---|---|
| **Claude Code** | Copy the folder `claude-addon` to `%USERPROFILE%\.claude\skills\dynamic-island` and start a new session. It is a plugin of a few hooks that writes each session's state into a file on your PC; what Claude does stays the same. |
| **Allow and Deny** | Quit the island, copy `build\island.exe` into `C:\Program Files\Dynamic Island` and start it there; again after each new build. Only an administrator can write to that folder, so another program cannot swap the file for its own. It is no shield against a harmful program that already runs with your rights. |
| **WhatsApp** | Nothing, if the WhatsApp app for Windows shows its notifications and Windows lets apps read them (Settings, Privacy, Notifications). The island never asks for it. |
| **Dictation** | Get a key at [Groq](https://console.groq.com/keys) and save it as the environment variable `GROQ_API_KEY` of your Windows account. Then right-click the island, click **Dictation key** and press the key you want to hold. It is off until you do. |
| **Meetings** | [Put a small script into your own Google account](docs/calendar/README.md). The island never sees your password. |
| **The "+" that saves a song** | [Register an app of your own at Spotify](docs/research/spotify-save.md); the steps are at the end of that page. Needs Spotify Premium. |

## Is it for you?

**Yes,** if you live between Spotify and Claude Code and want something that looks right, moves right and costs next to nothing.

**No,** if you want weather, notes, an AI chat, themes or a finished installer. [Atoll](https://github.com/Fuwni/dynamic-island-windows) is a Windows island that has them. This one does few things on purpose, and has no settings beyond its menu.

## So light you forget it

| | |
|---|---:|
| Program | one file, 1.4 MB |
| Memory, nothing going on | 4.5 MB |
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

Nothing going on, or a full-screen window? Then only a line of about 4 pixels is left at the top edge. Even there the spark finds you when Claude needs an answer, and a WhatsApp call that rings still opens its card.

| You | The island |
|---|---|
| rest the mouse on it | opens |
| scroll up on it or near it | slips into the thin line, at once |
| scroll down there, or on the line | comes back |
| hold <kbd>Ctrl</kbd> over it | turns see-through, and clicks go to the window below |
| click the circle | swaps the song and Claude, or opens what the circle stands for |
| right-click | size from 80 to 110 %, timer, monitor (if you have several), pause, start with Windows, dictation key, quit |
| go full screen | is that thin line until you come back |

Scrolling works a little beside and below the island too, and on a touchpad it goes by the way your fingers move.

It never takes the keyboard from the window you type in, and a click beside the pill reaches the window under it. Only the thin line takes clicks a few pixels past what it shows.

<div align="center">
<img src="docs/readme/menu.png" width="440" alt="The right-click menu inside the island: size, timer, monitor, pause, start with Windows, dictation key, quit">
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
    G[Your calendar script] -->|next meetings| L
    L["Logic<br>what is shown, when, for how long"] -->|one frame| D[Shape and drawing] --> O[Windows compositor]
```

- **One brain, no Windows in it.** Everything about *which look, when, for how long* is a plain C++ part that a test can step through, frame by frame. `test\build.cmd` builds and runs those tests.
- **One outline.** Pill, neck and circle are a single path, calculated anew for each frame while it moves and not at all while it rests.
- **Sharp at every size.** What sits still is painted for exactly the pixels it lands on, so text stays crisp at 80 % as at 110 %.

**What leaves your PC:** the title, artist, album and length of each song Spotify plays, to [LRCLIB](https://lrclib.net), to find its lyrics. If you set them up, the "+" talks to Spotify, the meetings to your own Google script, and a dictation sends what you say while it runs to [Groq](https://groq.com), which writes it down and tidies it up. Nothing else: no account, no statistics.

**What stays:** the song's wave hears Spotify only; the microphone is on during a dictation and at no other time. With a dictation key chosen, the island watches the keyboard for that key and notes no other. A dictated text is pasted through the clipboard, which gets back what it held. Of a WhatsApp message's notification the island reads who wrote (or the group's name), shows it and keeps it nowhere; never the message. Of a call that rings it reads who calls, the same way. While it rings, and for as long as a voice call accepted on the island then runs, the island keeps that window of WhatsApp's off the screen; if it had taken your keyboard and Windows does not let the island give it back, your typing goes there unseen. Claude's questions stay in a file on your own disk, and only a real mouse can press Allow.

## Status and licence

Young and still changing: in use since 23 December 2026, on one PC with one screen. A second monitor is untested. [The plan](docs/plan.md) says exactly how everything should behave, and its last section lists what has not been tried for real yet.

No licence has been chosen so far, so normal copyright applies: read it and learn from it, but ask before you reuse the code.

Imagined, judged and nitpicked down to half a pixel by [luigilopesz](https://github.com/luigilopesz). Designed, written and tested with [Claude Code](https://claude.com/claude-code), which now tells its owner through this very island when it needs an answer.

<sub>Not affiliated with Apple, Spotify, Anthropic, Google or Meta; their names and logos belong to them. Text is set in [Inter](https://rsms.me/inter/) (SIL Open Font License). Songs, artists, projects and meetings in the pictures are made up.</sub>
