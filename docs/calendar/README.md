# Showing your next Google Calendar meeting on the island

The island does not sign in to Google and never sees your password. Instead you put a small program of your own into your Google account (Google calls it an *Apps Script*). It answers one question, "what are my next meetings?", at a long secret web address, and you give that address to the island. You do this once, it takes about five minutes and costs nothing.

## Steps

1. Open <https://script.google.com> and sign in with the Google account whose calendar you want to see. Press **New project**.
2. A page with a little code in a file called `Code.gs` appears. Delete all of it and paste in everything from the file [`Code.gs`](Code.gs) beside this page.
3. On the left press the gear (**Project Settings**) and tick **Show "appsscript.json" manifest file in editor**. Go back to the editor (the `< >` sign on the left), press the file `appsscript.json`, delete all of it and paste in everything from [`appsscript.json`](appsscript.json). This file says that the script may only *read* your calendar.
4. Press the disk sign to save.
5. At the top right press **Deploy**, then **New deployment**. Press the gear beside "Select type" and choose **Web app**. Set **Execute as** to **Me** and **Who has access** to **Anyone**. Press **Deploy**.
6. Press **Authorize access** and choose your account. Google warns **"Google hasn't verified this app"**: the app is the script you have just pasted, and nobody at Google has looked at it. Press **Advanced**, then **Go to ... (unsafe)**, then allow it. It asks only to see your calendar.
7. Copy the **Web app** address. It begins with `https://script.google.com/` and ends with `/exec`.
8. Open Notepad, paste the address and save the file as `calendar-address.txt` in the folder `%USERPROFILE%\.dynamic-island` (type exactly that into the address bar of the save window and press Enter).
9. Right-click the island, choose **Quit**, and start it again.

From ten minutes before a meeting the island now shows it. It asks your script every five minutes.

## Good to know

- **The address is a secret.** "Anyone" means that whoever has the address can read the few meetings the script hands out. Nobody can guess it, but do not send it to anybody. To switch it off: in the script press **Deploy**, **Manage deployments**, **Archive**, and delete `calendar-address.txt`.
- **If you change the script**, the address keeps answering with the old one until you press **Deploy**, **Manage deployments**, the pencil, choose **Version: New version** and press **Deploy**.
- Shown are the meetings of your main calendar in the next 24 hours, without all-day ones and those you declined.
- **Open** on the island joins the meeting if it has a Google Meet link, or if a Zoom or Teams link stands in its place or description; otherwise it opens your calendar.
- A work or school account may not allow "Anyone". Then this cannot be used with that account.
