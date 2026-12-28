# Updates
With the installer, or over Wi-Fi with your own server.

What is new in each version: the [changelog](/changelog/).

## With the installer

Open the [installer](/install/), connect the reader and choose a version. Older versions are there too. Your books and your data do not change.

## Over Wi-Fi

With a [server](/docs/server/), you can publish your own versions once, and all your readers get them. You need the code, Linux and SSH: see [Build and emulator](/docs/build/). The first time, make your own key and put it on each reader:

```
tools/release key
git commit -am "My update key"
tools/kobo install-boot
tools/kobo shell reboot
```

Keep a copy of the private key: without it, your readers accept no more updates over Wi-Fi. Then publish from the `main` branch of your own copy of the repository, once it is pushed:

```
tools/release publish "Books open faster; New game" --first
```

Without `--first`, a version is a beta: only the readers with **Beta versions** on get it. Once you like it, `tools/release promote` gives the same files to all the others.

A reader that you set up from a computer does not update by itself the first time. Open **Settings → Version**, touch **Check now**, then **Install**. After that, the reader looks for a new version once an hour and shows “Update available” on the home screen.

## Beta versions

To get the new things first, turn on **Beta versions** in **Settings → Version**. The installer shows them too, marked “beta”. When you turn it off, the reader keeps its version until a newer stable one.

## If a version does not work

- The installer and the reader check the signature of each version, and refuse the ones that are changed or not signed.
- An update keeps the version before. **Settings → Version** goes back to it.
- If the new version crashes three times, a menu says so at startup and the version before comes back.
