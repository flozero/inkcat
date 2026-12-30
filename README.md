# Inkcat

An interface for the **Kobo Libra Colour**, written in C. It replaces Nickel, Kobo's own interface, and
draws straight to the screen.

> **Read this first.** It changes the startup script of your reader, as root. If something goes wrong, the reader may not
> start any more, and a factory reset erases everything on it. Only the Kobo Libra Colour is supported.
> This project is not affiliated with Rakuten Kobo.

## What it does

| | |
|---|---|
| **Books** | EPUB, PDF (its own pages, or the text at your size), MOBI, FB2: text size, search, highlights and notes with the pen, English-French dictionary |
| **Words** | the words you looked up, to review |
| **Manga** | MangaDex, a [Suwayomi](https://github.com/Suwayomi/Suwayomi-Server) server, or your own files; downloads to read offline |
| **Audio** | audiobooks over Bluetooth, sleep timer |
| **Drawing** | notebooks for the pen |
| **Games** | seven games for two |
| **Files** | the reader's files, Google Drive, WebDAV drives (Nextcloud, NAS), files sent from a phone |
| **Weather**, **Calendar**, **Timer** | events with reminders, on the home and sleep screens |

Inkcat drives every dot of the colour screen with its own sequences, learned with a camera
([tools/ink](tools/ink)): sixteen greys, no flash between pages.

Books bought from Kobo (DRM) cannot be opened.

## Try it without a reader

With [kobo-emulator](https://github.com/flozero/kobo-emulator) cloned next to this folder, on Linux:

```sh
./run.sh apps/home
```

## Install

Plug in the reader and open the [installer](https://inkcat.app/install/) in Chrome or Edge: it is a web page, with nothing
to download. There is [an app](https://inkcat.app/docs/install/#with-the-app) for the other browsers. It also changes the version, brings Kobo's interface
back, or removes Inkcat.

By hand, from the code ([guide](https://inkcat.app/docs/install/linux/#by-hand-without-the-installer)), you need Linux, [zig](https://ziglang.org) 0.17, and SSH access as root to the reader (a host named `kobo` in `~/.ssh/config`).

```sh
tools/kobo install-boot     # build, copy, and start on Inkcat from now on
tools/kobo shell reboot
```

Back to Kobo's interface: `tools/kobo nickel` (your files and books are still there), or `tools/kobo uninstall-boot`
to put the original startup script back.

## The server (optional)

Everything above works without it. [server/](server) runs on the free tier of Cloudflare, on your own account, and adds:
backups, search and download of free books and audiobooks (Project Gutenberg, LibriVox), a cloud shared by your readers,
new manga chapters, books read aloud, and updates over Wi-Fi. Its address goes in Settings → Server.

## How it works

Start with [docs/architecture.md](docs/architecture.md): the map of the project, and the order to read the code in. The details are in
[docs/fonctionnement.md](docs/fonctionnement.md). The comments in the code are in French.

## Licence

[AGPL-3.0](LICENSE). The libraries in `third_party/`, the fonts and the dictionary keep their own licences, next to them.
