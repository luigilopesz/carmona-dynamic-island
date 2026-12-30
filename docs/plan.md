# Dynamic Island for Windows: the plan

Status: **approved** on 22 December 2026, built and in daily use since 23 December 2026. Four things added since (the pointer that grows when shaken, WhatsApp in the circle, "Working" in blue, a finished Claude taking the pill) passed their on-screen tests the same day, with made-up messages and a made-up pointer. Of stage 6, sleep, screen changes and a second monitor are not tested yet. **Nine more things** (notes, timer, meeting, screenshot, Allow and Deny and the rest) are in since 24 December.

The look is approved: `prototype/island-mockup.html`, built from the measured numbers in `docs/research/iphone-spec.md`. The real app copies that mockup. Where they differ, the mockup wins for looks and this plan wins for behaviour.

## 1. What it is

One small program for this PC. It floats at the top centre of the screen, shows Spotify, Claude Code and new WhatsApp messages, starts with Windows and stays out of the way. It also makes the pointer large when you shake the mouse.

| State | What you see |
|---|---|
| Nothing going on | A slim pill with the time and the weather; resting the mouse on it, or a click, opens "Today". What waits (WhatsApp, a screenshot, a paused song) is the circle beside it |
| Music, slim | Cover, microphone (lyrics on/off), pause, next, wave (or the current lyric line) |
| Music, large (on hover) | The player from your picture. Below: shuffle, back, pause, next, loop. The "+" beside the song, the microphone under the wave |
| Claude, slim | Project name and "Needs you", "Done" or "Working"; after "Done" a green OK |
| Claude, large (on hover) | The full question or command, and your other sessions with state and time |
| Both | Pill plus a separate circle; a click on the circle swaps them |
| WhatsApp message | A card with who wrote and what, for as long as it takes to read; then the circle with WhatsApp's logo in a green ring |
| WhatsApp call | A card that opens by itself: who calls, a red button to decline and a green one to accept. An accepted voice call stays: its time in the pill, mute and hang up on its card |
| Full screen | Only the 4 px line; hover brings the pill back; a call that rings opens its card all the same |
| Mouse shaken | The pointer grows into the Mac's arrow, black with a white edge |
| Charger, headphones | A short pill with the battery or the headphones, 4 to 8 seconds |
| Timer, meeting, screenshot | A circle beside the song or Claude. With nothing else on a timer or a meeting has the pill; a screenshot has it for 8 seconds, then it is the circle beside the time |
| Microphone or camera in use | A small orange or green dot at the right end |
| The assistant | Hold its key and ask: a card answers, a ring marks the thing on the screen, or it does it for you, with your OK before anything is sent or deleted |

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
- A turn of the wheel upwards on the island or near it tucks it away into the 4 px line, as in full screen. The mouse on the line brings it out for the moment; a turn downwards there, or near where it was, brings it back for good.
- Near is 80 DIP to the left and right of the slim pill (its circle included) and 50 DIP below it, up to the screen's edge. It counts for the wheel alone: clicks, hover and opening stay on the island, and the window below gets the turn too. Not with Ctrl, Alt or a mouse button down there.
- On a touchpad two fingers count by their own direction, whichever way Windows has the page scroll: up is the wheel upwards, down the wheel downwards. Inside a swipe a step the other way counts only from the second one in a row.
- A turn downwards on the island hides nothing: the island is squished a little and springs back. Only the picture moves; clicks go on as before. With Windows' animations off there is no squish. A sideways wheel does nothing.
- The wheel answers at its first step (one notch, or a touchpad's first movement). The island goes straight into the line in about a third of a second, what is inside going dark first, and comes back a little quicker than it peeks out. One turn is one change; a turn the other way counts at once (a touchpad's from its second step).
- Menus, drop-downs and tooltips stay on top of the island for as long as they are open.
- Any other window may cover it for about 10 seconds, then the island is back on top.

