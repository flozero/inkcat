# How it works

An interface for the Kobo Libra Colour, in C, straight on `/dev/fb0` and `/dev/input/event1`.
A home screen (`apps/home`) starts the other apps; an app returns to it when it quits. New to the code? Start with
[architecture.md](architecture.md).

## Run

```sh
./run.sh apps/home        # the home screen in the emulator (the kobo-emulator repo, cloned in ../kobo-emulator)
./run.sh apps/mangas      # a single app
./run.sh apps/snake.c     # a snake that moves on its own
tools/kobo run            # on the reader: builds everything, copies it, restarts home (stops Nickel if it is running)
tools/kobo run apps/mangas           # a single app on the reader
tools/kobo stop           # stops the app started by run: home comes back
```

In the emulator, each save rebuilds and restarts the app; the window stays open.

Driving the reader (over ssh) or the emulator (`--emu`): tap, swipe, press, capture the screen.

```sh
tools/kobo --emu screenshot            # build/ecran.png
tools/kobo --emu swipe 600 1300 600 500
tools/kobo --emu press power           # the power button (End on the keyboard): sleep
tools/kobo copy FOLDER                 # copies a folder
tools/kobo log                         # what the app wrote
```

## Boot

The reader starts on Inkcat, without Nickel. Kobo's `rcS` (`/etc/init.d/rcS`) is changed in three places
(`tools/boot/patch-rcs.sh`; the original: `/etc/init.d/rcS.orig` on the reader):
`boot.sh` instead of Nickel, no Kobo animation, no Kobo update (`Kobo.tgz`, `KoboRoot.tgz`).
`boot.sh` picks the version to start (see "Updates") and runs `start.sh`: Wi-Fi first (for ssh), the time over NTP, then home in a loop;
if it crashes 3 times in a row: an error screen and a new try every 30 s. Log: `boot.log`.
Measured: home is there ~9 s after the system starts, the network ~8 s, ssh ~21 s after `reboot`.

```sh
tools/kobo install-boot   # start on Inkcat (safe to run again)
tools/kobo nickel         # restart on Nickel (use-nickel flag)
tools/kobo os             # back to Inkcat
tools/kobo uninstall-boot # put the original rcS back (tools/kobo nickel first: otherwise the factory reset screen may come up)
tools/kobo log boot       # the startup log
```

| Flag in `.adds/kobo-os/` | Effect |
|---|---|
| `use-nickel` | Nickel starts, as before |
| `allow-kobo-update` | Kobo's updates are installed at startup |
| `boot-trial` | to try a new `start.sh`: no network after 3 min, and the next startup is on Nickel (once) |

There is no way back to Nickel without a network: only over ssh. With neither Wi-Fi nor ssh, the only way out is Kobo's
factory reset (it erases everything). A Kobo firmware update rewrites `rcS`: Nickel comes back, run
`tools/kobo install-boot` again (it keeps the new rcS as the original, and warns if it is not the one already tested).

## Updates

The reader updates itself through the server, without ssh. `bin/update`, started by home once an hour when
Wi-Fi is there, downloads what has changed; an "Update available" line appears at the bottom of the home screen: what changes,
Install or Later. Settings → Version: check now, install, go back to the previous version.

```sh
tools/release publish "Books open faster; New game: Sea Duel"   # publish main as a beta, from this computer (points separated by ;)
tools/release promote       # the beta becomes the stable version: the same files
tools/boot/test-update.sh   # installing and going back, with a cut at each step (also run before publishing)
```

| Part | Role |
|---|---|
| `tools/release` | builds, compresses, signs (ECDSA P-256) and publishes; by hand only, never on a push |
| `server/releases/` | the published files, a separate Worker: deploying the server does not erase them |
| `apps/update/`, `lib/update.h` | checks the signature, downloads to `update/next/`, refuses an older version |
| `tools/boot/boot.sh`, `recovery/` | the safety net: puts the version in place at startup, menu, going back; never changed by an update |
| `tools/contents` | the folders and scripts of a version: add any new folder here (push and release read it) |

Installing restarts the reader: `boot.sh` swaps the folders before anything runs. The new version is on trial
until home has stayed up for a minute; if it crashes 3 times, or never stays up in 3 startups, the menu says so and the
previous version comes back; the bad one is not offered again. The previous version always stays whole in
`update/previous/`. With two versions, a menu at startup offers one or the other (5 s, otherwise the current one).
`data/` is never touched: a version must therefore be able to read data written by the next one (add fields,
do not change the meaning of old ones). The log: `update/log`.

`tools/kobo push` installs a "dev" version, which nothing replaces on its own (Settings → Version → Check now, then
Install, to return to published versions), and erases the previous version. To turn off automatic checks:
Settings → Automatic (`"update_check": false` in `data/system/settings.json`).

Two channels: `release` (stable) and `beta`. A reader follows stable; Settings → Version → Beta versions makes it follow
beta (`"update_beta": true`). Back on stable, it keeps its version until a newer stable one. Both lists and
their files are in `server/releases/public/`, on the computer that publishes (outside the repo): to publish from another computer,
copy it there first, `tools/release` refuses otherwise. The site offers the last two stable versions, then the beta. The landing page and the
docs only mention something new once it is stable.

To do once:

1. `tools/release key`, commit `apps/update/key.h`, keep a copy of the private key (if lost: no more updates without ssh),
   then `gh secret set UPDATE_PRIVATE_KEY < ~/.config/kobo-os/update-key.pem`.
2. Push to main (the server deploys and creates `kobo-releases`), then publish a first version (`publish … --first`).
3. On each reader, over ssh: `tools/kobo install-boot` (`KOBO_HOST` chooses which one), restart, then Settings →
   Version → Check now and Install: it moves from a dev version to a published one.

Specific to each reader: the Wi-Fi network, the server address with its password (Settings → Server), the city for the
weather, the ssh key.

## Build

```sh
make                      # all the apps: build/bin/<name>
make kobo                 # for the reader: build/kobo/bin/<name>
make APP=apps/snake.c     # just one: build/app
```

An app = one file `apps/<name>.c` or one folder `apps/<name>/`. mbedTLS is built once (`build/libmbedtls.a`).

## The folders

