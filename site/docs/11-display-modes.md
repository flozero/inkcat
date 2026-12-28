# The display
Sixteen greys, no flash, and colour.

![The control centre, with the light, the warmth and the colour](control)

Inkcat shows every app the same way: one of sixteen greys for each dot, without a flash. There is no fast mode to choose: it would not turn the page faster.

![A face made of black and white dots](fast) ![The same face in greys](best)

The same part of a book cover: with black and white dots only, as fast e-ink modes draw it, and in Inkcat.

## How it works

An e-ink dot is full of black and white particles, and the screen pushes them up or down. Usually it goes through black and white first, and you see a flash.

Inkcat follows each dot instead: it knows the shade the dot has, and pushes it straight to the new one. The pushes were learned by filming a screen with a camera. The tools are in the [repository](https://github.com/flozero/inkcat/tree/main/tools/ink).

When you turn a page of a manga, a second pass comes 0.2 seconds later. It only touches the dots that are not quite right yet, so you do not see it.

## When you still see a flash

Very faint traces can stay. Inkcat clears them with a flash when you open an app, come back to the home screen, or start a new chapter. You can also touch the round arrow in the status bar.

## Colour

A colour filter sits in front of the dots: each one shows only red, green or blue. Touch the sliders in the status bar to choose. It applies to every app.

| | |
|---|---|
| Auto | Colour for the images that have some, black and white for the others |
| Black & white | Always greys, at the full sharpness of the screen: 300 dots per inch |
| Colour | Always colour |