**Music**
- Paused music stays for 30 seconds, then gives way to the time, with its cover on the circle beside it; a click on that brings the player pill, and the mouse on the time's pill changes nothing. Out of the line (full screen, tucked away) hovering brings the song back.
- While a Claude session is active the pill goes to Claude instead of the time, and the song's cover stays beside it as the circle for as long as Spotify has a song, however long it has been paused. A click on it gives the player pill, where play can be pressed.
- The circle comes out of the pill as on the iPhone: stretched, on a neck that thins until it snaps, a little past its place and back, round at rest. Out of the 4 px line it grows with the pill, and it goes back the same way without the swing.
- What you click stays. A click on the song's circle makes Spotify the main thing, with Claude as the circle, and so it stays: when the mouse leaves, through hours of pause, through play and the next song, and while sessions start, work and end. It ends when you click Claude's circle, when Spotify has no song any more or when the island quits. A moment with no Claude session does not end it (a paused song still gives way to the time after 30 seconds then). A new alert from Claude still has its turn in the pill. (A click on Claude's circle holds only until something changes in a session.)
- A pinned conversation (see Claude) has the pill over a playing song too: the song is the circle. A click on that circle brings the song into the pill, where it stays, and a click on Claude's circle brings the conversation back. The circle beside the song has the ring of the most urgent of all conversations.
- The microphone, shuffle and loop are green with a dot when they are on (loop also has "one song"), a saved song has a green check: Spotify's own signs. Layout "Like Spotify", chosen on 23 December from three (`prototype/button-layouts.png`).
- The wave/lyrics choice is remembered. Songs without timed lyrics show the wave.
- At a new song the pill does not jump: while its lyrics are being looked up (4 seconds at most) the island keeps the look it had for the last song, with a ♪ for the line. If there are none, the wave comes back.
- If music plays on another device there is no sound here to analyse, so the wave moves in a neutral way.
- The time bar of the large player can be dragged, as Spotify's own: a white dot ends the played part. With the mouse on the bar that part turns green, a label shows the time under the mouse and everything else steps back. A press moves the dot, holding drags it, and the song jumps once, when you let go; the lyrics go with the dot. It works while paused too. Where Spotify allows no jump there is no dot.

**Claude**
- *Needs you:* a white spark runs along the top edge, then Claude takes the pill. With the music playing it has it for 8 seconds; then the music returns with an orange circle, which stays until you answer. With the music paused, also if you pause it during those 8 seconds, Claude keeps the pill until you answer; going to the session with the arrow is not yet an answer. Playing the song gives the pill back to it, and a click on the song's circle does at once, until a session newly needs you. A pause after that hands nothing over. The spark comes back every 5 seconds until you answer, in every look.
- *Done:* the spark, once, then Claude takes the pill, whichever window is in front. It has it as a question has it: with the music playing for 8 seconds, then a green circle until you clear or open it; with the music paused, also over a song you clicked to the front, until you clear or open it, it works again or you click the song's circle. A conversation is done once it has answered, also while its background agents and workflows still work. It works again with its next turn; a question one of them asks after the answer does not make that answer done a second time.
- *The newest on top:* a question goes first, the oldest one. Done and working come after it together, whichever entered its state last on top, and the pin goes over that. A done one further down is not lost: its green dot is on Claude's logo.
- What came while the island was away (full screen, tucked away, paused from the menu) has the pill on the way back over a paused song, a finish as a question.
- A question goes before a finish, in the pill and in time: a session that finishes meanwhile takes nothing from it, and has its turn once the question is answered, if its 8 seconds are not over (over a paused song it waits as long as it takes). The one just answered is then the newer one and stands on top, with the finished one's green dot.
- *OK* clears a finished conversation and opens no window: it is gone until it enters a new state. One that was done before the island started counts as cleared this way. In the slim pill it is a green capsule after "Done"; on the card it stands under the answer's lines beside a grey *Open*, which goes to the session, and on the other conversations' rows it stands where "Done" was. With none left the card closes. After an OK or a click that asked for a conversation, another within half a second clears and asks for none: the second half of a double click would hit the next finished one.
- *Pin:* every conversation on the card has a small pin, grey, and filled white where it is set; one at a time, a second click takes it off. The pinned conversation has the main pill for as long as it is on screen (at work, asking, finished and not yet cleared), with a small pin after its name. Others do not take the pill: a finish sparks once and puts a green dot on Claude's logo, a question sparks every 5 seconds and puts an orange one, which goes before the green. The same dots are there without a pin, for what the ones below the top one say. On the card the pinned one is on top, except while another asks and it does not: only the top has Allow and Deny. A new pin takes its place once the card has closed. Cleared with OK, the pin stays and has the pill again when the conversation works again. A restart of the island forgets it.
- A click meant for the song never opens Claude: if the mouse is on the island when a finish would take the pill, or a button is held, the pill stays as it is, and Claude has it, with its whole 8 seconds, once the mouse has left. A question takes the pill at once, as before.
- If an alert arrives while you are using the open player, the player stays. The spark runs and the circle turns orange, so a click never lands on the wrong thing.
- Full screen: the same sparks, on the line: one for done, one every 5 seconds for "needs you".
- *Working:* what says so is Claude Code's blue (`#257de0`) and pulsates as there, 1 to .72 and back every 2.8 s, all together: in the card a session's dot and "Working", and "working" in "Claude is working"; the circle's ring; "Working" in the slim pill. With Windows' animations off the blue is steady.
- Claude's pill opens its card in two ways: the mouse rests 250 ms anywhere on the pill (logo, project's name or state), or a click anywhere on it (on a "Done" one anywhere but its OK, and resting on OK opens nothing). The song's circle beside it does not open the card. The card opened by a click stays until the mouse has left it.
- To the session goes the arrow in the card (on a finished one *Open*), or the row of another session. *Allow* and *Deny* on the open card answer Claude's question for Bash, PowerShell, web and reading, if the whole text is on the card; for everything else you answer in Claude. Claude's own prompt stays usable meanwhile, and the first answer counts.
- Only a real mouse can press them, half a second after they came up. Claude cannot press them, and there is no file or port it could write an answer to. What this does not stop: a program that already runs with your rights and means harm; that one could press the buttons in Claude itself as well.
- *Done:* the card shows the first three lines of the answer.
- The card's last row shows how much of Claude's 5-hour and weekly limit is used, in small rings: white, orange from 80 %, red from 95 %.
- The slim pill shows the two limits too, between the project's name and the state word: a small ring with its number for the 5 hours, then for the week, coloured as on the card. One not known is an empty ring and a grey "–"; with neither known the pill is as it was. The pill widens by what they need once its spare room is used up.
- Claude's news make no sound; your bell keeps doing that.

