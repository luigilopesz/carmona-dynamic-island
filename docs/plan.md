# Dynamic Island for Windows: the plan

Status: **approved** on 22 December 2026, built and in daily use since 23 December 2026. Four things added since (the pointer that grows when shaken, WhatsApp in the circle, "Working" in blue, a finished Claude taking the pill) passed their on-screen tests the same day, with made-up messages and a made-up pointer. Of stage 6, sleep, screen changes and a second monitor are not tested yet. **Nine more things** (notes, timer, meeting, screenshot, Allow and Deny and the rest) are in since 24 December.

The look is approved: `prototype/island-mockup.html`, built from the measured numbers in `docs/research/iphone-spec.md`. The real app copies that mockup. Where they differ, the mockup wins for looks and this plan wins for behaviour.

## 1. What it is

One small program for this PC. It floats at the top centre of the screen, shows Spotify, Claude Code and new WhatsApp messages, starts with Windows and stays out of the way. It also makes the pointer large when you shake the mouse.

| State | What you see |
|---|---|
| Nothing going on | A 4 px line stuck to the top edge |
| Music, slim | Cover, microphone (lyrics on/off), pause, next, wave (or the current lyric line) |
| Music, large (on hover) | The player from your picture. Below: shuffle, back, pause, next, loop. The "+" beside the song, the microphone under the wave |
| Claude, slim | Project name and "Needs you", "Done" or "Working" |
| Claude, large (on hover) | The full question or command, and your other sessions with state and time |
| Both | Pill plus a separate circle; a click on the circle swaps them |
| WhatsApp message | The circle with WhatsApp's logo in a green ring; with nothing else on, a slim pill with "New message" |
| Full screen | Only the 4 px line; hover brings the pill back |
| Mouse shaken | The pointer grows into the Mac's arrow, black with a white edge |
| Charger, headphones | A short pill with the battery or the headphones, 4 to 8 seconds |
| Timer, meeting, screenshot | A circle beside the song or Claude, a pill of its own when nothing else is on |
| Microphone or camera in use | A small orange or green dot at the right end |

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
- *Done:* the spark, once, then Claude takes the pill, whichever window is in front. It has it as a question has it: with the music playing for 8 seconds, then a green circle until you open it; with the music paused, also over a song you clicked to the front, until you open it, it works again or you click the song's circle. It waits for background agents and workflows, like your bell does.
- What came while the island was away (full screen, tucked away, paused from the menu) has the pill on the way back over a paused song, a finish as a question.
- A question goes before a finish, in the pill and in time: a session that finishes meanwhile takes nothing from it, and has its turn once the question is answered, if its 8 seconds are not over (over a paused song it waits as long as it takes).
- One click goes to a finished conversation: while the session in the pill is "Done", a click anywhere on Claude's slim pill opens it, and so does one anywhere on the top part of its card. The arrow lights up for it. After a click that asked for a conversation, another within half a second asks for none: the second half of a double click would open the next finished one.
- A click meant for the song never opens Claude: if the mouse is on the island when a finish would take the pill, or a button is held, the pill stays as it is, and Claude has it, with its whole 8 seconds, once the mouse has left. A question takes the pill at once, as before.
- If an alert arrives while you are using the open player, the player stays. The spark runs and the circle turns orange, so a click never lands on the wrong thing.
- Full screen: the same sparks, on the line: one for done, one every 5 seconds for "needs you".
- *Working:* what says so is Claude Code's blue (`#257de0`) and pulsates as there, 1 to .72 and back every 2.8 s, all together: in the card a session's dot and "Working", and "working" in "Claude is working"; the circle's ring; "Working" in the slim pill. With Windows' animations off the blue is steady.
- Claude's pill opens its card in two ways: the mouse rests 250 ms anywhere on the pill (logo, project's name or state), or a click anywhere on it (on a "Done" one the click goes to the session instead). The song's circle beside it does not open the card. The card opened by a click stays until the mouse has left it.
- To the session goes the arrow in the card (or the row of another session), and on a finished one the whole pill and the card's top part. *Allow* and *Deny* on the open card answer Claude's question for Bash, PowerShell, web and reading, if the whole text is on the card; for everything else you answer in Claude. Claude's own prompt stays usable meanwhile, and the first answer counts.
- Only a real mouse can press them, half a second after they came up. Claude cannot press them, and there is no file or port it could write an answer to. What this does not stop: a program that already runs with your rights and means harm; that one could press the buttons in Claude itself as well.
- *Done:* the card shows the first three lines of the answer.
- The card's last row shows how much of Claude's 5-hour and weekly limit is used, in small rings: white, orange from 80 %, red from 95 %.
- Claude's news make no sound; your bell keeps doing that.

