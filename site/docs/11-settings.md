# Settings
Wi-Fi, the server, the apps to show, backups, and the light.

![The Settings screen](settings) ![The Apps screen, with a switch for each app](apps)

## The Settings screen

| | |
|---|---|
| Wi-Fi, Network, IP address | Turn Wi-Fi on or off, and see where the reader is connected |
| Server | The address of your [server](/docs/server/), if you have one |
| Apps | Turn off the apps you don't use, weather included. Their data stays |
| Backup | Back up now, or restore. It needs the server |
| Version | The version of Inkcat, and its [updates](/docs/updates/) |
| Storage | What your books, manga and audiobooks take |

## Light and buttons

Touch the sliders in the status bar for the light, its warmth and the [display mode](/docs/display-modes/).

- **Auto warmth** makes the light warmer from 18:00 to 22:00, and back to normal between 6:00 and 7:00.
- **Swap page buttons** exchanges forward and back.

## Settings without a screen

A few settings are only in a file on the reader, `.adds/kobo-os/data/system/settings.json`:

| | |
|---|---|
| `"sleep_after": 300` | Seconds before the reader sleeps on its own. 0 means never |
| `"auto_download": false` | Do not download new manga chapters |
| `"update_check": false` | Do not look for updates |
