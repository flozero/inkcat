# Install
Choose your computer. It takes about five minutes.

:::tabs

> **Copy your books and your notes somewhere else first.** Inkcat changes how your reader starts. If something goes wrong, the last way out is a factory reset, which erases everything on it.

## What you need

- A Kobo Libra Colour. The installer refuses any other reader.
- Its USB cable.
- Kobo's first setup, already done.
- A battery above half, to be safe.

:::linux

## With the app

It works on every Linux system. Download [the installer](/releases/inkcat-installer-linux), then run it. It opens a page in your browser:

```
cd ~/Downloads
chmod +x inkcat-installer-linux
./inkcat-installer-linux
```

![The installer, waiting for a reader](installer-app) ![The installer, with a reader connected](installer-ready)

1. Plug the reader into the computer. On the reader, touch **Connect**. If the installer does not find it, open it once in your file manager.
2. Click **Install Inkcat**, and wait for “Now, eject the Kobo”.
3. Eject the reader in your file manager, then unplug it.

:::windows mac

## Install

:::linux

## With the web page

Nothing to download, with Chrome or Chromium. It works when your system puts USB drives in `/media`, like Ubuntu and Debian. Arch and Fedora put them in `/run/media`, and the browser says “Can't open this folder”: use the app.

1. Plug the reader into the computer. On the reader, touch **Connect**.
2. Open the [installer](/install/), click **Choose the Kobo**, and choose the drive **KOBOeReader**.
3. The rest is the same as with the app.

:::windows mac

![The installer, waiting for a reader](installer-connect) ![The installer, with a reader connected](installer-ready)

1. Plug the reader into the computer. On the reader, touch **Connect**.
2. Open the [installer](/install/) in Chrome or Edge, and click **Choose the Kobo**.
3. Choose the drive **KOBOeReader**, and let the browser edit it.
4. Click **Install Inkcat**, and wait for “Now, eject the Kobo”.
:::windows
5. In File Explorer, right-click **KOBOeReader**, then **Eject**. Unplug the reader.
:::mac
5. In the Finder, click the eject sign next to **KOBOeReader**. Unplug the reader.

:::windows mac linux

## Then, wait

The reader restarts on its own, a few times. A black screen with a crossed-out power sign and three dots is normal: do not turn it off. After about two minutes, the home screen of Inkcat is there.

- **It does not restart?** Hold the power button to turn it off, then on again.
- **No Wi-Fi?** Touch its icon at the top and choose your network again.

:::windows

## With the app

If you use Firefox, or if the web page does not work. Download [the installer for Windows](/releases/inkcat-installer-windows.exe) and open it. It has no paid certificate from Microsoft, so Windows says it “protected your PC”: click **More info**, then **Run anyway**.

It opens a page in your browser and finds the reader on its own. The steps are the same.

:::mac

## With the app

If you use Safari or Firefox, or if the web page does not work. Download [the installer for Mac](/releases/inkcat-installer-mac.zip), unzip it and open it once. It has no paid certificate from Apple, so the Mac refuses it. Then, in **System Settings → Privacy & Security**, choose **Open Anyway**.

It opens a page in your browser and finds the reader on its own. The steps are the same.

:::windows mac linux

## Update, or change version

Connect the reader again. On Inkcat, touch the USB icon in the status bar, then **Data**. Choose another version in the installer, then **Install this version**. Your books, your progress and your settings stay.

The version before is kept on the reader. If the new one does not work, the reader comes back to it. See [Updates](/docs/updates/).

## Go back to Kobo's interface

Connect the reader, and open the installer:

| | |
|---|---|
| **Use Kobo's interface** | The reader starts on Kobo's interface, and Inkcat stays, ready to come back |
| **Remove Inkcat** | Inkcat goes. Your books stay, and your progress and notes are kept in case you come back |

Then eject the reader and restart it.

## Updates from Kobo

As long as Inkcat is there, Kobo's own updates do not install. To get one, choose **Remove Inkcat**, let the reader update, then install Inkcat again.

## If something goes wrong

- **Unplugged too early.** The reader starts on what it had before, or on Kobo's interface. Connect it again and start over. Always eject it first: a computer can still be writing for almost a minute.
- **Inkcat does not start.** The reader goes back to Kobo's interface on its own. Connect it: the installer says what happened.
- **The screen stays white.** Wait five minutes, then hold the power button to turn it off, and turn it on again. If it is still white, the last way out is [Kobo's factory reset](https://help.kobo.com/hc/en-us/articles/18259230340887-Manual-reset-Kobo-Libra-Colour), which erases everything. Then install Inkcat again.
- **The computer does not see the reader.** Touch **Connect** on it. Try another cable: some only charge.
- **An app is stuck.** Press the power button twice, quickly: the home screen comes back.
- **A black screen with a warning sign and a round arrow.** [Do not touch the screen](#the-black-screen-with-a-round-arrow).

## The black screen with a round arrow

![A drawing of the black screen: a reader with a warning sign, and a box with a round arrow under it](factory-reset)

> **Do not touch the screen.** The box with the round arrow is Kobo's factory reset: it erases everything on the reader. Nothing is erased as long as you do not touch it.

You can see it after you put Kobo's startup script back by hand. To leave it:

1. Hold **only the power button** until the reader turns off, then release it.
2. Do not hold a page button at the same time: together, they start the factory reset.
3. Turn it on again with a short press.

:::linux

## By hand, without the installer

Build it yourself and copy it over Wi-Fi. You need `git`, `make` and [zig](https://ziglang.org) 0.16. The reader must be on Kobo's interface and connected to your Wi-Fi.

First, open the SSH access that Kobo put in the reader:

1. Plug the reader in, and touch **Connect**.
2. In its hidden folder `.kobo`, rename the file `ssh-disabled` to `ssh-enabled`.
3. Eject the reader and restart it. Find its IP address on your router.
4. Name it `kobo` in `~/.ssh/config`, with its own address:

```
Host kobo
    HostName 192.168.1.20
    User root
```

Run `ssh kobo` right away. The reader asks you to choose a password: until then, anyone on your Wi-Fi can connect. Then type `exit`.

Get the code, and copy your key to the reader so that you stop typing the password. If you have no key yet, run `ssh-keygen` first:

```
git clone https://github.com/flozero/inkcat
cd inkcat
tools/kobo allow-commands
ssh-copy-id kobo
```

Kobo's SSH ignores commands at first, and `allow-commands` changes that. Now build Inkcat, copy it, and restart the reader:

```
tools/kobo install-boot
tools/kobo shell reboot
```

`install-boot` keeps the original startup script next to the new one. If it says “rcS inconnu”, the startup script of your reader is not the one Inkcat was tested with: do not restart before you have looked at it.

| | |
|---|---|
| `git pull`, then `tools/kobo run` | Update |
| `tools/kobo nickel`, `tools/kobo os` | Restart on Kobo's interface, or on Inkcat |
| `tools/kobo uninstall-boot` | Put the original startup script back. Run `tools/kobo nickel` first |
| `tools/kobo log boot` | What happened at startup |

> SSH gives full control of the reader. When you do not need it any more, close it in **Settings → SSH**.

To change the code or use an AI agent, see [Build and emulator](/docs/build/).
