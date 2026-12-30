# Privacy

Dynamic Island for Windows is a free program that runs on your own PC. It has no server, no account of its own, no statistics and no advertising. Nobody who works on it receives anything about you.

## Google Calendar

Only if you press **Connect** at Calendar and allow it at Google:

- **What it may read:** the events on Google calendars you own. It asks for no other permission, and it cannot change, add or delete anything.
- **What it does read:** the events of your main calendar for the next 24 hours: when each starts and ends, its title, its place, description and meeting link, and whether you declined it.
- **What for:** to show your next meeting on the island and to open its link when you click the arrow. Nothing else.
- **Where it goes:** from Google straight to your PC, encrypted on the way. It is not passed on to anybody, not sold, not used for advertising and not used to train any AI.
- **What is kept:** the events are only ever in memory and are gone when the island quits. Your sign-in lies in a file on your PC, encrypted for your Windows account. The island never sees your Google password.
- **How to end it:** right-click the island, **API keys**, and click **Remove** at Calendar twice. That deletes the sign-in from your PC and tells Google to end it. You can also end it in your [Google account](https://myaccount.google.com/connections).

The use of information received from Google APIs will adhere to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## The weather

Only if you switch on **Weather** in the right-click menu:

- **What it asks Windows for:** where your PC is, at the start, when it wakes up, and every 6 hours.
- **What leaves your PC:** that place, rounded to about 10 km, every 30 minutes, to the weather service [Open-Meteo](https://open-meteo.com/en/terms). The same rounded place goes to [BigDataCloud](https://www.bigdatacloud.com/docs/article/fair-use-policy-for-free-client-side-reverse-geocoding-api), which answers with the town's name for the card: once when the island starts, and again only if the place has changed or no answer came. Your name, an account or a key goes to neither. As with every request on the internet, both see your internet address. BigDataCloud [says](https://www.bigdatacloud.com/free-api/free-reverse-geocode-to-city-api) it is free because it uses that pair, internet address and place, to improve its own way of telling a place from an internet address, and that it links neither to a person.
- **If you type a town yourself** (a click on the town's name on the card): the letters you type go to Open-Meteo, which looks the town up. From then on Windows is not asked where you are, BigDataCloud is not asked at all, and Open-Meteo gets the middle of that town.
- **What is kept:** a town you typed, in `settings.txt` in `.dynamic-island` in your user folder, until you choose **Use Windows' location**. Nothing else: the place Windows gives, its name and the weather are only ever in memory.
- **How to end it:** click **Weather** again. You can also take the permission back in Windows' **Settings**, **Privacy & security**, **Location**.

## Everything else

Some other features ask a service on the internet, and each does so only once you have switched it on, except for looking up lyrics. The list of what goes where and when is in the README: [What leaves your PC](../README.md#what-leaves-your-pc).

One of them deserves a word here: a question to the **assistant** sends a picture of your whole screen to Anthropic, with whatever is on it at that moment. It happens only when you ask it something.

## Questions

Open an [issue on GitHub](https://github.com/luigilopesz/carmona-dynamic-island/issues). If what the island does with your data changes, this page changes with it, and its history on GitHub shows how.

<sub>28 December 2026</sub>