**WhatsApp** (a message is *waiting* from its arrival until WhatsApp has been opened on this PC; reading it on the phone is not seen)
- A message is a notification of the WhatsApp app for Windows, so a call or a reaction counts too. One that arrives while WhatsApp is the window in front is no news, nor is one that already lay there when the island started. Bringing WhatsApp to the front, by any way, ends the waiting.
- A new message: the white spark runs once and the circle turns into WhatsApp's: its logo in a ring of its green, faded over from what was there. With no circle beside the pill it comes out on its neck.
- More messages spark again, but never within 5 seconds of WhatsApp's last spark, and not while a spark is running.
- A question from Claude goes first: an orange circle beside the song stays orange until you answer. With the question in the pill the circle beside it is WhatsApp's. "Working" and "done" lend WhatsApp the circle.
- A click on the circle opens WhatsApp; nothing waits any more and the circle is what it was, or goes. It does not swap the song and Claude.
- With nothing else on: the spark, then a slim pill of WhatsApp's own for 5 seconds, then the line. While the message waits, moving onto the line brings that pill out. A click anywhere on it opens WhatsApp. It never opens large. When a song or a session comes, the pill is theirs.
- Nothing under a mouse in use is exchanged: the circle, the empty pill and WhatsApp's own pill change after the mouse has left them, and no circle comes or goes that would move the pill under it.
- Full screen or tucked away: only the spark on the line, once. Paused from the menu: nothing. Afterwards the circle is there if the message still waits, without a late spark.
- With the player, Claude's card or the menu open it stays; the spark runs on it and the circle is WhatsApp's once it has closed.

**Notes, the circle and the dot**
- *Short:* plugging in the charger (4 s), low battery at 20 and 10 % (8 s), Bluetooth headphones connecting (5 s). They borrow the pill and give it back; never under the mouse, over a card or over a question of Claude's.
- *Lasting:* a timer, the next meeting (from 10 minutes before until 5 after its start) and a new screenshot (60 s). Beside a song or Claude they are the circle, alone they have the pill. A second one is then the circle, and so is a paused song beside a timer or a meeting.
- The circle goes to the first of: Claude's question, an ended timer, a meeting, WhatsApp, a screenshot, a finished Claude, a running timer, Claude at work or the cover.
- *Timer:* 5, 10, 25 or 60 minutes from the right-click menu; pause, end or again on its card. The circle says only the minutes left ("25m"), in the last minute the seconds. At the end the spark every 5 seconds and one sound of Windows, until you click it away. This is the island's only sound.
- *Meeting:* pill and circle say only "in 5 min"; its title is on the card. Open goes to the meeting's link or to the calendar.
- *Screenshot:* drag it from the circle into another window (a copy; the file stays where it is) or click to open it. Only pictures Windows saves into its Screenshots folder.
- *Dot:* orange while a program uses the microphone, green for the camera; on the 4 px line its right end takes the colour.

**Big pointer**
- Shake the mouse quickly to and fro and the pointer becomes the Mac's arrow, 3 times its usual size; shaking on grows it to 5 times. About a quarter of a second after the last turn it shrinks back. Clicks keep landing at its tip.
- A flick across the screen and back, one circle, scrolling, dragging or a slow wiggle do not set it off, and nothing does while a mouse button is down or a program hides the pointer.
- Off in full screen and while the island is paused.

**Right-click menu:** the island's size (80, 90, 100 or 110 %), a timer (5, 10, 25 or 60 minutes), the monitor (1 to 4, from left to right; only with more than one), pause the island, start with Windows on/off, quit.

**Several monitors:** the island is on Windows' main one until another is chosen in the menu, and then on that one; while it is unplugged, on the main one. Full screen on the island's own monitor makes it the line. The big pointer goes by what Windows says of full screen, for the whole desk.

## 3. How it is built

**Native C++, drawn by Windows' own compositor.** One program file, no framework, nothing else to install.

An older-.NET version came out at about the same memory at first, so memory was not the reason. The reasons were smooth animation without waking the NVIDIA card, and colour emoji in titles and lyrics. The price is more code.

**At rest there is no drawing engine.** When nothing has been painted for 5 seconds, what is seen is copied into pictures Windows keeps on the screen by itself, and the whole drawing device goes. The next painting brings it back in about 33 ms. A lyric line in time with a playing song, a running timer and anything in motion keep it.

The motion is copied number for number from the approved mockup. The app calculates it on a thread that does nothing else, so loading a cover or lyrics can never make it stutter; Windows puts the result on screen. (Changed on 22 December after approval: the first version of this plan let Windows' built-in springs run the motion, but those could not reproduce the mockup's liquid split.)

