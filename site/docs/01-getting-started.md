# Getting started
What Inkcat is, and how to move around in it.

Inkcat is an interface for the Kobo Libra Colour. It starts in place of Kobo's own interface, which is called Nickel, and draws straight to the screen. Your books stay where they are, and you can go back to Nickel.

![The home screen](home) ![The Reading screen, with the reading time of the week](reading)

## Before anything else

> **Only the Kobo Libra Colour is supported.** Inkcat changes the startup script of the reader, as root. If something goes wrong, the reader may not start any more, and a factory reset erases everything on it. Copy your books first.

You can try Inkcat without a reader: it runs in an [emulator](/docs/build/) on Linux. When you are ready, the [installer](/docs/install/) does the rest.

## The home screen

- At the top, the weather. Touch it to choose your city, or °C and °F.
- Then the apps. **Reading** opens Manga, Books, Audio and Words, with your reading time.
- Below, the book or manga you were reading, and up to three series with new chapters.

You can hide the apps you don't use in [Settings](/docs/settings/).

## Touch and buttons

| | |
|---|---|
| Page buttons | Turn the pages, in every app. The screen itself does not turn pages |
| Hold, while reading | The menu: size of the text, contents, zoom |
| Double tap, while reading | Zoom in where you touch, then zoom out |
| Power button | Sleep. Any button wakes the reader |
| Power button, held 2 seconds | Restart or power off |
| Power button, pressed twice quickly | Back to the home screen, even if an app is stuck |

## The status bar

It is at the top of every screen. While you read, it comes with the menu.

- The time: the date, [Calendar and Timer](/docs/weather-calendar-timer/).
- The house: back to the home screen.
- The sliders: light, warmth and [display mode](/docs/display-modes/).
- Bluetooth and Wi-Fi.
- The round arrow: redraw the screen with a flash, to clear any trace.
- A small terminal, only when a computer is connected over SSH. If it is not you, [close SSH](/docs/build/).

## Sleep

The reader sleeps when you press the power button, or after 5 minutes without a touch. It shows the time, the date, the weather and a cat.