On the reader, everything is in `/mnt/onboard/.adds/kobo-os/`: `bin/<app>`, `fonts/`, `certs/`, `data/<app>/`.
On the computer, `build/` has the same layout (`fonts` and `certs` are links). `lib/paths.h` finds these folders from the executable.

The status bar, at the top of every screen of every app, home included: the time on the left
(tap it: the date, "Calendar" and "Timer"; next to it, the minutes left on a running timer), the control centre (brightness, warmth, display: see below, Swap page buttons), Wi-Fi (the current network, then a page with all the networks, through
`wpa_cli`), refresh the screen (a flash) and the battery. The app's title bar is below it. In the readers
(manga, books) and on a notebook page, it only appears with the menu. The home screen: the weather at the top, then a row of icons, as on a phone: Reading (a screen with
`bin/mangas`, `bin/livres`, `bin/audiobooks` and `bin/words`), Drawing (`bin/notes`), `bin/files`, Games (`bin/games`), Timer (`bin/timer`), Settings: a missing app has "soon" under its name.
Settings → Apps (`apps/home/switches.c`) turns off the ones you do not want, weather included (`"hide_games": true` in
`data/system/settings.json`): no more tile, "Continue reading" or background checks; their data stays.

Below (`apps/home/resume.c`):
- the next calendar event, within a week;
- "Continue reading": the last thing read, manga or book (`data/<app>/recent.json`, `lib/recent.h`). Tapping it reopens
  the reader at the same place (`mangas --continue`, `livres --continue`); "Home" in its menu returns to the home screen.
- at most three series with new chapters, the most recently read first; tapping one opens its page
  (`mangas --series SOURCE ID`). New: arrived since the series was last opened (`seen` in `library.json`), read or not.
  Home looks for them in the background once a day (and at startup) if Wi-Fi is there: `mangas --check` asks the
  MesMangas server for the totals, writes `data/mangas/news.json` (never `library.json`: the app may be open), and downloads
  these new chapters to the reader (not the ones already read; at most 20 per series and per check; 500 MB always
  stay free). `data/mangas/auto.json`: how many chapters have already come through here; a deleted chapter does not come back.
  Settings → Automatic (`"auto_download": false`): no automatic downloads.

Reading (`apps/home/stats_panel.c`) also shows reading time: today, the last 7 days (one bar per
day), the days in a row, the manga chapters finished. Counted from one page turn to the next (`lib/stats.h`); more than
5 minutes on the same page: the reader had been put down, that time does not count. An audiobook counts while it plays.

| Folder | Contents |
|---|---|
| `apps/` | the programs: `home` (the home screen), `bootscreen` (the startup screen), `bootmenu` (which version to start), `usbscreen` (the data mode screen, with "Disconnect"), `update` (updates), `backup` (the backup, in the background: see below), `mangas` (manga library and reader), `livres` (books: EPUB, PDF…), `audiobooks` (audiobooks, over Bluetooth), `words` (the word list), `notes` (Drawing: with a finger or the pen), `meteo` (the weather), `files` (files and WebDAV drives), `calendar` (the calendar, opened from the time), `timer` (the timer and the stopwatch), `games` (games for two), `snake` |
| `lib/` | what everything shares (see below) |
| `fonts/` | Noto Sans, regular and bold |
| `images/` | `sleep-cat.png`: the cat on the sleep screen, one pixel per dot |
| `dict/` | `en-fr.txt`: the English-French dictionary for books (5.7 MB), and its licences |
| `certs/` | the root certificates for HTTPS (`ca-certificates.crt`, copied from the computer) |
| `tools/` | `kobo`: drives the reader or the emulator; `boot/`: startup (`boot.sh`, `start.sh`, the rcS); `release`: publishes a version; `kobo-ctl.c`: its helper on the reader; `net-test.c`: tries an address; `dictionary.py`: makes `dict/en-fr.txt` |
| `third_party/` | stb_image, stb_truetype, mbedTLS 3.6.8 (Apache 2.0), cJSON 1.7.19 (MIT), miniz 3.0.2 (MIT, for .cbz files), libwebp 1.5.0 (BSD, its decoder only: `src/dec`, `src/dsp`, `src/utils`, for WebP images), MuPDF 1.28.7 (AGPL 3, for books; its licence: `third_party/mupdf/COPYING`), each with its licence |

## The library (`lib/`)

| File | Role |
|---|---|
| `ui.h` (`ui.c`, `ui_keyboard.c`, `ui_input.c`) | the common look: title bar (with the filters icon), filters menu, pages (Previous, "2 / 5", Next), buttons, list rows, "Continue reading", slider, switch, QWERTY keyboard, number pad, message, yes/no question, drawing (lines, circles, arcs, polygons), gestures (tap, long press, swipe), DU or clean (flash) display |
| `ui_press.h` | the response under the finger: whatever can be tapped turns black as soon as it is pressed (a cover: a thick frame). The elements of `ui.h` register themselves when drawn; for an element drawn by hand: `ui_pressable(area, radius)` after drawing it |
| `display.h`, `waveform.h` | the display of every screen (see below): image preparation and colour (`display_prepare.c`), our transitions loaded into the driver, the charge of each dot |
| `status_bar.h`, `panels.h`, `wifi.h`, `status.h` | the status bar (drawn by `ui_title_bar`, its taps taken in `ui_wait`), the control centre and the Wi-Fi window, the networks (`wpa_cli`), the time, the battery, the light |
| `net.h` | GET over HTTP or HTTPS, to memory or to a file (with progress: `net_set_progress`), redirects, timeout, one extra header; `net_request`: another method (PROPFIND…), headers, a body; JSON with `cJSON.h` |
| `paths.h`, `settings.h`, `json_file.h` | the folders `bin/`, `fonts/`, `certs/`, `data/<app>/`; the shared settings (`data/system/settings.json`); reading and writing a JSON file |
| `recent.h` | the last thing read in each app, for the home screen |
| `stats.h`, `words.h` | reading time, day by day; the word list |
| `draw.h` | draws an image or a cover in a rectangle |
| `forecast.h`, `weather.h`, `weather_icons.h` | the weather from Open-Meteo (the city, the saved forecast), the unit, the background update, its icons |
| `backup.h`, `backup_files.h` | the backup on the server: send, list, restore; what is kept, the archive |
| `pen_ink.h` | immediate ink with the pen (A2, piece by piece): Drawing, books, Doodle Duo |
| `countdown.h`, `stopwatch.h` | the timer (its state, "Time's up" in `ui_wait`, for every app) and the stopwatch |
| `sleep.h`, `power.h` | sleep (in `ui_wait`, for every app); the reader asleep: light, Wi-Fi, suspend, RTC alarm |
| `reader_menu.h` | the menu of the readers (manga, books) |
| `screen`, `text`, `touch`, `buttons`, `input`, `image`, `timing`, `cpu` | the screen, text, the finger, the buttons, waiting, images (JPEG, PNG, WebP, PGM), time, processor speed |

