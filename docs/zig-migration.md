# Moving Inkcat to Zig, one file at a time

Write one `.zig`, review it, move on to the next. The app works at every step.

**The idea:** a `.zig` file replaces the `.c` file of the same name. The `.h` does not change, so the rest of the C code sees no difference.

```
lib/timing.h     stays
lib/timing.c     ignored as soon as timing.zig exists (delete it once the Zig version works)
lib/timing.zig   compiled instead
```

## 1. The setup

```sh
make -j4           # builds the apps, C and Zig
zig build check    # shows the errors of every .zig, in a few seconds
```

| File | What it does |
|---|---|
| `Makefile` | builds the `.zig` files, for the computer and the reader, and runs `make zig-test` |
| `zig/c.h` | the list of `.h` files that Zig code can call, with `const c = @import("c");` |
| `zig/root.zig` | the file Zig starts from: it loads yours and sets up `panic.zig`, so there is nothing to add in your files |
| `zig/panic.zig` | on an error, prints a message and stops the app (Zig's own version adds megabytes to each file) |
| `build.zig` | for the editor (completion) and `zig build check`; it does not build the apps |
| `tools/check-french` | also reads the texts in `.zig` files |

A new `.h`: add it to `zig/c.h` (for an app's own header: `#include "../apps/timer/tabs.h"`).
A new folder or option in `ZIG_FLAGS` or `ZIG_C_FLAGS` (`Makefile`): add it to `build.zig` too.

**Completion** needs ZLS in the same version as Zig:

```sh
mise use -g zig@0.17.1 zls@0.17.1
```

Open the root of the repo in your editor: ZLS looks for `build.zig` there. If completion does not follow after a change in a `.h` or a new `.zig`, restart the language server.
ZLS does not suggest `c` inside `@import("")`: type that line by hand.

## 2. The loop, for each file

1. Read the `.h`, then the `.c`.
2. Before changing anything, take a screenshot of the app (see below).
3. Write `lib/<name>.zig` next to the `.c`, not in `zig/`. Even empty, it replaces the `.c`: the app does not build until it is finished.
4. Run `zig build check`, then `make -j4`, then `./run.sh apps/<app>`.
5. Compare with the screenshot.
6. Have the `.zig` reviewed against the `.c`.
7. All good: delete the `.c`, keep the `.h`, and make one commit per file.

**Going back to C**, while the `.c` is still there: `rm lib/<name>.zig && touch lib/<name>.c` (without `touch`, make keeps the old build).

**The screenshot**, with the app open in another terminal:

```sh
tools/kobo --emu wait
tools/kobo --emu screenshot --clean before.png          # then after.png with the Zig version
magick compare -metric AE before.png after.png null:    # 0 = identical (the time on screen may change)
```

**A test:** write a `test "…" { }` block in the file, then:

```sh
make zig-test FILE=lib/timing.zig
```

`zig test` alone does not work: it knows neither libc nor the `c` module.

**On the reader:** `tools/kobo push`, at the end of each step, not after each file.

## 3. A full example: `lib/cpu.c`

```zig
const c = @import("c"); // every .h listed in zig/c.h

const boost = "/sys/devices/system/cpu/cpu0/cpufreq/interactive/boost";

var fd: ?c_int = null; // null: not opened yet

export fn cpu_boost(on: c_int) void {
    const file = fd orelse c.open(boost, c.O_WRONLY);
    fd = file;
    if (file < 0) return; // not there (the emulator)
    _ = c.write(file, if (on != 0) "1" else "0", 1);
}
```

| In C | In Zig |
|---|---|
| function of the `.h` | `export fn`, with the same types (`c_int`, `c_long`, `[*c]const u8`) |
| `static` function | `fn` |
| `static` variable | `var` at the top of the file |
| `static` inside a function | `var` at the top of the file |
| `main` of an app | `export fn main() c_int` |
| `#include "ui.h"` | `const c = @import("c");`, then `c.ui_button(…)` |
| `free`, `cJSON_Delete` at the end | `defer c.cJSON_Delete(json);` right after opening |
| `-1` for "missing" | `?T` and `null` inside; `-1` only in the `export fn` |
| `a / b`, `a % b` (signed integers) | `@divTrunc(a, b)`, `@rem(a, b)` |
| `x * 1000LL` | `@as(c_longlong, x) * 1000` |
| `(int)x` | `@intCast(x)`, `@intFromFloat(x)`, `@floatFromInt(x)` |

**Pitfalls**
- **An `export fn` must match its `.h`.** Nothing checks it.
- **A function nobody uses is not checked.** With `export`, it is.
- **Between two modules, go through the `.h`** (`c.…`), not `@import("other.zig")`: it would be compiled twice.
- **An integer overflow stops the app.** When it is intended (hashes, colours): `+%`, `*%`.
- **On the reader, `c_long` is 32 bits**, not 64 as on the computer.
- **Some macros do not translate**, like `cJSON_ArrayForEach`: follow `.child` then `.next` by hand.
- **`c.struct_timespec` does not work on the reader**: use `std.c.timespec` (`.sec`, `.nsec`), `std.c.clock_gettime(.MONOTONIC, &t)` and `std.c.nanosleep(&t, null)`.
- **One file at a time.** If there is a bug, you know where it comes from.

## 4. The order

From the simplest to the riskiest. Tick as you go.

### Step 1: the basics
| | File | Lines | What you learn | Where to test |
|---|---|---|---|---|
| ☑ | `lib/cpu.c` | 13 | the example above | `apps/mangas` |
| ☑ | `lib/timing.c` | 20 | `export fn`, C structs, `c_long` | `apps/snake.c` |
| ☐ | `apps/snake.c` | 118 | a whole app: `main`, arrays, loops | `apps/snake.c` |
| ☐ | `lib/input.c` | 15 | an array of structs, `poll` | `apps/timer` |

### Step 2: files and JSON
| | File | Lines | What you learn | Where to test |
|---|---|---|---|---|
| ☐ | `lib/paths.c` | 36 | C and Zig strings, buffers | every app |
| ☐ | `lib/json_file.c` | 57 | calling cJSON, `defer` | `apps/timer` |
| ☐ | `lib/stopwatch.c` | 47 | reading and writing a state | `apps/timer` |
| ☐ | `lib/settings.c` | 61 | | `apps/home` |
| ☐ | `lib/recent.c` | 45 | | `apps/home` |
| ☐ | `lib/words.c` | 63 | | `apps/words.c` |
| ☐ | `lib/stats.c` | 106 | | `apps/home` |
| ☐ | `lib/lang.c` | 39 | walking through a C table | every app |

### Step 3: drawing
| | File | Lines | Where to test |
|---|---|---|---|
| ☐ | `lib/place_icon.c` | 45 | `apps/mangas` |
| ☐ | `lib/media_bar.c` | 35 | `apps/audiobooks` |
| ☐ | `lib/storage.c` | 37 | `apps/files` |
| ☐ | `lib/weather_icons.c` | 160 | `apps/meteo` |
| ☐ | `lib/draw.c` | 107 | `apps/home` |

### Step 4: the first real apps
| | File | Lines |
|---|---|---|
| ☐ | `apps/words.c` | 195 |
| ☐ | `apps/timer/`: `stopwatch_tab.c`, `countdown_tab.c`, `main.c` | 344 |
| ☐ | `apps/meteo/main.c` | 288 |

**Take stock here.** Stopping is fine: C and Zig work well together.

### Step 5: the other small modules
| | Files | Where to test |
|---|---|---|
| ☐ | `lib/clock.c`, `lib/countdown.c`, `lib/events.c` | `apps/timer`, `apps/calendar` |
| ☐ | `lib/forecast.c`, `lib/weather.c` | `apps/meteo` |
| ☐ | `lib/usb.c`, `lib/download_status.c`, `lib/sleep_image.c` | `apps/home` |
| ☐ | `lib/pcm_out.c`, `lib/bluetooth.c` | `apps/audiobooks` |
| ☐ | `lib/pen_ink.c` (a thread) | `apps/notes` |
| ☐ | `lib/server.c`, `lib/update.c`, `lib/status.c` | `apps/home` |
| ☐ | `lib/buttons.c`, `lib/touch.c` | every app, **then the reader** |

### Step 6: the apps, from the simplest to the biggest
| | App | Lines | Start with |
|---|---|---|---|
| ☐ | `apps/calendar` | 470 | `day.c` |
| ☐ | `apps/games` | 3,400 | `portrait.c`, then one game at a time |
| ☐ | `apps/notes` | 1,600 | `page.c`; `canvas.c` last |
| ☐ | `apps/audiobooks` | 1,200 | `tempo.c`, `player.c` |
| ☐ | `apps/home` | 2,400 | `update_row.c`, `storage_screen.c`; `main.c` last |
| ☐ | `apps/files` | 3,000 | `main.c`, `drives.c`; `receive.c` last |
| ☐ | `apps/mangas` | 6,400 | `grid.c`, `library.c`; `reader.c` last |

### Step 7: the core
A mistake here touches every app: try it on the reader after each line.

| | Files |
|---|---|
| ☐ | `lib/ui_press.c`, `lib/ui_keyboard.c`, `lib/reader_menu.c`, `lib/bt_panels.c` |
| ☐ | `lib/media_screen.c`, `lib/media.c`, `lib/backup_files.c`, `lib/backup.c` |
| ☐ | `lib/net.c` (mbedTLS stays in C, Zig calls it) |
| ☐ | `lib/panels.c`, `lib/status_bar.c`, `lib/ui.c`, `lib/ui_input.c` |
| ☐ | `lib/wifi.c`, `lib/alarm.c`, `lib/power.c`, `lib/sleep.c`: the emulator never really sleeps, so the reader is required |
| ☐ | `apps/backup.c`, `apps/usbscreen.c`, `apps/update` |

### Step 8: the screen, last
| | Files |
|---|---|
| ☐ | `lib/screen.c`, `lib/display_prepare.c` |
| ☐ | `lib/waveform.c`, `lib/display.c`: tuned with a camera, compare on the reader |

### What stays in C
| File | Why |
|---|---|
| `apps/livres` | MuPDF: its errors go through macros (`fz_try`) that Zig cannot translate |
| `apps/rescue.c`, `apps/bootmenu.c`, `apps/bootscreen.c` | startup and rescue: we do not touch them |
| `lib/image.c`, `lib/text.c` | they contain the stb libraries, written in C |
| `lib/french.c` | a table, read by `tools/check-french` |
| `lib/waveform_track.c`, `lib/waveform_once.c` | ink tables |
| `third_party/` | other people's libraries |

These files still use `lib/`, so the `.h` files they include stay too.
`bootmenu` uses `ui`, `touch`, `timing`… After a change there, open it in the emulator before `tools/kobo push`: `./run.sh apps/bootmenu.c`.

## 5. What has been checked

- The apps build with Zig 0.17.1, for the computer and the reader.
- An app that mixes `.c` and `.zig` files works, and an overflow stops it with a message.
- `cpu.zig` works on a real reader: `boost` goes to 1, then back to 0.
- `std.c.timespec` and `std.c.nanosleep` give the right time on an emulated ARM.
