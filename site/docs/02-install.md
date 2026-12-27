# Install
With the installer, or by hand from a terminal.

> **Read this first.** Inkcat changes how your reader starts. If something goes wrong, it may not start any more, and the last way out is a factory reset, which erases everything on it. **Copy your books and your notes somewhere else first.**

## What you need

- A Kobo Libra Colour. The installer refuses any other reader.
- Its USB cable, and a computer with Windows, macOS or Linux. [By hand](#by-hand-without-the-installer), Linux only.
- Kobo's first setup, already done: Inkcat uses the same Wi-Fi.
- A battery above half, to be safe.

## 1. Open the installer

Download it for [Windows]({{download}}/inkcat-installer-windows.exe), [Mac]({{download}}/inkcat-installer-mac.zip) or [Linux]({{download}}/inkcat-installer-linux). There is nothing to set up: it is one file, and it shows a page in your browser.

It has no paid certificate from Microsoft or Apple yet, so your computer asks if you trust it:

| | |
|---|---|
| Windows | “Windows protected your PC”: **More info**, then **Run anyway** |
| Mac | Unzip it and open it once. Then, in **System Settings → Privacy & Security**, choose **Open Anyway** |
| Linux | `chmod +x inkcat-installer-linux`, then `./inkcat-installer-linux` |

## 2. Install

![The installer, waiting for a reader](installer-connect) ![The installer, with a reader connected](installer-ready)

1. Plug the reader into the computer. On the reader, touch **Connect**.
2. In the installer, choose a version. The latest is already chosen.
3. Touch **Install Inkcat**, and wait for “Now, eject the Kobo”.
4. Eject the reader from the computer, then unplug it.

The reader restarts on its own, a few times. After about two minutes, the home screen of Inkcat is there.

If it does not restart, hold the power button to turn it off, then on again.

## Update, or change version

Connect the reader again: on Inkcat, touch the cable that appears in the status bar, then **Data**. Choose another version in the installer, then **Install this version**. Your books, your progress and your settings stay.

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

- **Unplugged too early.** The reader still starts on what it had before. Connect it again and start over.
- **Inkcat does not start.** After a first installation, if the home screen does not hold, the reader goes back to Kobo's interface on its own. Connect it: the installer says what happened.
- **The installer does not see the reader.** Touch **Connect** on the reader. On Linux, open it once in your file manager.
- **An app is stuck.** Press the power button twice, quickly: the home screen comes back.
- **The reader offers a factory reset.** Do not touch its button unless you want to erase everything.

## By hand, without the installer

You can read the code, build it yourself and copy it over Wi-Fi. You need Linux, `git`, `make` and [zig](https://ziglang.org) 0.16. The reader must be on Kobo's interface and connected to your Wi-Fi.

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
| `tools/kobo uninstall-boot` | Put the original startup script back |
| `tools/kobo log boot` | What happened at startup |

> SSH gives full control of the reader. When you do not need it any more, rename the file back to `ssh-disabled` and restart.

The installer can open and close SSH too. To change the code or use an AI agent, see [Build and emulator](/docs/build/).
