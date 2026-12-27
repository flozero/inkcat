# Display modes
Best and Fast, and what they do to the ink.

![The control centre, with the light, the warmth, the display and the colour](control)

Touch the sliders in the status bar to change the mode. It applies to every app. Inkcat starts with **Best** and **Auto**.

| | Best | Fast |
|---|---|---|
| Each dot | One of sixteen greys | Black or white |
| When you turn a page | No flash | No flash, then a second pass one second later |
| Traces of the page before | Almost none | A few |
| Menus | Slower | Faster |

![A face made of black and white dots, in Fast](fast) ![The same face in greys, in Best](best)

The same part of a book cover: Fast on the left, Best on the right.

## How Best works

An e-ink dot is full of black and white particles. The screen pushes them up or down, in very short steps. To show a grey, it has to stop them halfway.

Usually, the screen picks its steps from a table: from this grey to that grey. Some modes send every dot through black and white first, and you see a flash.

Best follows each dot of the screen instead. It keeps an estimate of the shade each dot really has, and of the pushes it already got. For each new page, it sends every dot straight to its new shade, in one pass of 12 steps at most.

To learn what a push does, a camera filmed the screen of a reader while it received test sequences. The tools are in the [repository](https://github.com/flozero/inkcat/tree/main/tools/ink).

## When you still see a flash

Best leaves a very faint trace, and pushes add up over time. Inkcat clears them with a normal flash when you open an app, come back to the home screen, or start a new chapter. You can also touch the round arrow in the status bar.

## Colour

A colour filter sits in front of the dots: each one shows only red, green or blue.

| | |
|---|---|
| Auto | Colour for the images that have some, black and white for the others |
| Black & white | Always greys, at the full sharpness of the screen: 300 dots per inch |
| Colour | Always colour |
