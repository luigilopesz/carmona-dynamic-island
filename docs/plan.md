# Dynamic Island for Windows: the plan

Status: **approved** on 22 December 2026, built and in daily use since 23 December 2026. Of stage 6, sleep, screen changes and a second monitor are not tested yet.

The look is approved: `prototype/island-mockup.html`, built from the measured numbers in `docs/research/iphone-spec.md`. The real app copies that mockup. Where they differ, the mockup wins for looks and this plan wins for behaviour.

## 1. What it is

One small program for this PC. It floats at the top centre of the screen, shows Spotify and Claude Code, starts with Windows and stays out of the way.

| State | What you see |
|---|---|
| Nothing going on | A 4 px line stuck to the top edge |
| Music, slim | Cover, microphone (lyrics on/off), pause, next, wave (or the current lyric line) |
| Music, large (on hover) | The player from your picture. Below: shuffle, back, pause, next, loop. The "+" beside the song, the microphone under the wave |
| Claude, slim | Project name and "Needs you", "Done" or "Working" |
| Claude, large (on hover) | The full question or command, and your other sessions with state and time |
| Both | Pill plus a separate circle; a click on the circle swaps them |
| Full screen | Only the 4 px line; hover brings the pill back |

## 2. Behaviour

**Hover**
- Resting on the pill for 250 ms opens the large look. Leaving closes it after 300 ms. Claude's pill is stricter, see Claude below.
- Resting on a small button does not open it, so quick clicks work.
- The mouse counts as "on the island" while it is over the open player or over the place where the slim pill was.
- A closing island opens again only if the mouse moves onto it. A shape that passes under a still mouse never opens it.
- A click that makes the player smaller (lyrics back to wave) keeps it open until the mouse moves away.
- A mouse that only lies there is not using the island: it opens nothing, and it does not hold an alert or a paused song. It counts as soon as it moves on the island or clicks it. From a click on, it makes no difference whether it had moved before.

- With the mouse on a button, that icon grows a little (1.1) and the other buttons turn grey (50 %). Chosen on 23 December from seven looks: row E of `prototype/hover-variants.png`. What lights up is always what a click would press.

These rules also fix the two faults left in the mockup: a card that opened by itself in lyrics mode, and one that closed under a click.