On the reader (Wi-Fi, measured): first HTTPS request ~230 ms (including reading the certificates), the next ones ~160 ms, HTTP ~75 ms.

## Sleep (lib/sleep, lib/power)

The power button, or 5 minutes without touching the screen or a button: the sleep screen (the time in large, the date,
the weather, the cat, then the next event if it is today or tomorrow, the running timer and stopwatch), with the time updated every minute. Any button wakes it: the same screen comes back, with a flash (without it, a trace of the cat and the time stays).
During sleep: light off, Wi-Fi off (`tools/boot/wifi.sh down`, back in the background on waking), the reader
suspended (`mem`, like KOReader: `state-extended`, 3 s, sync; at 2 s, the screen driver refused), woken every minute by the RTC alarm for
the time, and when a timer or a reminder rings (`lib/alarm.h`). Plugged in: no suspend (the MediaTek kernel can hang there), just the screen and the light off. If the
kernel refuses: a new try the next minute; five times in a row, it stays awake and the previous screen comes back. No automatic sleep during an ssh session.
Each step goes to the app's log (`sleep: …`, with the time).

Instead of the cat, an image from the `Sleep` folder of the storage (`lib/sleep_image.h`, `"sleep_image"`), on the whole screen with a white box
for the time: Settings → Sleep chooses it, the "From phone" page sends one (cropped to 1264 × 1680 in the browser).

| Setting | Effect |
|---|---|
| Settings → Sleep (`"sleep_after": 300` in `data/system/settings.json`) | the delay, in seconds (0: never) |
| `SLEEP_AFTER=20` | the same, for testing |
| `SLEEP_TICK_MS=5000` | in the emulator: a "minute" of 5 s |
| `POWER_FAKE=1`, or the `no-suspend` flag in `.adds/kobo-os/` | on the reader: sleep without suspend and without turning Wi-Fi off |

## SSH

Kobo's own (`/etc/init.d/ssh`), open if `.kobo/ssh-enabled` is there. `ssh.sh` (`tools/boot`) opens it, closes it and sets
the password, always before opening. Settings → SSH uses it. The installer writes the password to
`.kobo/ssh-password`; `start.sh` sets it, then deletes the file at startup.

## Unplugged during a copy

A computer holds what it has to write for up to 45 s: if the Kobo leaves before that, files are left empty or cut. So:
- the last line of `boot.sh` says it is whole: without it, rcS starts Kobo's interface (`patch-rcs.sh`), and the
  installers redo everything; `start.sh` puts back the copy kept in `/tmp` at startup;
- `sums` (`tools/release package`) lists the files of a version: a copy that was cut is dropped (`start.sh`, `install.sh`);
- "Disconnect" waits for 45 s without a write from the computer, and the web page waits 50 s before saying to eject.

## Time

Settings → Date and time (`lib/clock.c`). The time zone is in our settings (`"timezone"`), not in `/etc/localtime`: a
Kobo factory reset erases that one, and nothing in the system has to change. `ui_open` puts it in `TZ`, for the app and the ones
it starts. The city is looked up with Open-Meteo, as for the weather; the time zone files are Kobo's.
`clock.sh` sets the time over NTP: at startup, then every minute until Wi-Fi has come up. A time is always displayed
with `clock_text` (16:47 or 4:47 PM); in files, it stays in 24 h.

## Language (lib/lang, lib/french.c)

Settings → Language: English or French (`"language"` in `data/system/settings.json`). A text is written in English, in
`tr("…")`; its translation is a line of `lib/french.c`. `tools/check-french` reports what is missing, what is no longer used, and the
`%…` that differ; a version cannot be built without passing it. In French, the keyboard is AZERTY.

## Sizes (lib/ui.h)

A single scale (300 dots per inch: 1 mm ≈ 11.8 pixels), the same in every app:

| Measure | Pixels | mm |
|---|---|---|
| edge margin (`UI_MARGIN`): the time, the back arrow, the lists and the battery line up on it | 64 | 5.4 |
| gap between two elements (`UI_GAP`) | 32 | 2.7 |
| inside of a window or a menu (`UI_PAD`) | 48 | 4 |
| smallest touch area (`UI_TOUCH`), buttons, status bar, single-line row | 104 | 8.8 |
| bar icon (`UI_ICON`): back, filters, status bar, tools | 48 | 4 |
| stroke of icons and borders (`UI_STROKE`); thin separators (`UI_HAIRLINE`) | 4; 2 | 0.34; 0.17 |
| title bar; two-line list row | 112; 136 | 9.5; 11.5 |
| text: title, normal, small | 48, 40, 32 | 4, 3.4, 2.7 |
| rounding (`UI_RADIUS`) | 20 | 1.7 |

## Display (lib/display, lib/ui)

There is one way to display, for every screen (menus, manga, books, files, home…): the screen's 16 greys, with no
dithering and no flash. The control centre only keeps colour (`data/system/settings.json`). The old Fast mode (dithered black and
white, DU) went away in December 2026: the ink of its pages did not move for less time (~130 to 150 ms for both,
measured).

