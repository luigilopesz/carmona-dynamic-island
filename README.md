<div align="center">

# Dynamic Island for Windows

**Your music and your Claude Code sessions, in one living black pill at the top of the screen.**

<img src="docs/readme/hero.webp" width="900" alt="The island plays a song, opens into a player, lets Claude's circle go, and shows a question from Claude">

`C++20` · `Windows 11` · `one file under 2 MB` · `no framework`

</div>

Apple's Dynamic Island is a phone feature that hides a camera. A PC has no camera to hide, so this one has to earn its place: it shows the song you are listening to, tells you the moment Claude Code needs you, and gets out of the way the rest of the time.

It is written from scratch in C++, drawn by Windows' own compositor, and its motion was measured, not guessed.

## What it does

| | |
|:---:|:---:|
| <img src="docs/readme/slim.png" alt="The slim pill with cover, buttons and wave"> | <img src="docs/readme/lyrics.png" alt="The slim pill with a line of lyrics"> |
| **The slim pill.** The wave follows the song you hear, bass on the left, treble on the right. | **Lyrics in time,** one click on the microphone away. No lyrics for a song? The wave stays. |
| <img src="docs/readme/player.png" alt="The large player"> | <img src="docs/readme/player-lyrics.png" alt="The large player with lyrics"> |
| **Rest the mouse on it** and it opens into a full player. Drag the bar to jump. | **The same player** with the line being sung and the next one. |
| <img src="docs/readme/both.png" alt="The song's pill with Claude's circle beside it"> | <img src="docs/readme/needs-you.png" alt="Claude's pill says that it needs you"> |
| **Two things at once.** Claude works in its own circle beside the song. Click it to swap. | **Claude needs you:** a spark runs along the edge every 5 seconds until you answer. |
| <img src="docs/readme/card.png" alt="Claude's question in the open card"> | <img src="docs/readme/line.png" alt="Only a thin line at the top edge, with the spark on it"> |
| **The whole question** at a glance, and an arrow that takes you to the session. | **Nothing going on, or full screen?** A 4-pixel line. Even there the spark finds you. |

## A drop, not a box

<div align="center">
<img src="docs/readme/split.webp" width="720" alt="The circle comes out of the pill in slow motion">
</div>

When Claude starts to work beside a song, its circle leaves the pill like a drop of ink: stretched while it still hangs on its neck, faster as the neck thins, a little past its place, and back.

We compared this with Apple's own animation **frame by frame**. Our first version looked almost right and felt wrong: the circle stretched after it broke off instead of before, hung still for 50 milliseconds, and the torn neck vanished within a single frame. Now it follows the measured curve.

<div align="center">
<img src="docs/readme/split.png" alt="Eight moments of the split, side by side">
</div>

The same care is in the parts nobody notices:

- **Corners** are Apple's continuous curve, not a rounded rectangle.
- **Springs** start from Apple's own footage: how fast, and how far past the goal, for each kind of movement.
- **The ring in the circle** sits within a tenth of a pixel of the exact middle, in every size and display scale we tested.
- **Scroll down on it** and it squishes and bounces back. It does nothing useful. It is lovely.

## So light you forget it

| | |
|---|---|
| Program | one file, 1.9 MB |
| Memory while a song plays | 11 to 15 MB, as Task Manager counts it |
| Processor at rest | 0 % |
| Processor with the wave moving | about 1 % of one core, plus Windows' own drawing |
| Frameworks, runtimes, browsers inside | none |

Measured on one Windows 11 PC, 1080p at 120 Hz. At rest it looks around once a second and sleeps in between, and it never wakes the dedicated graphics card.

## Never in the way

| You | The island |
|---|---|
| rest the mouse on it | opens |
| scroll up | slips into the thin line, at once |
| scroll down on the line | comes back |
| hold <kbd>Ctrl</kbd> over it | turns see-through, and clicks go to the window below |
| click the circle | swaps the song and Claude |
| right-click | size from 80 to 110 %, pause, start with Windows, quit |
| go full screen | is a 4-pixel line until you come back |

It never takes the keyboard, and a click next to the pill always reaches the window under it.

<div align="center">
<img src="docs/readme/menu.png" width="440" alt="The right-click menu inside the island">
</div>

## Try it

You need Windows 11 and the [Visual C++ build tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/).

```bat
git clone https://github.com/luigilopesz/carmona-dynamic-island
cd carmona-dynamic-island
.\build.cmd
.\build\island.exe
```

Play something in the Spotify app and it is there: no login, no setup.

**For Claude Code,** copy the folder `claude-addon` to `%USERPROFILE%\.claude\skills\dynamic-island` and start a new session.

**For the "+" button** (save the song), Spotify wants an app of your own. [Ten short steps](docs/research/spotify-save.md), once; they are at the end of that page.

## How it works

```mermaid
flowchart LR
    S[Spotify app] -->|Windows media controls| L
    S -->|its own sound only| W[Wave] --> L
    Y[LRCLIB] -->|timed lyrics| L
    C[Claude Code] -->|small add-on, one local file| L
    L["Logic<br>what is shown, when, for how long"] -->|one frame| D[Shape and drawing] --> O[Windows compositor]
```

- **One brain, no Windows in it.** Everything about *which look, when, for how long* is a plain C++ part that can be stepped in a test, frame by frame. More than 190 tests do that.
- **One outline.** Pill, neck and circle are a single path, calculated anew for each frame while it moves and not at all while it rests.
- **Sharp on purpose.** What sits still is painted for the exact fraction of a pixel it lands on.

**What leaves your PC:** the title, artist, album and length of a song, to [LRCLIB](https://lrclib.net), to find its lyrics. If you set up the "+", it also talks to Spotify to save the song. Nothing else. The wave hears Spotify only, never the microphone, and Claude's questions stay in a file on your own disk.

## Who made it

Imagined, judged and nitpicked down to half a pixel by [luigilopesz](https://github.com/luigilopesz). Designed, written and tested with [Claude Code](https://claude.com/claude-code), which now tells its owner through this very island when it needs an answer.

The plan is in [docs/plan.md](docs/plan.md), and the iPhone measurements are in [docs/research/iphone-spec.md](docs/research/iphone-spec.md).

<sub>A personal project, not affiliated with Apple, Spotify or Anthropic; their names and logos belong to them. Text is set in [Inter](https://rsms.me/inter/) (SIL Open Font License). Songs and artists in the pictures are made up.</sub>