| Part | How |
|---|---|
| Song, cover, position, pause, skip, shuffle, loop | Windows' media controls. No Spotify login. |
| "+" (save the song) | Spotify's Web API with one login in the browser, about every six months again. Spotify's rules do not allow it beside lyrics from another service. It is a part of its own: if Spotify blocks it, only the "+" goes. Tests never touch the real account. |
| Wave | Listens to Spotify's own sound only, never the microphone, and splits it from bass to treble. Off when paused, and whenever the wave is not on screen (the 4 px line, the pill with lyrics, another card in front). With nothing to hear, the bars move calmly by themselves. |
| Lyrics | LRCLIB, a free public service. It receives the title, artist, album and length of Spotify's songs, and of no other player's. Results are kept on this PC. No personal details are sent. |
| Claude | A small add-on inside Claude Code writes each session's state to a file on this PC; the island watches that folder. |
| WhatsApp | Windows' notification listener. Of a notification only the program it is from, its number and its time are read: never who wrote or a word of it. The wake-up is a change of Windows' notification state, which is undocumented; should it go, no message is heard of and nothing else breaks. |
| Allow, Deny | The add-on starts `island.exe --ask` from `C:\Program Files\Dynamic Island`, where only an administrator can write; it hands the question to the running island through a named pipe and waits for your click. Both check that the other is that same program. |
| Charger, battery, headphones, microphone, camera | Windows' own messages; nothing is polled. Only that they are in use is looked at, never sound or picture. |
| Next meeting | A small script in your own Google account that hands out the starts and titles of the next 24 hours; the island asks its secret address every 5 minutes. No Google password, no login in the island. |
| Big pointer | Raw input only as the sign that the mouse moves, then a look at where the pointer is, 60 times a second at most, until it rests. No mouse hook. The arrow has a click-through window of its own, and the real pointer is hidden meanwhile with Windows' Magnification API, which leaves your pointer settings alone. |

**The Claude add-on**
- It is one folder with three small files in your Claude skills folder. `settings.json` stays as it is, which is simpler than the change you approved earlier.
- It uses a file rather than a local network port. No other program can listen in on a port, an island that starts late still sees the current state, and a closed island costs Claude nothing.
- It stores only what the island shows: project, state, the question or command, the first 300 characters of the last answer, and the two limits. Never file contents. The file goes when the session ends.
- It avoids the four mistakes found in testing. Messages are written strictly in order. An answered command is forgotten at once. After `/clear` the old session is dropped. Menus such as `/model` do not count as "needs you".
- If several questions wait at once, it says how many instead of guessing which one is on screen.
- You will see the exact files before anything is installed.

**If the desktop app does not run add-ons,** ordinary hooks do the job instead. Then an alert clears only when the approved command ends, not the moment you approve it. That route does need a change to `settings.json`, with a backup, shown to you first.

## 4. Limits

Each stage is measured on this PC and does not pass above these.

| What | Limit |
|---|---|
| Memory, music playing (private bytes) | 11 MB |
| Processor at rest | about 0% |
| Processor with the wave moving, including Windows' share | 4% of one core |
| Processor while the mouse moves, watching for a shake | 1% of one core |
| From a WhatsApp notification to the island knowing of it | 1 second |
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
- The big pointer, WhatsApp in the circle, "Working" in blue and a finished Claude that takes the pill passed their on-screen tests on 23 December.
- Only your PC can show these: a real WhatsApp message reaching the island; your own pointer coming back if the island dies while it is hidden (`pointer_test --screen` kills a helper, but Windows reports "showing" either way, so only eyes can tell); and the feel of the shake, how easily it sets off and whether it ever does by accident.
- The nine new things passed their on-screen tests on 24 December with made-up data: every run twice or more, the one with the real connections eleven times in a row, and all of it once under the compiler's memory checker without a finding.
- Windows' media controls free the state of a player while another thread reads it: a program that asks beside the player's own updates dies within 2 seconds (`0xc0000374`). The island did ask that way in batches 1 to 5 and crashed once in a test. Now it reads only inside the handlers of those updates. One read is left outside, for a player that has said nothing for 100 ms; it can in theory still meet an update.
- Memory: private bytes 5.9 MB with only the line, 9.3 with a song, 9.9 after everything was used, 9.4 back at the line (five runs of a minute each). A full day of real use is not measured yet, and nobody has looked on a real screen at the 33 ms the island needs to wake after a rest.
- Of the nine new things only you can show: a real charger, headphones, microphone and camera; a real drag of a screenshot into Claude; Allow and Deny in the desktop app; your real limits; your calendar.
- The monitor choice was built with made-up monitors, as only one is connected to this PC. Not tried: the island moving to a real second one, pulling its cable, whether Windows keeps the monitor's name over a restart or another port, and a Store app's film in full screen there.