**WhatsApp** (a message is *waiting* from its arrival until WhatsApp has been opened on this PC; reading it on the phone is not seen)
- A message is a notification of the WhatsApp app for Windows, so a call or a reaction counts too. One that arrives while WhatsApp is the window in front is no news, nor is one that already lay there when the island started. Bringing WhatsApp to the front, by any way, ends the waiting.
- **The card** (where the notification has words): when the spark has run it takes the whole island, straight out of whatever pill is there, for 4 s and .05 s for each letter, 5 at least and 12 at most. 408 wide: WhatsApp's logo on its green, who wrote, under it "WhatsApp, now" (from a minute after it came "WhatsApp, 14:32"), and what was written: the newest messages of whoever wrote last that still wait, three at most, oldest at the top, each in a green bubble of its own, up to 4 lines, what is longer ending in "…". A message without words is no bubble, and where the newest has none there is no card. With the mouse on it it stays; a click anywhere on it opens WhatsApp. Another message changes it in place and it has the time to read all it shows from then, but no more than 15 s since it came out and no less than 5 s from that message, if no mouse is on it. It comes by the rules below, and also not while a dictation's wave or the assistant is there. While the message waits, resting the mouse 250 ms on WhatsApp's circle opens it again, whatever has the pill, and leaving closes it; a question of Claude's or a call that comes meanwhile goes first. What the next points say of the slim pill holds for the card's turn too, but for its size, its time and what a later message does.
- A new message with no words: the white spark runs once, and when it has run WhatsApp's slim pill takes the main pill for 5 seconds, whatever has it (a song, Claude at work, nothing): the logo, who wrote (or the group's name; where none is known, "WhatsApp") and "New message", 246 wide, or as wide as the name needs up to 340, where a longer one ends in "…". It has no circle beside it and never opens large; a click anywhere on it opens WhatsApp. Then the pill is what it was and the circle is WhatsApp's: its logo in a ring of its green, faded over from what was there. With no circle beside the pill it comes out on its neck.
- It borrows the pill as a short note does: not from under the mouse, over a card or the menu, or while a button is held; it waits for that, and lapses when its 5 seconds are over. With the mouse on it, it stays until the mouse has left. It takes the pill from none of these, and the circle says it then: a question of Claude's, a finish in its 8 seconds, a call, a short note, a meeting in its 8 seconds. A question or a finish that comes while it is out takes the pill from it.
- Another message while it is out: from the same person nothing changes and it gets no more time; from somebody else the name changes in place and has 5 seconds of its own.
- More messages spark again, but never within 5 seconds of WhatsApp's last spark, and not while a spark is running.
- A question from Claude goes first: an orange circle beside the song stays orange until you answer. With the question in the pill the circle beside it is WhatsApp's. "Working" and "done" lend WhatsApp the circle.
- A click on the circle opens WhatsApp; nothing waits any more and the circle is what it was, or goes. It does not swap the song and Claude.
- With nothing else on the time takes its place, with WhatsApp's circle beside it. While the message waits, moving onto the line (full screen, tucked away) brings the slim pill out again, with the last name; resting on it opens the card. A song or a session that comes while it is out has the pill after its 5 seconds.
- Nothing under a mouse in use is exchanged: the circle, the empty pill and WhatsApp's own pill change after the mouse has left them, and no circle comes or goes that would move the pill under it.
- Full screen or tucked away: only the spark on the line, once. Paused from the menu: nothing. Afterwards the circle is there if the message still waits, without a late spark.
- With the player, Claude's card or the menu open it stays; the spark runs on it, and the circle is WhatsApp's once it has closed (WhatsApp's pill first, if its 5 seconds still run).

**Calls** (WhatsApp; not yet tried with a real call)
- When WhatsApp rings, a white spark runs and the island opens by itself into a card: WhatsApp's logo, who calls, "WhatsApp call" (video or group call), a red button that declines and a green one that accepts. It stays for as long as it rings, and the spark comes back every 5 seconds.
- It goes over everything, also a game or film in full screen and the menu. While a call's card is up, ringing or running, a right click does nothing; from the line it opens the menu, also while it rings, and the card then waits until the menu has closed. A turn of the wheel upwards puts a ringing card into the line for this call only; the mouse on the line brings it back.
- Only your own mouse can press the card's buttons. They work half a second after they can be seen, with a move of the mouse on the button after that.
- You do not see WhatsApp's ringing window. After Decline WhatsApp closes it. After Accept on a video or group call it comes back to its place at once, and there you see the picture and hang up. If its ringing window had taken the keyboard, the island hands it back where Windows allows; where it does not, what you type goes into the window you do not see.
- *An accepted voice call stays in the island*, and WhatsApp's window stays away. The pill is the call's for as long as it runs: WhatsApp's logo and the running time in the call's green ("0:42", from an hour on "1:02:07"), before that "Connecting" until WhatsApp's hang-up button is there (10 s at most). A song or a session of Claude's is the circle beside it, and a click on the circle swaps them; then the call is the circle, its logo in a green ring. Claude's question sparks and is the orange circle; neither it, a finish nor a short note takes the pill from a running call.
- The mouse resting on that pill, or a click on it, opens its card: logo, name, running time, a microphone button (muted: crossed, on red) and a red one that hangs up. No card while it connects. A click on the logo or the name brings WhatsApp's window back to its place and to the front; the call stays in the island too, and the window is not moved again.
- Ended by either side, "Call ended" and its time stand on the pill for 2 seconds. Full screen or tucked away it is only the line, with a green right end; a running call does not come out by itself.
- While the window is away, Alt+Tab to it only hands the keyboard back (the logo is the way there), and a request to go over to video is not seen.
- Where the island is not sure that a window is ringing, or does not recognise what the running call's window shows, or something breaks, or you pause or quit the island, WhatsApp's window is where it was (or on a monitor that is there), with no "Call ended".
- A second call while one rings: the first stays, the second shows after it if it still rings. Its own window is seen until then. A second call while one runs is left as WhatsApp shows it.
- Who calls is shown and kept nowhere.

**Notes, the circle and the dot**
- *Short:* plugging in the charger (4 s), low battery at 20 and 10 % (8 s), Bluetooth headphones connecting (5 s), the calendar just connected ("Calendar connected", 5 s). They borrow the pill and give it back; never under the mouse, over a card or over a question of Claude's.
- *Lasting:* a timer, the next meeting (from 10 minutes before until 5 after its start) and a new screenshot (60 s). Beside a song or Claude they are the circle, alone they have the pill: a timer while it runs, a meeting until it has gone or is closed, a screenshot for its first 8 seconds, after which it is the circle beside the time. A second one is then the circle, and so is a paused song beside a timer or a meeting.
- The circle goes to the first of: Claude's question, a running call that is not in the pill, an ended timer, a meeting, WhatsApp, a screenshot, a finished Claude, a running timer, Claude at work or the cover.
- *Timer:* 5, 10, 25 or 60 minutes from the right-click menu; pause, end or again on its card. The circle says only the minutes left ("25m"), in the last minute the seconds. At the end the spark every 5 seconds and one sound of Windows, until you click it away. This is the island's only sound.
- *Meeting:* the pill says its title and "in 5 min", growing with the title from 193 to 300, past that the title fades out; the circle says only the minutes; the card has title and times. Open goes to the meeting's link or to the calendar.
- *Screenshot:* drag it from the circle into another window (a copy; the file stays where it is) or click to open it. Only pictures Windows saves into its Screenshots folder.
- *Dot:* orange while a program uses the microphone, green for the camera; on the 4 px line its right end takes the colour, and is green while a call runs.

**Big pointer**
- Shake the mouse quickly to and fro and the pointer becomes the Mac's arrow, 3 times its usual size; shaking on grows it to 5 times. It stays large for 2 seconds after the last turn of the shake, then shrinks back; shaking again starts the 2 seconds over, moving the mouse as usual does not. Clicks keep landing at its tip.
- A flick across the screen and back, one circle, scrolling, dragging or a slow wiggle do not set it off, and nothing does while a mouse button is down or a program hides the pointer.
- Off in full screen and while the island is paused.

**Nothing on**
- With nothing else on the pill is there, with the mouse or without. It is the 4 px line only tucked away by the wheel, in full screen, paused from the menu, and for the moment of a move to another monitor.
- The pill, 193 wide: the time and the weather; without weather the date and the time; from an hour before a meeting that starts today its name and start, drawn as the meeting's own pill. The time is exchanged as the minute turns: one wake a minute, and none while the pill is not there.
- The mouse resting 250 ms on the pill, or a click on it, opens **Today** (408 × 226, or 190 with no meeting later today): time, date, the weather level with the time and under it the town it is for, the next meeting, and four buttons. **Spotify** opens it; **WhatsApp** opens it, and nothing waits any more; **Timer** turns the four into 5, 10, 25 and 60; **Claude** opens the Claude app, else `claude:`, else claude.ai. A click on the town's name ("Set town" where none is known) lets you type another: up to three towns come from the second letter on, Enter or a click takes one, Esc leaves it as it was; with a chosen town the empty field offers "Use Windows' location". Only there does the island take the keyboard, and it gives it back to the window that had it. A pill that comes under a mouse at rest is no move onto it. What comes while the card is open waits, except a ringing call, the menu, a dictation and the assistant.

**Right-click menu:** the island's size (80, 90, 100 or 110 %), a timer (5, 10, 25 or 60 minutes), the monitor (1 to 4, from left to right; only with more than one), pause the island, start with Windows on/off, the weather on/off (off until switched on), the dictation key, the assistant key, API keys, check for updates, quit.

**API keys** is a second page of that menu, on the same card; its first row goes back, and the menu always opens on its first page. It has Groq (your voice), Claude (the assistant), Spotify (the Client ID for the "+") and Calendar (your Google sign-in), so that none of them needs a command or a file.
- Copy the key, then click **Paste**. The clipboard is read at that click only and never written. What does not look like that key is turned down with "Copy the key first". **Get** opens the page where you get it.
- A Groq or Claude key is tried before it is kept, by asking for the list of models, which costs nothing: Groq's at `api.groq.com`, Claude's at `api.anthropic.com`, with nothing sent but the key. "Works": kept. Turned down: not kept, and what was there stays. No answer: kept as "Saved". Opening the page tries a key that is already there the same way, pasted or set in Windows, until it has been accepted once since the start, and stores nothing by that.
- They are kept in Windows' Credential Manager, under `Dynamic Island/`. The Spotify Client ID stays a text file in `.dynamic-island` in your user folder, and works at once.
- **Calendar** has no key to copy: **Connect** opens Google's own sign-in in your browser and the menu closes; after Allow it works. The entry says "For meetings" before, "Finish in the browser" while it is open (Connect opens it again), then "Connected" with a green tick and **Remove**. Cancel at Google or a failure: "Not connected". No end within 5 minutes: as before the click. Google ended it: "Connect again". The browser is opened only by your click. With `--demo` it is "Connected" at once.
- **Spotify** is for the "+" alone. Without a Client ID it has **Get** and **Paste**, and a pasted ID is kept and begins the sign-in at once. With one it has **Paste** and **Connect**, which opens Spotify's own sign-in in your browser and closes the menu; then "Connected" with a green tick and **Remove**, which signs you out and keeps the ID. Cancel or a failure: "Not connected". Spotify ended it: "Connect again". No end within 3 minutes: as before the click. With `--demo` it is "Connected" at once.
- **Remove** asks "Sure?" first. A key set as an environment variable has the row of any other key, and one pasted here goes before it. After Remove the island uses neither, also after a new start, until you paste one: it notes that in its own entry and leaves your variable as it is.
- No key is ever shown, not even a part, or logged. With `--demo` the page is made up and nothing on the PC is read or changed.

**Check for updates** is a row of that menu, with the island's own version at its right. Nothing is asked without that click, and nothing a second time by itself: no timer, no look at start.
- At the click the island asks `github.com` for the newest release's `latest.json`, which names its version and the size and SHA-256 of its `island.exe`, and only if that is newer does it download that `island.exe` from there. `api.github.com` is not asked: it turns everyone on one internet connection away after 60 questions an hour. Nothing is sent but the request and the name "DynamicIslandForWindows/1.0".
- The file is used only if its size and its SHA-256 are the ones `latest.json` states for it and it begins as a program does. No older version is put over a newer one.
- How it changes its place: the new file is written beside the island as `island-new.exe`, the running one is renamed to `island-old.exe` (Windows allows that), and the new one takes its name. Where only an administrator may write, as in Program Files, Windows asks, and the island starts itself once more as one, only to do this.
- Then the island quits as with Quit and starts the new one, which says "Updated to 0.2.0" for 5 seconds. If that one does not start, `island-old.exe` is started instead; it stays there until the next update.
- Meanwhile the menu stays, and its row says where it is: "Checking…", "Getting 0.2.0…", "Up to date", "GitHub can't be reached", "The update failed", "Windows didn't allow it". With `--demo` it only says "Checking…" and then "Up to date", with no network.

**Dictation**
- Off until a key is chosen: right-click, "Dictation key", then press the key. Delete there turns it off again.
- Hold the key, speak, let go: the text is pasted where the cursor is. Two quick taps keep it listening without the key, until the key is pressed again or the wave is clicked. Esc cancels.
- With nothing else on, or the island tucked away, a white wave of 25 bars has the main pill. Beside a song or Claude it is 5 bars on the circle. A ripple runs through it while the text is written.
- Trouble is told as a short note: no key, key not accepted, limit reached, no connection, no microphone, microphone blocked.
- The recording and then its text go to Groq (`whisper-large-v3-turbo`, then `openai/gpt-oss-20b` to tidy up), with your Groq key, pasted on the API keys page or set as the environment variable `GROQ_API_KEY`; it is never shown or logged. Nothing is recorded outside a dictation or a question to the assistant.

**The assistant**
- Off until a key is chosen: right-click, "Assistant key", then press the key. Delete there turns it off again. It cannot be the dictation's key.
- Hold the key, ask, let go, or tap it twice to keep your hands free: the main pill has Claude's logo and the white wave, then "Looking".
- It answers on a card 408 wide: Claude's logo and up to three lines. Where it means a thing on the screen, a ring goes round it and the card says "Click it, or Esc to close". An answer with no ring stays for 6 seconds and 0.05 more for each letter, longer while the mouse is on it. A click on the card closes it.
- Asked to do something, it does it, several steps at once and with nothing asked in between: it clicks, double-clicks, right-clicks, scrolls, types, presses keys, opens an app, a folder or a web address, and waits. It goes by the picture and by a numbered list of the controls in the window in front. While it looks and works the pill says so in blue ("Looking", "Clicking “Attach”", "Typing"), a ring is on the target, and at the pill's right end is a round **Stop**: any click of a real mouse on it stops at once.
- It stops for your OK before what others get to see or what cannot be undone: sending, posting, sharing, commenting, calling, deleting, closing without saving; before Enter anywhere but on a button or in a search box, before Delete outside a text field, and before opening a web address other than Google, YouTube, Bing, DuckDuckGo, Wikipedia or one you named. It asks "Click “Send”?" with Stop and OK; only a click of a real mouse on OK counts, or a tap of the key, and then it goes on by itself.
- It never does the rest, which stays yours: paying, buying, ordering, subscribing, passwords, signing in or out, installing and uninstalling, giving a permission or a consent, typing or keys in a terminal, its own windows and a program that runs as administrator. It rings the thing and says "This one is yours to click", or says that it leaves that to you. It knows these by their names too, so read the question before you say OK.
- Stop, Esc or saying only "stop" ends it, with nothing more done; going to another program's window does too. Say something else while it works and it goes by that. A question takes at most 20 looks at the screen. An answer, a ring or a question to you is over after 60 seconds, or when another window comes in front.
- The island never covers what is ringed: the pill stands in for the card, with a small OK, and where even the pill would cover it, it is see-through, the click goes to what is below, and the key's tap is the OK. Else the pill takes your clicks also while it looks and works.
- It goes before everything but a call that rings, also with the island tucked away or in full screen. Afterwards all is as it was.
- Trouble is told as a short note: no Claude key, key not accepted, no API credit, limit reached, no connection, Claude will not help. Where Claude answers with another error, is busy, or sends nothing usable, a card says which, in Claude's own words where it gave some.
- A simple task goes to Claude Haiku, a harder one to Sonnet, the hardest to Opus; it decides that by itself, moves up if something does not work, and "Open Spotify" needs no Claude at all.
- **What it sends:** with each question, and again after each round of its steps, up to 20 times and without another word from you, a picture of the whole screen of the window in front and the list of that window's controls (their names and what stands in their text fields, never a password) go to Anthropic, and Anthropic keeps them for 30 days. With a password manager in front nothing is looked at or sent. The picture is only ever in memory. The words go to Groq first, as a dictation's do. The key is the Claude key pasted on the API keys page, or the environment variable `ISLAND_CLAUDE_KEY`; it is never shown or logged. The variable is not `ANTHROPIC_API_KEY`: Claude Code takes that one for itself and would bill it.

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
| WhatsApp | Windows' notification listener. Of a notification only the program it is from, its number and its time are read, and of each new one of WhatsApp's the first and the second text of its generic binding: who wrote, or the group's name, and what was written. No third. Both are shown, held only while a message waits (the last 20 at most), and nowhere logged, saved or sent. The wake-up is a change of Windows' notification state, which is undocumented; should it go, no message is heard of and nothing else breaks. |
| Calls | WhatsApp's program is looked for every 10 s, and only its windows are watched. A window of the ringing window's size that comes up over the others is moved off the screen at once, and a helper (`island.exe --call`) looks in it, through Windows' accessibility interface, for one button that accepts and one that declines; without them within 1.5 s the window goes back. The helper reads the caller's name and presses the button you clicked. After Accept on a voice call it stays: once a second it looks for the hang-up and the microphone button (by their AutomationIds, the same in every language), presses them when the island says so, and the window is kept away. The hang-up button missing for 2 s ends that: with a rating or a "call again" button the call is over and the window is asked to close, else it goes back to its place. It comes back too if the island or the helper dies (if both did, at the island's next start). The island itself never loads that interface. |
| Allow, Deny | The add-on starts `island.exe --ask` from `C:\Program Files\Dynamic Island`, where only an administrator can write; it hands the question to the running island through a named pipe and waits for your click. Both check that the other is that same program. |
| Charger, battery, headphones, microphone, camera | Windows' own messages; nothing is polled. Only that they are in use is looked at, never sound or picture. |
| Next meeting | Google Calendar, with your own sign-in there (in the browser; the island never sees your password). The island signs in as itself, with its own registration at Google: its id is in the source, its client secret is not, it is put in when a release is built, and a program built without it opens the guide on **Connect** instead. It asks Google for one permission, to see the events of calendars you own (`calendar.events.owned.readonly`): it can change nothing. Every 5 minutes it asks `www.googleapis.com` for your main calendar's next 24 hours: start, end, title, place, description, the meeting link and whether you declined. Title and time are shown, nothing of it is written to disk or logged. The sign-in comes back to the island on this PC only (127.0.0.1) and lies sealed for your Windows user in `.dynamic-island\calendar-login.bin`; **Remove** forgets it and tells Google to end it. |
| Weather | Only while its menu row is ticked. Windows is asked for the PC's place (rough, at the start, after sleep, then every 6 hours), which is rounded to one decimal, about 10 km, kept in memory only and written nowhere. `api.open-meteo.com` gets those two numbers and the unit, every 30 minutes, after a failure in 5. An answer older than 2 hours is not shown. The town's name on the card comes from `api.bigdatacloud.net`, which gets the same rounded place once, and again only for another place or after a failure; its terms allow the PC's own current place and nothing else, so no test may ask it. A town that was typed goes before all that: it lies in `settings.txt`, neither Windows nor BigDataCloud is asked, and Open-Meteo gets the town's own middle. The typed letters go to `geocoding-api.open-meteo.com`. |
| Assistant | The words go the dictation's way. The screen of the window in front is copied in memory without the island, made a JPEG and sent with them, and with a list of that window's controls, to Anthropic's Messages API. The list is Windows' accessibility interface's (UI Automation); where Claude means a place that is not in it, the same is asked what lies there. Clicks, typing and keys are Windows' `SendInput`. |
| Big pointer | Raw input only as the sign that the mouse moves, then a look at where the pointer is, 60 times a second at most, until it rests. With the pointer near the island it stays on, which is how the wheel is heard there; while it is, the island's own wheel message is left alone. No mouse hook. The arrow has a click-through window of its own, and the real pointer is hidden meanwhile with Windows' Magnification API, which leaves your pointer settings alone. |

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
- The calendar: built against a stand-in for Google. Not tried: Google's own sign-in and its answers, which needs the island registered at Google, and the page the browser shows at the end on a real screen.
- Calls: nothing of them has been tried with a real call. They were tried against a made-up WhatsApp whose windows lie off every screen. Unproven on the real one: the ringing window's size, that it lies over the others, that its buttons and the caller's name can be read and pressed while it is off the screen, and that it speaks Windows' language or English. Of a voice call that stays in the island also: that the accepted call goes on in the same window, that its buttons carry the names read from WhatsApp's files and stay there while it is off the screen, that muting and hanging up reach the other side, that the logo's click brings the window to the front, and what a long call costs in memory and wakes.
- Dictation: built against a stand-in for Groq. Not tried in those tests: a real microphone and voice, Groq itself, a paste into a real window. Windows lets nothing be pasted into a program that runs as administrator. Known flaw: a WhatsApp message with no words can cover the wave in the main pill for its 5 seconds.
- The assistant: built against a stand-in for Claude, a made-up screen and made-up things on it. Not tried in those tests: Claude itself with a real key, a picture of a real screen, the ring on the visible desktop, a real click, typing or key, an app or address really opened, and what Windows says of the buttons of real programs.
- Who wrote on WhatsApp and the scrolling near the island: tried with made-up notifications and with recorded swipes of a real touchpad, not yet with a real message or a real mouse wheel.
- Discord: the card can show a Discord call, but nothing hears one yet.
- The monitor choice was built with made-up monitors, as only one is connected to this PC. Not tried: the island moving to a real second one, pulling its cable, whether Windows keeps the monitor's name over a restart or another port, and a Store app's film in full screen there.