**Other windows**
- Ctrl with the mouse on the island: it fades to 20 % and clicks go to the window below, until the mouse has left. Holding or tapping Ctrl both work.
- A turn of the wheel upwards on the island tucks it away into the 4 px line, as in full screen. The mouse on the line brings it out for the moment, a turn downwards there brings it back for good.
- A turn downwards on the island hides nothing: the island is squished a little and springs back. Only the picture moves; clicks go on as before. With Windows' animations off there is no squish. A sideways wheel does nothing.
- The wheel answers at its first step (one notch, or a touchpad's first movement). The island goes straight into the line in about a third of a second, what is inside going dark first, and comes back a little quicker than it peeks out. One turn is one change; a turn the other way counts at once.
- Menus, drop-downs and tooltips stay on top of the island for as long as they are open.
- Any other window may cover it for about 10 seconds, then the island is back on top.

**Music**
- Paused music stays for 30 seconds, then shrinks to the line. Hovering brings it back.
- While a Claude session is active the pill goes to Claude instead of the line, and the song's cover stays beside it as the circle for as long as Spotify has a song, however long it has been paused. A click on it gives the player pill, where play can be pressed.
- The circle comes out of the pill as on the iPhone: stretched, on a neck that thins until it snaps, a little past its place and back, round at rest. Out of the 4 px line it grows with the pill, and it goes back the same way without the swing.
- What you click stays. A click on the song's circle makes Spotify the main thing, with Claude as the circle, and so it stays: when the mouse leaves, through hours of pause, through play and the next song, and while sessions start, work and end. It ends when you click Claude's circle, when Spotify has no song any more or when the island quits. A moment with no Claude session does not end it (a paused song still goes to the line after 30 seconds then). A new alert from Claude still has its turn in the pill. (A click on Claude's circle holds only until something changes in a session.)
- The microphone, shuffle and loop are green with a dot when they are on (loop also has "one song"), a saved song has a green check: Spotify's own signs. Layout "Like Spotify", chosen on 23 December from three (`prototype/button-layouts.png`).
- The wave/lyrics choice is remembered. Songs without timed lyrics show the wave.
- At a new song the pill does not jump: while its lyrics are being looked up (4 seconds at most) the island keeps the look it had for the last song, with a ♪ for the line. If there are none, the wave comes back.
- If music plays on another device there is no sound here to analyse, so the wave moves in a neutral way.
- The time bar of the large player can be dragged, as Spotify's own: a white dot ends the played part. With the mouse on the bar that part turns green, a label shows the time under the mouse and everything else steps back. A press moves the dot, holding drags it, and the song jumps once, when you let go; the lyrics go with the dot. It works while paused too. Where Spotify allows no jump there is no dot.

**Claude**
- *Needs you:* a white spark runs along the top edge, then Claude takes the pill. With the music playing it has it for 8 seconds; then the music returns with an orange circle, which stays until you answer. With the music paused, also if you pause it during those 8 seconds, Claude keeps the pill until you answer; going to the session with the arrow is not yet an answer. Playing the song gives the pill back to it, and a click on the song's circle does at once, until a session newly needs you. A pause after that hands nothing over. The spark comes back every 5 seconds until you answer, in every look.
- *Done:* the spark, 5 seconds in the pill, also over a song you clicked to the front, then a green circle until you open it. It waits for background agents and workflows, like your bell does.
- If Claude or the terminal is already in front when it finishes, only the small circle shows. "Needs you" always shows in full.
- If an alert arrives while you are using the open player, the player stays. The spark runs and the circle turns orange, so a click never lands on the wrong thing.
- Full screen: the same sparks, on the line: one for done, one every 5 seconds for "needs you".
- Claude's pill opens its card in two ways: the mouse rests 250 ms anywhere on the pill (logo, project's name or state), or a click anywhere on it. The song's circle beside it does not open the card. The card opened by a click stays until the mouse has left it.
- To the session goes the arrow in the card (or the row of another session). There are no approve or deny buttons.
- The island makes no sound; your bell keeps doing that.

**Right-click menu:** the island's size (80, 90, 100 or 110 %), pause the island, start with Windows on/off, quit.

## 3. How it is built

**Native C++, drawn by Windows' own compositor.** One program file, no framework, nothing else to install.

Memory in realistic tests was about 12 MB with Spotify-size covers. An older-.NET version came out about the same, so memory is not the reason. The reasons are smooth animation without waking the NVIDIA card, and colour emoji in titles and lyrics. The price is more code.

The motion is copied number for number from the approved mockup. The app calculates it on a thread that does nothing else, so loading a cover or lyrics can never make it stutter; Windows puts the result on screen. (Changed on 22 December after approval: the first version of this plan let Windows' built-in springs run the motion, but those could not reproduce the mockup's liquid split.)

| Part | How |
|---|---|
| Song, cover, position, pause, skip, shuffle, loop | Windows' media controls. No Spotify login. |
| "+" (save the song) | Spotify's Web API with one login in the browser, about every six months again. Spotify's rules do not allow it beside lyrics from another service. It is a part of its own: if Spotify blocks it, only the "+" goes. Tests never touch the real account. |
| Wave | Listens to Spotify's own sound only, never the microphone, and splits it from bass to treble. Off when paused, and whenever the wave is not on screen (the 4 px line, the pill with lyrics, another card in front). With nothing to hear, the bars move calmly by themselves. |
| Lyrics | LRCLIB, a free public service. It receives the title, artist, album and length of Spotify's songs, and of no other player's. Results are kept on this PC. No personal details are sent. |
| Claude | A small add-on inside Claude Code writes each session's state to a file on this PC; the island watches that folder. |

**The Claude add-on**
- It is one folder with three small files in your Claude skills folder. `settings.json` stays as it is, which is simpler than the change you approved earlier.
- It uses a file rather than a local network port. No other program can listen in on a port, an island that starts late still sees the current state, and a closed island costs Claude nothing.
- It stores only what the pill shows: project, state, and the question or command. Never file contents. The file goes when the session ends.
- It avoids the four mistakes found in testing. Messages are written strictly in order. An answered command is forgotten at once. After `/clear` the old session is dropped. Menus such as `/model` do not count as "needs you".
- If several questions wait at once, it says how many instead of guessing which one is on screen.
- You will see the exact files before anything is installed.

**If the desktop app does not run add-ons,** ordinary hooks do the job instead. Then an alert clears only when the approved command ends, not the moment you approve it. That route does need a change to `settings.json`, with a backup, shown to you first.

## 4. Limits

Each stage is measured on this PC and does not pass above these.

| What | Limit |
|---|---|
| Memory, music playing | 25 MB |
| Processor at rest | about 0% |
| Processor with the wave moving, including Windows' share | 4% of one core |
| NVIDIA card | never woken |
| Keyboard focus | never taken |
| Clicks beside the pill | always reach the window below |

## 5. Stages

Each stage ends with something you can run. A builder writes it and a separate reviewer checks it before you see it.

| # | Stage | Done when |
|---|---|---|
| 1 | **The island itself**, with made-up songs: line, slim, large, circle, hover rules, animations, full screen, menu | It overlays the mockup within 1 px on your screen, and the limits above hold. This stage holds the biggest risks: the liquid split and the blur in native code. |
| 2 | **Spotify:** song, cover, colours, position, buttons | Skipping, pausing, restarting Spotify and playing on your phone all show correctly |
| 3 | **Claude:** add-on, alerts, session list, click to open | Approve, deny, question, background agent, `/clear` and two sessions at once all show correctly in the terminal and the desktop app |
| 4 | **Wave** | It follows your music, with every bar moving, and stops when paused |
| 5 | **Lyrics** | Lines change in time; songs without lyrics fall back to the wave |
| 6 | **Everyday use:** sleep, screen changes, a long run, start with Windows | A full day without a leak or a stuck state; final side-by-side with your picture |

Stages 2 and 3 can be built at the same time.

**For the builders.** Island logic (which look, when, for how long) is one plain part with no Windows calls and its own test program, because that is where the mockup's faults were. UI skills: `ui-ux-pro-max` for review; skip `shadcn`, `gsap`, `dataviz`, `material-3` and the web skills. NumberFlow and Sonner are web libraries and do not apply. No setting exists for anything not listed here.

## 6. What approving means

1. **Native C++**, as described above.
2. **The 4 px line stays in full screen**, as you asked. It can make Windows draw a borderless game slightly less directly. Stage 1 measures that on this PC, and if it costs frames, the line hides in games only. Older-style exclusive full-screen games cannot show it at all.
3. **Local commits** on a separate branch while building, because two builders at once need them. Nothing is pushed to GitHub.

Asked separately, when we get there: installing the Claude add-on, and turning on start with Windows.

## 7. Not proven yet

- Opening the exact desktop session with a click. The link exists but is undocumented; if it fails, the Claude window comes to the front instead. For terminals it is always the window, not the tab.
- That listening to Spotify never shows Windows' microphone icon. Nothing was logged as microphone use, but nobody has looked at the icon.
- Batch 3 (wave, lyrics, time bar, the new rules for Claude's pill) passed its on-screen test on 23 December with a made-up player and made-up sessions.
- With the real Spotify none of the three has been seen in the program: whether the wave follows the music, the lines change in time and a drag of the time bar jumps the song. The first real jump is yours.
- Anthropic can switch add-ons off remotely. The island would then show no Claude alerts until the hooks route is added.
