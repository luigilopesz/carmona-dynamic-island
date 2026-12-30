# Setting it up

Two minutes for the island itself. Everything after that is optional, and you can add it whenever you like.

| | What you get | You need | Time |
|---|---|---|---:|
| [1. The island](#1-the-island) | Your Spotify music, lyrics, timer, headphones, battery, screenshots | Windows 11, the Spotify app | 2 min |
| [2. Claude Code](#2-claude-code) | What your sessions are doing, and Deny and Allow | Claude Code | 2 min |
| [3. WhatsApp](#3-whatsapp) | Messages and calls | the WhatsApp app for Windows | 1 min |
| [4. API keys](#4-api-keys) | How a key gets into the island | | |
| [5. Dictation](#5-dictation) | Hold a key, speak, and the text is typed | a Groq key | 3 min |
| [6. The assistant](#6-the-assistant) | Ask about your screen, or let it click for you | a Groq key and a Claude key | 5 min |
| [7. The "+"](#7-the--that-saves-a-song) | Saves the song that plays | Spotify Premium | 5 min |
| [8. Meetings](#8-meetings) | Your next Google Calendar meeting | a Google account | 1 min |

Also here: [bringing it up to date](#bring-it-up-to-date), [when something does not work](#when-something-does-not-work) and [taking it off again](#take-it-off-again).

The commands are for **PowerShell**: press <kbd>Win</kbd>, type `powershell`, press <kbd>Enter</kbd>.

---

## 1. The island

1. **[Download island.exe](https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/island.exe).**
2. **Put it where it can stay,** as **Start with Windows** remembers the place. The best one is `C:\Program Files\Dynamic Island`: [Deny and Allow](#2-claude-code) for Claude Code work only from there. Open PowerShell **as administrator** (right-click it in the Start menu) and:

   ```powershell
   New-Item -ItemType Directory -Force "C:\Program Files\Dynamic Island"
   Move-Item "$env:USERPROFILE\Downloads\island.exe" "C:\Program Files\Dynamic Island\island.exe" -Force
   Unblock-File "C:\Program Files\Dynamic Island\island.exe"
   ```

   The last line tells Windows that you trust this file. It is not signed, so without that line Windows warns you: **More info**, then **Run anyway**.
3. **Double-click it there.**
4. You see a thin black line in the middle of the top edge. **Play something in the Spotify app** and it becomes the pill with your song. No login, no account.

To make sure first that you have the very file from the page, compare this with the SHA-256 in the [release's notes](https://github.com/luigilopesz/carmona-dynamic-island/releases/latest):

```powershell
Get-FileHash "$env:USERPROFILE\Downloads\island.exe"
```

<details>
<summary><b>Or build it yourself</b> (about ten minutes, most of them a download)</summary>

**First, once: git and Microsoft's C++ build tools.** Skip what you have. The second one is a download of several gigabytes and asks for administrator rights.

```powershell
winget install --id Git.Git -e
```

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100"
```

Rather click? Get the [Visual C++ build tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) and tick **Desktop development with C++**.

**Then get it and build it.** Close PowerShell and open it again first, so that it knows git.

```powershell
git clone https://github.com/luigilopesz/carmona-dynamic-island
cd carmona-dynamic-island
.\build.cmd
```

It takes about a minute, is done at `Finished generating code`, and the program is `build\island.exe`. For Deny and Allow, copy it to `C:\Program Files\Dynamic Island` as administrator.

</details>

**Make it yours:** right-click the island for its size, the monitor, a timer and **Start with Windows**.

**The weather:** right-click the island, **Weather**. If Windows asks whether the island may use your location, say yes: that is how it knows which weather is yours. Only the rough place, to about 10 km, goes to the weather service [Open-Meteo](https://open-meteo.com/) and to [BigDataCloud](https://www.bigdatacloud.com/), which knows the town's name, without your name or an account. With nothing else running, the island then shows it beside the time, and the card says which town it is for. That can be the next town, because the place is rounded. **Wrong town?** Windows finds a PC by the Wi-Fi around it and can be far off. Click the town's name on the card, type yours and press <kbd>Enter</kbd>.

> Only curious? `island.exe --demo` plays made-up songs and Claude sessions, without Spotify. Quit the other one first: there is only ever one island.

---

## 2. Claude Code

**See what your sessions do.** [Download claude-addon.zip](https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/claude-addon.zip), then:

```powershell
Expand-Archive "$env:USERPROFILE\Downloads\claude-addon.zip" "$env:USERPROFILE\.claude\skills\dynamic-island" -Force
```

(If you built the island yourself, copy the project's folder `claude-addon` there instead.)

Start a **new** Claude Code session, in the terminal or in the desktop app. The island shows when it works, needs you or is done. The add-on is a few hooks that write each session's state into a file on your PC; what Claude does stays the same.

**Deny and Allow on the island** need nothing more, if the island runs from `C:\Program Files\Dynamic Island` as in [step 1](#1-the-island). Only an administrator can write to that folder, so no other program can swap the island for its own. It is no shield against a harmful program that already runs with your rights.

---

## 3. WhatsApp

Nothing to install. The island hears of a message through Windows' notifications, so two things have to be on:

1. WhatsApp's own: in the WhatsApp app, **Settings**, **Notifications**.
2. Windows': **Settings**, **Privacy & security**, **Notifications**: notification access, and below it **Let apps access your notifications**.

The island shows who wrote and what, up to three messages of the same person or group, as far as WhatsApp puts it into its notification. If you would rather not have your messages on the screen, turn off the message preview in WhatsApp's notification settings, if your version has it: the island shows no more than the notification says.

---

## 4. API keys

The dictation, the assistant and the "+" use services that want to know who is asking. Each one gives you a key, and all of them go in the same way, with no typing and no hidden files:

<div align="center">
<img src="readme/keys.png" width="440" alt="The API keys page of the island's menu: Groq and Claude work, Spotify is connected, and Calendar has its Connect button">
</div>

1. **Right-click the island, API keys.**
2. **Get** opens the page where you make the key. Copy it there.
3. Right-click the island, **API keys** again, and press **Paste**.

A Groq or Claude key is tried at once, and again when you open this page after a start, which costs nothing: **Works** means just that.

| It says | It means |
|---|---|
| Works | tried since the island started, and accepted |
| Saved | it is there, but the service did not answer: is there a connection? |
| Copy the key first | what you copied last is not such a key |
| Not accepted | the service does not know it: copy it again, or make a new one |
| Needs one workspace | [see the assistant](#6-the-assistant), step 3 |

**Remove**, clicked twice, takes a key out again, and signs you out at Spotify and Google.

A key can also come from an environment variable of Windows (`GROQ_API_KEY`, `ISLAND_CLAUDE_KEY`). It shows here like any other. **Remove** then tells the island not to use it and leaves the variable alone.

**Spotify** is there for the "+" alone. The song, its cover, the wave, the lyrics and the buttons need no key and no sign-in: [how the "+" works](#7-the--that-saves-a-song).

**Where they are:** the Groq and the Claude key lie in Windows' own Credential Manager, encrypted for your account. The Client ID of Spotify is a file in `%USERPROFILE%\.dynamic-island`; so are your sign-ins at Spotify and Google, encrypted for your Windows account. The island never shows a key, writes it into no log, and sends it to nobody but the service it belongs to. Treat them like passwords anyway.

---

## 5. Dictation

1. **Make a key** at [console.groq.com/keys](https://console.groq.com/keys). Groq turns your voice into text.
2. **Paste it:** right-click the island, **API keys**, **Groq**.
3. **Choose the key to hold:** right-click, **Dictation key**, and press it, for example the right <kbd>Alt</kbd>. It is off until you do; <kbd>Delete</kbd> there turns it off again.

**Try it:** click into any text field, hold the key, speak, let go. The text lands where the cursor is. Tap the key twice to keep your hands free, press it again to finish; <kbd>Esc</kbd> cancels.

What you say goes to Groq, only while you dictate.

---

## 6. The assistant

It hears you the way the dictation does, so do steps 1 and 2 of [the dictation](#5-dictation) first. Then:

1. **Open** [platform.claude.com/keys/api-keys](https://platform.claude.com/keys/api-keys), sign in or make an account, and click **Create key**. If it offers other ways to connect, choose **Somewhere else**.
2. **Linked account:** yourself.
3. **Scope: one workspace,** for example **Default**. Not *Organization*: such a key does not work here.
4. **Copy it, and paste it:** right-click the island, **API keys**, **Claude**. The Console shows a key only once.
5. **Choose the key to hold:** right-click, **Assistant key**, and press it. It has to be another one than the dictation's.

**It needs credit.** Requests are paid from your account at the Claude Console, not from the messages of a Claude plan. You can buy some there; Max, Ultra and Team plans include monthly API credit that you claim on claude.ai. Each look at your screen costs, by our estimate:

| The task | goes to | about |
|---|---|---:|
| "Open Spotify" | nobody: the island does it alone | nothing |
| one plain thing | Claude Haiku | 0.1 cent |
| several steps, or something to look for | Claude Sonnet | 2 cents |
| something to think about | Claude Opus | 4 cents |

It chooses by itself. A longer task takes several looks, at most 20.

**Try it:** open any program, hold the key and ask "how do I attach a file here?" or "open my downloads folder".

**What it may do.** Asked to, it clicks, types and opens things on its own. It stops for your **OK** before it sends, posts or deletes something. Paying, passwords, signing in, installing and giving permissions stay yours. It knows these by their names, so read the question before you say OK. <kbd>Esc</kbd> or the round Stop in its pill ends it at once.

**What it sends.** Each look sends Anthropic a picture of that whole screen and a list of the buttons and text fields in the window in front, and Anthropic keeps them for 30 days. Close what you do not want in the picture. With a password manager in front it does not look at all.

---

## 7. The "+" that saves a song

Spotify lets a program save songs only if it is registered, so you register one of your own. You need Spotify Premium.

1. Open the [Spotify dashboard](https://developer.spotify.com/dashboard), log in and click **Create app**.
2. **App name:** anything that does not begin with "Spot", for example `Liked button`. **Description:** anything.
3. **Redirect URI:** exactly this, then **Add**:
   ```
   http://127.0.0.1:8912/callback
   ```
4. If it asks which API: **Web API**. Tick the terms and **Save**.
5. Copy the **Client ID**. Not the client secret: the island never needs it.
6. Right-click the island, **API keys**, and press **Paste** at Spotify. Your browser opens and asks once whether your app may see and change your library: **Agree**. The row then says **Connected**, and the "+" is in the player.

About every six months Spotify asks again: the row says "Connect again". Press **Connect** and agree. **Remove** signs you out and keeps the Client ID; to be rid of the "+" altogether, delete `%USERPROFILE%\.dynamic-island\spotify-client-id.txt` and start the island again.

---

## 8. Meetings

1. Right-click the island, **API keys**, and press **Connect** at Calendar.
2. Your browser opens Google's own sign-in. Choose the account whose calendar you want to see.
3. Google says that it **hasn't verified this app**: this is a small free program, and Google has not looked at it yet. Press **Advanced**, then **Go to Dynamic Island for Windows (unsafe)**.
4. Press **Continue** or **Allow**. The island says "Calendar connected".

From ten minutes before a meeting the island now shows it. The arrow on its card joins a Google Meet, Zoom or Teams call, or else opens your calendar.

- **What it may see:** the events of calendars you own, and nothing else in your account. It can change nothing. It asks Google itself, for the next 24 hours of your main calendar, and shows no all-day events and none you declined.
- **Your password** goes to Google only; the island never sees it.
- **To end it:** **Remove** at Calendar, clicked twice. That also takes the island off the list in your [Google account](https://myaccount.google.com/connections).
- A work or school account may not allow it. That is for whoever looks after the account to decide.
- **Built the island yourself?** Google wants a key with every sign-in, and only the ready-made `island.exe` carries it: in yours, **Connect** opens this page. Use the ready-made one, or register your own desktop app at Google and put its ID into `src/meetings.cpp` and its secret into `src/google_secret.h`:

  ```cpp
  inline constexpr const char* kGoogleSecret = "your secret";
  ```

[What the island does with your calendar](privacy.md), in plain words.

---

## Bring it up to date

**Right-click the island, Check for updates.** That is all: if there is a newer version, the island fetches it from this page's releases, checks that the file arrived whole, takes its own place and starts again. Your keys and settings stay.

- In `C:\Program Files` Windows asks once whether the island may change something there: **Yes**.
- It never looks by itself, only when you click.
- The version before stays beside it as `island-old.exe`. Something wrong with the new one? Quit the island and start that one.

If you build it yourself: quit the island, `git pull`, then `.\build.cmd`.

## When something does not work

| You see | Do this |
|---|---|
| "The update failed" | Nothing was changed. Try again later, or download the [newest island.exe](https://github.com/luigilopesz/carmona-dynamic-island/releases/latest/download/island.exe) as in [step 1](#1-the-island) |
| "Windows protected your PC" | **More info**, **Run anyway**: the file is not signed |
| Windows blocks it and offers no "Run anyway" | Smart App Control is on. It lets no unsigned program through |
| `Visual C++ build tools not found` | Install the build tools with **Desktop development with C++**, as in [step 1](#1-the-island) |
| `cannot open file 'build\island.exe'` while building | The island is still running: right-click, **Quit** |
| Only the thin line | It was scrolled away: move the mouse to the line and scroll down. In full screen it stays a line on purpose |
| It does not show the song that plays | The island hears the Spotify **app**, not the web player |
| The weather is for the wrong town | Click the town's name on the card, type yours, <kbd>Enter</kbd> |
| No weather | Windows' **Settings**, **Privacy & security**, **Location**: switch it on, for desktop apps too. Then right-click the island, **Weather** |
| A song without lyrics | [LRCLIB](https://lrclib.net) has no timed lyrics for it. The wave stays |
| Claude works and the island says nothing | The add-on counts from the next **new** session on. Is `%USERPROFILE%\.claude\skills\dynamic-island` there? |
| No Deny and Allow | The island has to run from `C:\Program Files\Dynamic Island`; and a command too long for the card is only shown, with no Allow |
| "No Groq key yet", "No Claude key yet" | [Paste it](#4-api-keys) |
| "Groq key not accepted", "Claude key not accepted" | It was deleted, has run out, or a piece is missing: make a new one |
| "Groq limit reached", "Claude limit reached" | Too much in a short time. Wait a little |
| "No API credit left" | [The assistant needs credit](#6-the-assistant) at the Claude Console |
| "Microphone is blocked" | Windows' **Settings**, **Privacy & security**, **Microphone**: let desktop apps use it |
| Spotify says "Not connected" | The sign-in was cancelled, or Spotify does not accept it. Press **Connect**. If it stays that way, look at your app in the [Spotify dashboard](https://developer.spotify.com/dashboard): is the redirect address exactly as in [step 3](#7-the--that-saves-a-song), and do you have Premium? A new Client ID goes in with **Paste** |
| Calendar says "Connect again" | Google has ended the sign-in, for example because you took the island off your account's list. Press **Connect** |
| The assistant says "This one is yours to click" | It thinks the button pays, signs in, installs or permits something. Click it yourself |
| The island is in the way | Scroll up on it, or hold <kbd>Ctrl</kbd> to click through it |

## Take it off again

1. Right-click the island: switch **Start with Windows** off, take out your keys and the calendar under **API keys**, then **Quit**.
2. Delete `C:\Program Files\Dynamic Island` (or where you put it) and, if you added it, `%USERPROFILE%\.claude\skills\dynamic-island`.
3. Delete `%USERPROFILE%\.dynamic-island`: your settings, saved lyrics and what your Claude sessions were doing.

Nothing else is left behind.
