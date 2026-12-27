# Manga
A library, a page for each series, and a reader for pages or long strips.

![A manga page](manga-page) ![The page of a series, with its chapters](series)

## Where the chapters come from

| | |
|---|---|
| MangaDex | In English or in French. Nothing to set up |
| Suwayomi | Your own [Suwayomi](https://github.com/Suwayomi/Suwayomi-Server) server. Put its address in Settings → Server |
| Your files | On the reader, in the `Mangas` folder |

For your files, make one folder for the series, then one folder of images or one `.cbz` for each chapter:

```
Mangas/My series/Chapter 1/01.jpg
Mangas/My series/Chapter 2.cbz
```

Images can be JPEG, PNG or WebP. An image named `cover.jpg` in the folder of the series is its cover.

## While you read

- The page buttons turn the pages. Hold the screen to open the menu.
- Double tap a speech bubble to zoom on it, and drag to move. Double tap again to zoom out.
- Each series keeps its direction, horizontal (one page at a time) or vertical (a long strip), and its fit: the whole page, or the full width.
- After the last page, a screen shows the next chapter. The forward button opens it.

## Read without Wi-Fi

On the page of a series, touch the arrow next to a chapter to keep it on the reader. The arrow at the top does it for many chapters at once. Downloads go on when you leave the app, and stop when less than 500 MB is free.

While you read, Inkcat also gets the chapter you opened and the next one. When both are there, it turns Wi-Fi off to save the battery, and turns it on again for the next chapter.

## New chapters

For the series that come from your server, Inkcat looks for new chapters once a day, shows them on the home screen and downloads them. To keep only the notice, see [Settings](/docs/settings/).
