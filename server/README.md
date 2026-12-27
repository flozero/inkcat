# Mangas server (Cloudflare Worker)

A small replacement for Suwayomi-Server, for the Kobo Mangas app. It speaks the part of the
Suwayomi GraphQL API that `apps/mangas/suwayomi.c` uses, so the Kobo works unchanged:

- `POST /api/graphql`: `sources`, `source`, `manga` (with `chapters`), `chapter`,
  `fetchSourceManga` (POPULAR, LATEST, SEARCH, with pages, and a `genre`), `fetchMangaAndChapters`,
  `fetchManga`, `fetchChapters`, `fetchChapterPages`
- `GET /api/v1/manga/<id>/thumbnail` and `GET /api/v1/chapter/<id>/page/<n>` (or Suwayomi's
  `/api/v1/manga/<id>/chapter/<sourceOrder>/page/<n>`): images, from the cloud (below) or the source
- `/api/backups`: the backups of the eReaders (below)
- `/api/media`: books and audiobooks, their search and their cloud (below)

- `GET /update/release` and `GET /update/files/<sha256>`: the published kobo-os updates. They are static files of a
  second Worker, `kobo-releases` (`releases/`), which has no public address: this one calls it through the `RELEASES`
  service binding. Published by `tools/release` only, so deploying this Worker never drops them.

Everything needs HTTP Basic auth (`AUTH_USER` / `AUTH_PASSWORD`). D1 only maps
(source, site key) to the integer ids of series and chapters, plus the page addresses of a
chapter for a few minutes, what the cloud holds, and the backups. No library or reading progress: the Kobo keeps them.

Sources: MangaDex in French and in English (one source per language), via its public API. Add your own in
`src/sources/extra.js`.