The driver picks a dot's sequence from its previous state; we write a code there instead
(`/dev/regal_wb`, `screen_write_states`), and our sequences take the place of GCC16. We track each
dot (`struct track`, lib/display.c): the shade it is really at and a memory of its pushes, updated on
each page by a model learned with a camera (`tools/ink/track.py`). The code sent is the push itself
(-12 to 12 frames, at most 12 per page): straight to the colour, without going through black or white, from where the dot
is, not from the grey that was asked for. Its neighbours matter: a dot being darkened next to still whites is held back (up to
1.4 levels off in colour); this is compensated in advance. Filmed, the same page after different pages: 0.34 levels
of difference (0.41 with fixed pushes per pair of greys, 0.31 going through the extremes, which flickers, 0.27 with a full refresh on
each page). A black that stays gets one black frame per page (it fades on its own), a white that stays next to a dot that
changes, two white ones. The charge is given back at a chapter change (to_edge), and already on the end screen, while it is being read
(`display_repay`: the dots already white or black, invisible): the next chapter no longer waits; while reading, never
a refresh. The model was learned at 29 °C. The ink moves about
4% faster per degree: the strength of each push is recomputed to the degree (`waveform_speed`, from the DU frames of
each zone), and with it the share of dots that take one more frame. Outside 27 to 33 °C, the sequences are also
stretched or shortened like DU, in whole frames spread evenly. With the same pushes from 27 to 33 °C, a dot leaving
black ended up too light in a grey when warm (filmed around 30 °C; the other temperatures are computed, not filmed). Rest
matters just as much: after 2 s on a page, the ink moves less, what leaves black ends up too dark in a grey, what leaves
white too light, and the previous speech bubble can be read in the page. Each push aims further to match (`rest_miss`, per previous grey and
wanted grey). A page prepared in advance therefore has two sets of pushes, for a page turned quickly and for a page that stayed
up: the choice is made on the press. The waveform is written straight into the
driver's memory (`/dev/regal_waveform`), without its "reload" command, which leaked memory.

A page in the reader has two passes (`display_show_page`): the image right away, then, 200 ms later, a second one that only touches
the dots still far from their shade. The first takes the charge into account: a dot charged towards white is pushed harder
towards black, less hard towards white (only beyond 60: otherwise the old image stays in the whites). The second corrects a
white from 0.3 levels, the others from 1.2; it gives the charge back in the dots that have just reached black and in the middle of whites, where
nothing shows (in the middle of blacks that stay, it redrew the old pages). Filmed at 60 frames per second: no flash; on a black page, the trace of the previous page
goes from 1.98 to 1.59. After 115 pages in a row, the average charge settles around +34, and 0.5% of the dots go beyond 65; the flash
of the next chapter gives it back. The base is the same in grey and in colour; only the push towards black changes
(`display_set_colours`): longer in colour, trace in large blacks 3.2 → 2.7. Tried without gain: pushing all the
blacks harder, cleaning one dot in eight on each page.

The charge also shows in the colours: a dot pushed too much towards black lands too light, and pages shown long before can be read in the
picture. Each push towards greys 3 to 11 aims off by what the charge adds (`charge_tint`). Filmed on 80 screens, the correction on or off at
random: 1.0 levels for 100 frames of charge without it, 0.2 with it. Not in greys 1 and 2, where the charge then grew without end.

A screen that replaces another (a quarter of the screen or more, few greys before and after) uses GLR16
(REAGL, no flash): measured with a camera on six moves around the home screen, the trace of the previous screen goes from
0.05–0.16 levels to 0.04–0.08 (noise 0.04). With many greys (a page, an image), GLR16 would take them
through dark (flash 34–45 on a colour page): our sequences, then. At startup, the drain: everything to black, where the dots charged
towards white take their extra black runs (invisible), then, if some are charged towards black,
everything to white, where they take their white runs; then the image, twice (display_boot; 1.2 to ~4 s; on the
first try, the average charge from +4.2 to -3.9; the trace of the previous screen, 0.06 levels, as with a
flash). When going to sleep (display_rest), when nobody is looking any more, the same drain if more than one dot in 20 is
beyond four runs, or if the average charge exceeds half a run; otherwise a flash. A button or a finger
stops it between two rounds. On waking, two flashes. Elsewhere (opening an app, returning to home, a new
chapter, closing the reader), a plain GC16 flash: after 90 pages, the camera no longer sees anything of the charge (less than
0.2 levels for 100 frames). REFRESH_FLASH at 0: no flash.
Colour: Auto (each image, depending on its
share of coloured pixels), Black & white (always grey, 300 dpi), Colour (always). The pen in Drawing keeps
its A2. An image (page, cover) is prepared once (`display_prepare`); text and
frames are pure black and white.

| Call | When |
|---|---|
| `ui_show(area)` | a screen that opens, the next page of a list, a window that closes; a large area with few greys, GLR16 |
| `ui_show_fast(area)` | a response under the finger (slider, keyboard keys), in DU; the area is shown again with `ui_show` at the end of the gesture. Buttons and rows do it on their own (`ui_pressable`) |
| `ui_show_open()` | opening an app, any return to home, the screen that comes back from another app (Files), closing the reader: GC16 with a flash, on purpose |
| `ui_show_clean()` | the whole screen, clean, no flash: like `ui_show` on the whole screen |
| refresh (status bar) | GC16 with a flash, on purpose: it erases every trace |

## Backup (lib/backup)

Once a day, with Wi-Fi and if something has changed, home starts `bin/backup` in the background: it sends the
data to the Manga app's server (`server/`, the same address and the same password), which keeps the last 7 of
each reader. Settings → Backup: the date of the last one, the reader's name, "Back up now", "Restore…" (the
backups of all the readers).

| | |
|---|---|
| Kept | the libraries and progress (manga, books, audio), reading time, the word list, annotations, notebooks, settings, the weather city, game settings (the list: `lib/backup_files.c`) |
| Not kept | the books and manga themselves, caches, covers, downloads, the screen charge, the drives in Files (they have passwords), the server address |
| The archive | a zip, 50 MB at most; the same data gives the same zip: its SHA-256 tells whether something has changed |
| `data/system/backup.json` | the reader's identifier, random: do not copy it to another one |

Restoring a backup: everything is first written to `data/restore/`, then put in place by renaming; if it is cut
halfway, home finishes at the next startup. The previous data stays in `data/before-restore/<date>/`. The server
address stays the reader's own: on a new reader, set it first in Manga, copy the books, then
restore the backup (Books forgets the progress of a book it cannot find).
Log: `/tmp/kobo-os-backup.log`.

## Manga

