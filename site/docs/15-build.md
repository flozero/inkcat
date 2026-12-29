# Build and emulator
Run Inkcat in a window on Linux, and change it.

## Try it without a reader

[kobo-emulator](https://github.com/flozero/kobo-emulator) shows a Libra Colour in a window, with its e-ink screen, its touch and its buttons. It needs Linux on x86-64, a recent C compiler (GCC 15 or clang 19, for `#embed`), `make`, `pkg-config`, zlib and SDL3. Put both folders side by side:

```
git clone https://github.com/flozero/kobo-emulator
git clone https://github.com/flozero/inkcat
cd inkcat
./run.sh apps/home
```

The mouse is the finger. The arrow keys are the page buttons, `End` is the power button, and `P` turns the mouse into a pen.

Each time you save a file, the app is built again and restarts in the same window.

To have something to read, put books in `build/Books` and series in `build/Mangas`.

## Build

```
make
make kobo
```

`make` builds for the computer, in `build/bin`. `make kobo` builds for the reader with zig, in `build/kobo/bin`.

## On your reader, over SSH

To copy your own build to the reader, you need SSH. Open it in **Settings → SSH** and choose a password, then [give the reader the name `kobo` and copy your key](/docs/install/linux/#by-hand-without-the-installer):

```
tools/kobo install-boot
tools/kobo shell reboot
```

> SSH gives full control of the reader. Open it at home only, and close it when you are done.

## While you work

| | |
|---|---|
| `tools/kobo run` | Build, copy, and restart the home screen |
| `tools/kobo run apps/mangas` | Build, copy, and start one app |
| `tools/kobo stop` | Stop that app: the home screen comes back |
| `tools/kobo log` | What the app wrote |
| `tools/kobo screenshot` | A picture of the screen |

With `--emu`, `screenshot`, `tap`, `swipe` and `press` drive the emulator instead.

## With an AI agent

Open SSH as above, with a key, and start the agent in the `inkcat` folder. It can change the code and use the commands above, on the reader or first in the emulator, with `--emu`. USB is not enough: over USB, the reader is only a drive.

## The code

| | |
|---|---|
| `apps/` | One program for each app |
| `lib/` | What they share: the interface, the display, Wi-Fi, sleep |
| `tools/` | The startup scripts, the updates, the camera bench |
| `site/static/install/` | The installer, a web page |
| `installer/` | The installer as an app, in Go, and what finishes the installation on the reader |
| `server/` | The optional server |
| `site/` | This site |

Inkcat is written in C. How it works is in the [detailed notes](https://github.com/flozero/inkcat/blob/main/docs/fonctionnement.md). The comments in the code are in French.