A cron (`src/cron.js`) checks every 6 hours that each source still works (a list, a series, its
chapters, a chapter's pages, one image) and twice an hour fetches new chapters for the followed series,
10 at a time, the oldest check first (480 checks a day). The Kobo shows "Broken" next to a failing source and
unread badges for new chapters. Several Kobos can share the server: a series is followed as long as one of them
had it in its library in the last 30 days.
Test it locally: `npx wrangler dev --test-scheduled`, then open `/__scheduled?cron=0+*/6+*+*+*`.

## Backups

Each eReader sends its own data once a day (`lib/backup.c`): a zip, in base64, cut into 1 MiB chunks (a D1 row holds
2 MB at most). The last 7 of each device are kept (`src/backups.js`), 50 MB each at most.

| | |
|---|---|
| `GET /api/backups` | the list, newest first |
| `POST /api/backups` | `{ device, name, hash, size }`: starts one, returns `{ id }` |
| `PUT /api/backups/<id>/<n>` | chunk `n`, from 0 |
| `POST /api/backups/<id>/done` | checks that every chunk is there; only then does it count, and the oldest go |
| `GET /api/backups/<id>/<n>` | reads a chunk back |

An upload cut in the middle is never listed and deletes nothing; the next one from that device removes it.

## Cloud (R2)

`src/cloud.js`. The chapters a Kobo asks to keep (`saveToCloud`), and only those, are stored in the R2 bucket
`kobo-mangas`; reading or downloading one does not store it. Once all the pages of a chapter are there, it is saved: its pages, its place in the chapter list and the cover no longer need the
site. Shared by every Kobo that uses the server (no accounts). Only whole images are stored (status, length,
JPEG/PNG/WebP content, end of file).

- GraphQL: `cloud { bytes maxBytes waiting series { chapters bytes manga { … } } }`, `saveToCloud(chapters)`,
  `removeFromCloud(id, chapters)` (no `chapters`: the whole series), and `isDownloaded` and `cloudWaiting` on a
  chapter. `syncCloud` only answers the apps from before December 27, 2026.
- Every minute the cron takes about 40 pages of the chapters asked for (a Worker is limited to 50 requests; half
  for MangaDex, which wants a report per image). A page a Kobo reads meanwhile is stored on the way. A failing
  chapter is retried later and later, then dropped after about 6 days.
- Cap: at 8 GB (`MAX_BYTES`) no new chapter is stored; reading and downloading go on as before, and the Kobo says
  "Full". The R2 free tier is 10 GB, 1 million writes and 10 million reads a month, free egress and deletes
  (December 2026), shared with any other bucket of the account.
- A removed chapter only comes back if a Kobo asks for it again.

First time, in this order:

1. Cloudflare dashboard > R2: enable it (a checkout, $0 within the free tier).
2. My Profile > API Tokens > the token of `CLOUDFLARE_API_TOKEN` > Edit: add Account > Workers R2 Storage > Edit.
   `wrangler deploy` then creates the bucket itself. Without this permission, create it by hand:
   `npx wrangler r2 bucket create kobo-mangas`.
3. Deploy the Worker (below), then update the app on the Kobos.

If the Worker is deployed before R2 is enabled, the deploy fails and the previous Worker keeps running (the
migration only adds tables and columns). A new app with the old Worker only shows the chapters the server already
knows, and its Cloud view shows an error: Worker first.

## Books and audiobooks

`src/media.js`; the catalogs are in `src/catalog.js`: Project Gutenberg (its OPDS search) and LibriVox (archive.org). What a
Kobo asks to keep goes to the same bucket (`media/<id>/<n>`) and counts in the same space as the chapters. The cron takes the
files one by one, before the chapters; a Kobo can also send its own files (100 MB each at most, the limit of a Worker).

| Request | |
|---|---|
| `GET /api/media/search?kind&q&lang&page` | `{ items, more }`; no `q`: the most popular. `kind`: `book` or `audio`; `lang`: `en` or `fr` |
| `GET /api/media/cloud?kind` | `{ items, bytes, maxBytes }` |
| `GET /api/media/files?kind&source&key&title&author` | `{ folder, files }`: what to download, from the cloud if it is there |
| `POST /api/media/save`, `/remove` | `{ kind, source, key, title, author, detail }` |
| `PUT /api/media/upload?kind&key&title&author&folder&name&n&count` | file `n` of `count`, from 0 |
| `GET /api/media/<id>/<n>` | a file of the cloud |

## Run locally

```sh
cd server
npm install
cp .dev.vars.example .dev.vars        # then pick a password
npx wrangler d1 migrations apply kobo-mangas --local
npx wrangler dev --port 8799           # with the updates: mkdir -p releases/public, and add
                                       # -c wrangler.toml -c releases/wrangler.toml
```

On the Kobo (or the emulator), Mangas > Suwayomi address: `http://kobo:<password>@<pc-ip>:8799`.

## Deploy

```sh
cd server
npm install
npx wrangler login
npx wrangler d1 create kobo-mangas     # copy the database_id it prints into wrangler.toml
npx wrangler d1 migrations apply kobo-mangas --remote
npx wrangler r2 bucket create kobo-mangas   # R2 must be enabled first, see Cloud
npx wrangler secret put AUTH_USER       # kobo
npx wrangler secret put AUTH_PASSWORD   # a long random password
mkdir -p releases/public && npx wrangler deploy -c releases/wrangler.toml   # once, before the first deploy: the binding needs it
npx wrangler deploy                     # prints https://kobo-mangas.<account>.workers.dev
```

Then on the Kobo, Mangas > Suwayomi address: `https://kobo:<password>@kobo-mangas.<account>.workers.dev`.

The series ids are not the ones of the Suwayomi on the PC: series added to the Kobo library
from that server must be found again through the Worker.

## Adding a source

1. Write `src/sources/<name>.js` that exports a source object (or an array of them, one per
   language). The interface is described at the top of `src/sources/index.js`:
   `id` (a string of digits, unique, never changed), `name`, `lang`, `nsfw`, `supportsLatest`,
   `popular(page)`, `latest(page)`, `search(query, page)`, `manga(key)`, `chapters(key)`,
   `pages(chapterKey)`, and optionally `genre(name, page, { latest, query })` (the source then shows in Discover), `pagesTtl`, `thumbnailHeaders`, `report`.
   Pages start at 1. `pages()` returns `[{ url, headers? }]`; the headers (a Referer for
   example) are sent when the Worker fetches the image.
2. Add it to the array in `src/sources/extra.js`.

Use `getJson` and `spacing` from `src/http.js` to cache answers and respect the site's rate
limits. Mind the Workers limits: one GraphQL call makes at most a few requests to the site.

## MangaDex from Cloudflare

MangaDex asks for a real `User-Agent` (sent: `kobo-os/1.0`) and no `Via` header (a Worker
`fetch` adds none). Its limits are per IP (5 requests/s, 40/min on `/at-home`); a Worker leaves
from Cloudflare IPs shared with others, so a `429` (too many requests) can happen even when
reading alone. The Worker caches lists (10 min), details (1 h), chapter lists (5 min) and the
page addresses of a chapter (10 min) to stay well below them.
