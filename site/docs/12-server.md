# Server
Optional, and yours: you host it yourself.

Inkcat works without a server. If you add one, all your readers can share it.

| | |
|---|---|
| Backups | Once a day, if something changed. The last 7 of each reader are kept |
| Free books and audiobooks | **Discover** searches Project Gutenberg and LibriVox |
| Cloud | Chapters, books and audiobooks that you choose to keep, up to 8 GB |
| New manga chapters | Looked for twice an hour, for the series you follow |
| Books read aloud | An English voice, from Cloudflare's Workers AI |
| Updates | The versions you publish, over [Wi-Fi](/docs/updates/) |

A backup has your libraries, your progress, your highlights, your notebooks and your settings. It does not have the books and the manga themselves.

> The cloud has no accounts: every reader that uses your server sees the same one.

## What you need

- A host. Cloudflare is the one supported today, so you need an account there. The free tier is enough for normal use, but Cloudflare asks you to turn on R2, its storage, with a checkout at $0.
- Node.js on your computer.

## Set it up

First turn on R2 in the Cloudflare dashboard. Then, in the `inkcat` folder:

```
cd server
npm install
npx wrangler login
npx wrangler d1 create kobo-mangas
```

Copy the `database_id` it prints into `wrangler.toml`. Then:

```
npx wrangler d1 migrations apply kobo-mangas --remote
npx wrangler r2 bucket create kobo-mangas
npx wrangler secret put AUTH_USER
npx wrangler secret put AUTH_PASSWORD
mkdir -p releases/public
npx wrangler deploy -c releases/wrangler.toml
npx wrangler deploy
```

Use `kobo` for the user, and a long random password. The last command prints the address of your server.

## Connect the reader

In **Settings → Server**, type the address with the user and the password in it:

```
https://kobo:PASSWORD@kobo-mangas.ACCOUNT.workers.dev
```

Inkcat then says “The server answers”.

## Manga sources

The server comes with MangaDex, in English and in French. You can write your own source in `src/sources/extra.js`: the [README of the server](https://github.com/flozero/inkcat/blob/main/server/README.md) explains how.

If you only want manga, you can give the address of a [Suwayomi](https://github.com/Suwayomi/Suwayomi-Server) server instead. The other features need the server of Inkcat.