Like Tachimanga: a library (a grid of covers, "Continue"), sources, a page per series, a reader that is
vertical (webtoon) or horizontal (one page per screen). Only the page buttons turn pages (in every
app); the screen is for the rest. In the reader, a long press opens the menu (with the status bar at the top): the
rendering, the zoom strength, the previous or next chapter, "Series" (the series page; Back goes up from there). A double
tap zooms around the finger (50% by default), taken from the original images so speech bubbles can be read; a swipe
moves the view, another double tap zooms out. The fit, kept per series: Fit page (the whole page; in vertical, narrow
images keep their size) or Fill width (the full width; in horizontal, the buttons go through the page
screen by screen before moving to the next). The menu is in `lib/reader_menu.h`, for the other readers.
After the last page (or the bottom of the strip), an end screen: "End of Chapter 12", the next one, and what the
buttons do (forward: the next chapter; back: return to the last page), and "Read again": the chapter
from the start. The chapter is then marked as read.
The chapter list of the series: "Go to" opens a number pad, the
number typed leads to the chapter's page (the number given by the source, otherwise the one in the name, otherwise its rank) and
shows it in black; the order (Oldest first / Newest first, kept per series) is in the filters.
The page turns on the press, not on
release. While you read, and already while the ink is moving, the screens for one press forward or back are
drawn and prepared in advance, with their pushes (~170 ms, on both cores): the ink moves ~60 ms after the press.
The electric charge of each dot (what our transitions give it on top of the original modes, which do not
change it) is counted for the whole screen and kept (`data/system/charge`).
Colour: in front of each dot of the screen, a red, green or blue filter, in diagonals (dot (x, y) shows
component (x + y + 1) % 3). The app itself writes the value of its component in each dot, with the colour
boosted by 50% without changing hue, and the driver displays it as is. The driver's colour processing (CFA G2) triples
each component's distance from the average: with our earlier +60%, flat patches and wrong hues. Measured with
a camera against the original image (R² after the best colour correction, 1 = perfect): 0.70 → 0.81.

| Source | Where |
|---|---|
| On device | `/mnt/onboard/Mangas/<Series>/<Chapter>/` (JPEG, PNG, WebP images) or `<Chapter>.cbz`; on the computer: `build/Mangas/` |
| MangaDex | the public API, "safe" and "suggestive" series, chapters in French (or in English, chosen in the MangaDex filters) |
| Suwayomi | a Suwayomi server, or the one in `server/` (see below) |

Discover → Genres: MangaDex manhwa by genre (Action, Romance, Fantasy…), the most followed first; Latest is
in the filters, and Search looks inside the genre. At the top of the genres (and in the filters), the source: MangaDex, or those of the
server that have genres (`genre` in `server/src/sources/`).

### Suwayomi

The app talks to a server through the GraphQL API of Suwayomi (`POST /api/graphql`); only images (covers, pages) are GETs
on `/api/v1/…`. The server fetches from the sites, the app only talks to the server. Two servers work:

- the one in [server/](../server) (a Cloudflare Worker), which speaks the part of this API that the app uses;
- [Suwayomi-Server](https://github.com/Suwayomi/Suwayomi-Server) v2.4, on a computer, with the Tachiyomi extensions installed
  on it, over HTTP on the local network. It has no cloud.

Discover → MesMangas: the server's sources (read again each time it opens: an added source
appears), and above them "Search all sources": a title searched in every source, one group per source
(its first series, "Failed" if it does not answer), each shown as soon as it answers. A chosen source
works like MangaDex (Popular / Latest in the filters, Search, the series, the reader; the pages go
through the server and into the cache). The default direction: Vertical if the genres say Manhwa, Manhua, Webtoon,
Long Strip, Full Color (or a Korean or Chinese origin), otherwise Horizontal. The server address, the same for all the
apps: Settings → Server, on the home screen; if it does not answer: "Server not
reachable: check its address in Settings" and Retry.
For testing: `SUWAYOMI_ONLY_SOURCES=0` (comma-separated identifiers) limits the search across all sources to
those (`0`: Local source), so as not to query the sites.

The data: `data/mangas/library.json` (library, progress, settings), `data/mangas/cache/` (downloaded
pages, 500 MB at most), `data/mangas/covers/`, `data/mangas/downloads/`.

Reading without Wi-Fi: on a series page, the arrow at the end of each chapter keeps it on the reader ("…":
waiting, "35%": in progress, the arrow on a black background: it is there; a tap then offers to delete it). The arrow
in the button bar: From Ch 151 to the end (from where you are), Download all, Stop. The bin, next to it, deletes
all the kept chapters of the series, after a confirmation. Chapters go to `data/mangas/downloads/`, outside the
cache; a separate program fetches them: it goes on when you leave the app, waits if Wi-Fi is missing, and the app
starts it again after a restart.
Downloading stops if less than 500 MB is left.
While you read, the open chapter and the next one are kept in full, automatically. When both are there, Wi-Fi turns off
(`wifi_pause`, the `/tmp/kobo-os-wifi-pause` flag); it comes back at the next chapter or when leaving the reader. It stays
on while charging, during an ssh session, with Bluetooth, or if you turn it back on by hand. "Continue" on a
kept chapter opens without asking the server for anything.

The cloud: the server (`server/`) keeps in R2 the chapters it is asked to keep, and only those; they can then be read
even if the site no longer has them. All the Kobos set to this server share it, without accounts. For MesMangas series,
a chapter's arrow opens a menu: Download to this device, Save to the cloud (or remove from either); the one
in the bar does the same for the series. A chapter's icon: on a black background, it is on the reader; a cloud, it is in
the cloud (three dots below: the server has not fetched it yet, about 40 pages per minute).
At the top of the library, three views: Library, On device (the series that have downloaded chapters, without Wi-Fi too)
and Cloud (what the server keeps, and the space used; without Wi-Fi: the last known list, `data/mangas/cloud.json`). The
badge: how many chapters are there. Everything is done from the series page: the bin deletes its downloads, the
arrow's menu removes it from the cloud (for everyone). At 8 GB it keeps nothing new (free up to 10). To do once, in order: `server/README.md`, "Cloud".

What the reader uses when on, on a page (`tools/battery/drain.sh`, December 22; battery: 2188 mAh):

| Light | Wi-Fi | Current |
|---|---|---|
| 84 | on | 229 mA |
| 40 | on | 162 mA |
| 0 | on | 130 mA |
| 84 | off | 128 mA |
| 0 | off | 33 mA |

Wi-Fi power saving (`iwconfig wlan0 power on`) makes no real difference: 127 mA instead of 130.

## Books

