# Architecture: where to start

A map of the project, and the order to read the code in. The details of each part are in
[fonctionnement.md](fonctionnement.md). The comments in the code are in French.

## In one minute

- Inkcat replaces Kobo's interface. It is written in C, with no framework, and draws straight to `/dev/fb0`.
- **One app = one program** (`bin/home`, `bin/mangas`…). Only one is on screen at a time.
- Home starts an app, waits for it to end, then redraws itself.
- All the apps share one library, `lib/`, compiled into each program.
- Apps do not talk to each other: they read and write **files** in `data/`.
- The server is optional.

## The layers

```
 tools/boot/   boot.sh → start.sh             starts the reader, restarts home if it crashes
                   │
 apps/home     the home screen                starts the other apps (fork + exec)
                   │
 apps/*        mangas, livres, notes, …       a loop: wait for a gesture, draw, show
                   │
 lib/ui        buttons, text, gestures        what the apps call
                   │
 lib/display   greys, colour, ghosting        decides how the ink moves
                   │
 lib/screen    /dev/fb0                       talks to the screen driver
```

On the side: `server/` (a Cloudflare Worker, in JS), which the apps call through `lib/net`.

## The folders

| Folder | What is in it |
|---|---|
| `apps/` | the programs: one `.c` file, or a folder |
| `lib/` | the shared code; each `.h` starts by explaining its role |
| `tools/boot/` | startup, Wi-Fi, Bluetooth (shell scripts) |
| `tools/kobo` | copies to the reader, drives it, reads its logs |
| `tools/release` | publishes a version |
| `tools/ink/` | measures the ink with a camera; produces the tables in `lib/waveform_*.c` |
| `server/` | backups, manga, books, cloud, updates |
| `installer/` | the installer: a web page, and an app in Go |
| `site/` | inkcat.app |
| `third_party/` | other people's libraries (MuPDF, mbedTLS, libwebp…): no need to read them |

Some names are in French: `livres` is Books, `meteo` is Weather. `notes` is the Drawing app.

## Four ideas to know

**1. Drawing shows nothing.** You write to `screen.pixels`, in memory. The screen only changes when you call `ui_show`:

| Call | For |
|---|---|
| `ui_show(area)` | content that changes |
| `ui_show_fast(area)` | an immediate response under the finger |
| `ui_show_open()` | opening an app, with a flash |

**2. `ui_wait` is the heart.** Every app with an interface loops around it. It returns a gesture or a button, and along the
way handles the status bar, sleep, alarms and the second pass of a page. The app does not have to think about them.

**3. State lives in files.** Home knows what you were reading from `data/<app>/recent.json`. Shared settings are in
`data/system/settings.json`. The timer stores its end time, not a counter, so it survives a restart.

**4. Long work happens on the side**, in one of two ways:
- a thread in the app: manga pages being downloaded (`apps/mangas/fetch.c`);
- a program with no screen: `mangas --downloads`, `mangas --check`, `bin/backup`, `bin/update`.

## Reading order

For each module, read the `.h` first: it is often enough.

**Step 1: see a pixel move**
1. `apps/snake.c`: the smallest app, without `lib/ui`
2. `lib/screen.h`, then `lib/screen.c`

**Step 2: understand one app**

3. `lib/ui.h`: the example at the top, then skim the rest
4. `apps/meteo/main.c`: a real app in a single file
5. `lib/ui_input.c`: the `ui_wait` function

**Step 3: understand the whole**

6. `apps/home/main.c`: `main`, then `run` (starts an app)
7. `lib/paths.c`, `lib/settings.h`, `lib/recent.h`: where the data is
8. `tools/boot/start.sh`: the home loop, at the very end

**Step 4: a big app, Manga**

9. `apps/mangas/source.h`: the interface every source implements
10. `apps/mangas/main.c`, then `screens.c` and `series.c`
11. `apps/mangas/fetch.h`: background downloads
12. `apps/mangas/reader.c`: start with `reader_run`, at the end, then `idle` and `prepare_ahead`

**Step 5: whatever you need**

| Topic | Read |
|---|---|
| Books | `apps/livres/doc.h`, `store.h`, then `reader.c` |
| Drawing with the pen | `lib/pen_ink.h`, `apps/notes/canvas.c` |
| Sleep and battery | `lib/sleep.h`, `lib/power.h` |
| Server | `server/src/index.js`, then `sources/index.js` |
| Updates | `lib/update.h`, `apps/update/main.c`, `tools/boot/boot.sh` |

**Last: the ink.** `lib/display.h`, `lib/waveform.h`, `lib/display.c`, then `tools/ink/README.md`. It is the hardest part,
and you can write an app without knowing it. `lib/waveform_track.c` is generated: do not read it.

## Example: turning a manga page

1. The button: `ui_wait` returns `UI_BUTTON` to `reader_run`.
2. `move` picks the next screen, often already drawn by `prepare_ahead`.
3. `display_show_page` works out the push for each dot and sends it to the driver.
4. 200 ms later, `ui_wait` runs the second pass, which cleans up what is left of the previous page. Nothing may hold it up: the images
   of the next screens are decoded in their own thread (`apps/mangas/strip.c`).
5. `idle` prepares what comes next, and stops as soon as a gesture arrives.

## Where to change what

| I want to | Go to |
|---|---|
| add an app | `apps/<name>.c`, then a tile in `apps/home/main.c` |
| change a button or a size everywhere | `lib/ui.h`, `lib/ui.c` |
| translate a text | `tr("…")` in the code, the French in `lib/french.c` |
| add a manga source | `server/src/sources/` (the interface is in `index.js`) |
| add a setting | `lib/settings.h`, and its screen in `apps/home/` |

To try it without a reader: `./run.sh apps/home`, with
[kobo-emulator](https://github.com/flozero/kobo-emulator) cloned next to this folder.