`bin/livres` ("Books", in Reading): books through MuPDF 1.28.7 (`third_party/mupdf`, AGPL, like Inkcat). EPUB, FB2, MOBI (the text is laid out to the size of the screen), PDF, CBZ, XPS (fixed pages).
Books bought from Kobo (DRM, in `.kobo/kepub/`) cannot be read; a book that does not open:
"This book can't be opened (protected or damaged)".

Tapping a book opens its page, like a manga series: read (or Continue), keep it in the cloud (100 MB per file at
most), delete it (with its highlights and notes). The same in Audiobooks, with the tracks below: tapping one
plays it (`lib/media_bar`: the shared buttons). "Continue reading" goes straight to reading, then shows the page on the way out.
In the audio player, "Sleep timer" (top right) stops the sound after 15 or 30 minutes, 1 hour, or at the end of the
track, even with the reader asleep.

The library: a grid of covers (the first page rendered small, cached), the title below,
"Continue" for the last book, the order (Recent, Title, Author) in the filters. Books are looked for under
`/mnt/onboard` (without hidden folders such as `.kobo` and `.adds`, nor `Mangas`); on the computer, under `build/Books/`.
`.txt` files (read by MuPDF) only count in `Books/`. `livres PATH` opens that book (it enters the
library), and quits when it is closed: this is what Files does.

Discover (in the title bar of Books and Audiobooks, `lib/media_screen`): books from Project Gutenberg, audiobooks
from LibriVox, in English or in French (the most requested, or Search), and those in the cloud. Tapping a book: Download to
this device, Save to the cloud, each separate; the icons are the same as for manga. Everything goes through
the server (`server/src/media.js`); files are fetched in the background, even with the app closed (`lib/media`, `media --downloads`,
the log: `/tmp/kobo-os-media.log`). No other sources: Standard Ebooks keeps its catalogue for donors, Ebooks
libres et gratuits does not answer, Litterature audio blocks programs.

The reader: one page per screen, in smoothed grey, with the chosen display (no flash). The page buttons turn the pages,
a long press opens the menu (`lib/reader_menu`, with the status bar at the top): text size (7 sizes, from 7 to 20 points), line spacing,
zoom, Fit page / Fill width (PDF, kept per book), Contents (the table of contents), Search, Annotate, Annotations,
Book, the book's page ("Files" if the book comes from Files). A double tap zooms around the finger, another zooms out, a swipe moves the view.
At the bottom: the page in the chapter, the percentage of the book, the time.

The dictionary (`apps/livres/dict.h`), without Wi-Fi: a long press on a word of an English page shows its card
(its translations, under its base word: "left": leave, left), away from the word. A tap or a button closes it;
"Menu" on it opens the menu, like a long press elsewhere (margins, between two paragraphs, bottom of the screen). A page
is in English if 5% of its words are "the", "and"…: in a French book, a long press always opens the menu.
The file: WikDict (Wiktionary, CC BY-SA) and the word forms from AGID, 153,000 words and forms, one line
each, sorted, found by binary search on disk. On three novels: 99.5% of lowercase words found (proper
nouns are not). To rebuild it: `tools/dictionary.py` (the addresses of the sources are at the top).
Each word found goes into the word list (`data/livres/words.json`), with its translation and its sentence. The Words app
(`apps/words.c`, in Reading): the list (To learn, Known), and Review: one card per word, the translation after "Show".

Search (the book's menu): a word or part of a sentence in the whole book, ignoring case and accents, including
words split at the end of a line. Tapping a passage goes to it; it stays on a grey background until the next page. 200 at most.

Annotating (`apps/livres/annot.h`): highlights and drawings, each with or without a comment. With the pen, holding the lower part
of the button while writing annotates with the chosen tool: Marker highlights the words the stroke covers, Pen keeps the ink. A
click on the upper part (less than 300 ms, without touching the screen) opens the annotations menu: the tool, 5 colours, 3 widths
(also through Annotate in the book's menu; "Use finger": every finger stroke annotates, until Done). Without the button,
the pen acts like a finger. The ink shows right away in A2, then its area is shown again cleanly, without a flash.
Tapping an annotation: its colour, its comment (on the keyboard; empty: removed), the passage, Delete; a
comment has a small square in the margin. Annotations (the menu): the list.
The position and the highlights are located by the chapter and the number of characters before them (without spaces or
hyphens): they stay on the same words when the text size changes. A drawing: each point is attached to the
nearest character, in heights of that character; at another size, each piece follows its word (a stroke that the
new layout splits over two lines is cut into pieces). Text sizes set by the book (px, pt)
also follow the chosen size (MuPDF, `html-layout.c`: counted for a 12 pt text; one px is 0.75 pt).

The first time a PDF with text is opened, a window offers Reflow and explains it (`offer_reflow`).
A PDF: Layout in the menu, Original (its pages) or Reflow (its text laid out again like an EPUB, at the chosen text
size, images kept), kept per book. Reflow converts the PDF once ("Loading…") into a hidden EPUB
(`data/livres/reflow/<book>.epub`, rebuilt if the PDF changes): MuPDF's structured text, page by page, in
chapters of 20 pages (and at each part of the table of contents); mixed columns (lines side by side in a block) are
split again by regions. `<book>.map` gives the anchor of each PDF page: you switch from one version to the other on the
same page. Passages highlighted in Reflow are kept apart (`marks/<book>-reflow.json`).
Measured on the computer: 300 pages in ~0.5–0.7 s (~38 MB at most), 1747 pages in ~2.7 s (~66 MB).

MuPDF is built once by its own Makefile (`build/mupdf`, `build/kobo/mupdf` with zig), without X11, OpenGL,
curl, JavaScript, OCR or the large CJK and Noto fonts (`TOFU_CJK`, `TOFU_NOTO`): `bin/livres` is ~6 MB on the reader.
Measured on the reader: opening a book ~0.8 to 1.3 s (with the flash), turning a page ~440 ms from the press to the end of
the ink (the next page is rendered in advance), changing the text size ~0.3 s of layout, ~1.2 s in all.

The data: `data/livres/library.json` (the books, their progress, the settings), `data/livres/covers/`,
`data/livres/marks/<book>.json` (annotations: highlights, drawings, comments), `data/livres/reflow/` (PDFs in Reflow).

## Drawing

The `notes` app (its name, its data and the export keep "notes"): drawing with a finger or a pen. The pen: an MPP pen (Metapen M1, Kobo Stylus 2), seen by the panel
without Bluetooth (`lib/touch`: MT_TOOL_PEN, pressure 0..4095 brought to 0..1, hovering, the
BTN_STYLUS / BTN_STYLUS2 buttons). The width follows the pressure (30 to 150% of the chosen pen), hovering does not write. The
side button (a rocker, two halves; which one is on top: `PEN_UPPER_BUTTON` in `lib/touch.h`, or
`PEN_UPPER=stylus|stylus2`, each press is written to the log): holding the upper part erases, holding the lower part highlights (light
yellow, under the ink, a pattern during the stroke), no double click; while the pen is in use and for 2 s after, a finger or the palm does not write on the page (the
toolbar always works). In the emulator: `P` turns the mouse into the pen (hovering without a button, pressure
with the wheel, right button: the pen's button), or `pen`, `hover` and `click` through the control pipe.
The list: a grid of notebooks (thumbnail of the first page, name, date), "New" (the name on the keyboard), a long press
to rename or delete. A drawing: the page under a one-line bar (back, the pen: tapping it
changes the width, 3 to choose from, an eraser that removes whole strokes, undo, redo, the menu: template
Blank / Lined / Grid and PNG export, with the full status bar, new page, delete page; on the right
"2 / 5", refresh: the page drawn again and a flash, and the battery). What is erased or undone: its rectangle
in GC16 with a flash, one second later (the modes without a flash leave the trace of a dot that stays white). The page buttons change page (they do not create any).

The ink (`lib/pen_ink.h`, the same as in books and Doodle Duo): each piece of a stroke is shown right away
in A2, one update at a time (the following ones add up meanwhile); one second after the last stroke, the
area is redrawn from the vectors and shown again cleanly. Measured on the reader (a quick
swipe): from touch to the end of the ink ~195 ms (median), the first piece ~105 ms; several
updates at once, or DU: worse (the driver does them one after another).

The data: `data/notes/<id>/` (`notebook.txt`, `page-001.txt`: the strokes as points, `v` instead of `s` with
the width of each point for the pen, `h` the highlighter, `thumb.pgm`), saved
3 s after a change, when changing page, when leaving and when the app stops. The export: `/mnt/onboard/Notes/<notebook>/page-N.png`.

## Weather

A single screen: the city (tap it to look for another on the keyboard), now (icon, temperature,
feels like, wind, rain), the next 16 hours, the 7 days (icon, rain, min–max on a bar).
The data: Open-Meteo, without a key (forecast and city search). The default city comes from the reader's time
zone (`/etc/localtime` → Toronto). Updated on opening, with "Refresh" and every 30 minutes;
without a network, the last saved ones ("Updated 18:07"). The data: `data/meteo/place.json`, `data/meteo/forecast.json`.

On the home screen, at the top, on two lines: the icon, the temperature, the weather in words, then the day's high and low, the
city (and "3 h ago" if the data is more than an hour old). Updated in the background (a separate process) when it is
more than 30 minutes old and Wi-Fi is there: home never waits for it. Tapping it: Location (the city
search), Units (°C / °F, `"temperature_unit"` in `data/system/settings.json`), "Open Weather" (the only way into the Weather app: no tile).
On the sleep screen: a line between the date and the cat; if it is old and Wi-Fi is there, updated first (2 s at most).
The shared code: `lib/forecast.h` (Open-Meteo, the cache), `lib/weather.h` (the unit, the background update, the
city choice), `lib/weather_icons.h`. To try without a network: `WEATHER_OFFLINE=1`.

## Calendar

`bin/calendar`: a month as a grid, weeks start on Monday, today in a black circle. No tile
on the home screen: open it by tapping the time in the status bar, then "Calendar", from any app;
the back arrow returns to that app. The page buttons change month; "Today" (to the right of the title, when
another month is shown) returns to the current month.

A dot under a day: it has events. Tapping a day opens its list (`day.c`), then an event (`edit.c`). They are in
`data/calendar/events.json` (`lib/events.h`), also read by home and the sleep screen. `ring`: when the reminder rings, removed once
it has rung. The window is the same as the timer's (`lib/alarm.h`), in every app.

## Timer

`bin/timer`: a timer (ready-made durations, or + and −; 23 h 59 at most) and a stopwatch (99 laps). The
tile on the home screen, or the time in the status bar, then "Timer". Both go on without the app, during sleep and after a
restart: `data/timer/timer.json` keeps the end time, `data/timer/stopwatch.json` the start time.

At the end (`lib/countdown.h`), in any app: "Time's up", Stop or "+5 min"; the light blinks
gently for a minute at most, then returns to its setting; beeps in the Bluetooth headphones if they are connected and
nothing is playing. Asleep, the reader wakes at the end time. If it is off at that moment, it rings at the next
startup ("ended at 14:05").

## Files

`bin/files`: the files. The first screen: On device (`/mnt/onboard`; on the computer `build/onboard/`, with the links
`Books` and `Mangas` to `build/Books` and `build/Mangas`), each drive, "Add drive". A folder: folders
first, the name and one line ("EPUB · 7.0 MB", "Folder", "Image folder · Manga"), the pages, the order (Name, Date,
Size, kept in `data/files/settings.json`) in the filters; hidden files (`.xxx`) are not shown.

A tap opens: EPUB, PDF, FB2, MOBI, TXT, XPS in `livres PATH`; a CBZ or a folder of images in
`mangas PATH`; the rest: "Can't open this file". The reader has a "Files" button to come back.
A long press: Open, Add to library (a book is copied to `Books/`; a manga to `Mangas/<Series>/`, the series
name on the keyboard, then `mangas --add SERIES` puts it in the library), Rename, Delete (with a confirmation).

Drives: WebDAV (Nextcloud, a NAS, `rclone serve webdav`), with a user and a password (Basic).
"Add drive": Name, Address, User, Password, Test (a PROPFIND), Save; a long press on a drive: Edit, Remove.
In a drive, a long press: Open (downloaded to `data/files/cache/`, only one file kept), Download (to
`Books/`, `Mangas/<Series>/` or `Downloads/`, with "Downloading… 42%"), Add to library. The data:
`data/files/drives.json` (mode 600: the passwords are in it in plain text).

Google Drive (`apps/files/google.c`): only the chosen files (the `drive.file` permission, without a long review by
Google). The reader shows a QR code to itself, sends the phone to Google (signing in and choosing in one go),
Google returns to `https://inkcat.app/drive/`, and that page hands the code to the reader, which exchanges it for a token (PKCE),
kept in `drives.json`. The client ID comes from `~/.config/kobo-os/google.mk` (`GOOGLE_ID = …`, `GOOGLE_SECRET = …`), outside the
repo: without it, Google Drive is not offered. To test without Google: `INKCAT_GOOGLE=http://127.0.0.1:9000`, a fake Google.

`mangas PATH` reads a CBZ or a folder of images wherever it comes from (under `Mangas/`, it is the local series).
Later: reflowing PDFs.

## Games

`bin/games` ("Games" on the home screen): games for two. The menu, in portrait: a grid of cards (two columns,
eight games at most), each with its small drawing, its name and a line on how to play. Each game chooses its orientation:
Snake and Crosswind in landscape, the page buttons at the bottom, one button per player (in the emulator: ↓ → the one on the
left, ↑ ← the one on the right); the others in portrait, by touch or with the pen. The cross at the top right returns to the
menu; the menu's ‹ arrow, to the home screen. Before each round played with the buttons, both players press ("Ready"); "Swap sides" on that
screen if the sides are reversed (kept in `data/games/sides`).

| Game | The controls | Goal |
|---|---|---|
| Snake | short press: a quarter turn to the right; held (280 ms): to the left | 3 rounds |
| Crosswind | on your turn: hold, the angle sweeps, let go to keep it; hold, the power rises, let go to fire | 3 rounds |
| Hidden Word | by touch, the reader upright (portrait) | find the other's word in 10 tries |
| Last Leaf | by touch, the reader upright (portrait) | find the other's secret, letter by letter |
| Doodle Duo | with the pen (or a finger), in portrait | get the most words guessed in 60, 90 or 120 s |
| Sea Duel | by touch, in portrait, passing the reader | sink the other's whole fleet |
| Colour Code | by touch, in portrait (two players, or alone: a random code) | find the code of 4 colours in 10 tries |

| File (`apps/games/`) | Role |
|---|---|
| `main.c` | the menu (the cards) |
| `common.c` | the landscape games: the rotated canvas, the two buttons, the "Ready" screen, the cross |
| `portrait.c` | the portrait games: the display, "Pass the reader", the end screen |
| `wordkit.c` | the word games: the boxes, the keyboard, the secret, the result |
| `snake2.c`, `crosswind.c`, `words.c`, `leaf.c`, `doodle.c` (+ `doodle_words.c`), `seaduel.c`, `colourcode.c` | one game each |

Crosswind: an artillery duel, with wind on each turn, the shell digs into the ground; its path stays as dots.

Hidden Word (`apps/games/words.c`): one player secretly types a word of 3 to 9 letters (dots, "Show" to
see it), passes the reader; the other has 10 tries of the same length. Each letter: in its place (green, filled),
elsewhere (orange, black border, a dot in the corner), absent (the outline, the letter in grey); a repeated
letter is only "elsewhere" as many times as there are some left. The keyboard keeps these colours. No dictionary.
"Play again" swaps the roles. The ink: a typed letter in DU, the submitted row prepared for colour and
shown without a flash; a flash when choosing the secret, at the start of the search and on the result.

Last Leaf (`apps/games/leaf.c`): the secret is a word or a short phrase (24 characters, "Space" between the
words). The other player taps one letter at a time: found, it shows everywhere (green); absent, one of the 9 leaves
of the tree falls (orange, on the ground). The keys played keep their colour. Lost: the secret shows in
grey. The screens both games share (the secret, "Pass the reader", the result, the keyboard): `apps/games/wordkit.c`.

Doodle Duo (`apps/games/doodle.c`): in person, for two. The one who draws is the only one to see a word picked at random (our lists,
~200 things that are easy to draw in English and in French: `doodle_words.c`; the language and the duration are kept in
`data/games/doodle`), hides it ("Draw") and draws it; the other guesses out loud. "Got it" (a point) or
"Skip" show the next word, with the clock stopped; "Peek" shows it again for 1.5 s; "Erase all". When time is up,
"Pass the reader": the other draws. The most words wins; "Play again" swaps who starts. The ink: the same
as in books (`lib/pen_ink.h`, A2 piece by piece, one update at a time), the stroke read from the touch panel through the pen
hook; the palm does not draw, the buttons always work. The clock in DU every second. The hidden word and
"Erase all": clean, without a flash (checked with a camera: no trace).

Sea Duel (`apps/games/seaduel.c`): battleships, passing the reader. Each player hides 5 ships (5, 4, 3,
3, 2) on 10 × 10: tapping a square places the next one, tapping a ship selects it, once more rotates it; an
empty square moves the selected one; "Random", "Clear", "Done". Then one shot per turn: the other's grid in large
(a dot: missed, a cross: hit, a sunk ship shows itself), your own in small with the shots received, the
enemy fleet crossed out as you go. "Pass the reader" between turns. "Play again": the other one starts.

Colour Code (`apps/games/colourcode.c`): one player hides a code of 4 colours out of 6 (repeats allowed), the other has
10 tries; "Solo": a random code. After each try: a filled circle and a number (right colour, right
place), an empty circle and a number (right colour, wrong place; a colour counted at most as many times
as it is in the code). The colours: red, orange, yellow, green, blue, purple, saturated, written for the colour
filter (`display_prepare`, like the annotations in books), each with a small shape (triangle, diamond,
square, cross, dot, ring) for black and white. Never DU or A2 on pegs: each redrawn row
is shown cleanly. The emulator does not show these colours (no filter): check them on the reader. The cards
in the menu are prepared one by one (a colour card stays in colour in Auto).

The ink of the portrait games (`portrait.c`): "Pass the reader" with a flash (nothing is left of the other's fleet or
word), the next screen without a flash; during the game, a tap in DU on its area, the rest cleanly (with colour
prepared).

The ink of Snake and Crosswind (`common.c`): everything is drawn on a landscape canvas, copied rotated onto
the screen. What moves is shown in A2 on small areas, ~8 frames per second on the reader; the game follows
real time. The place left behind (the snake's tail) is erased in partial GL16, without a flash (A2 towards white leaves
a trace). A flash only at the start of a game, a round or a Crosswind turn.
