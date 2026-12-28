#!/usr/bin/env python3
"""Les images de la page « Gestures » : la Kobo dessinée autour d'une capture, et où toucher (static/shots/touch-*.png).

    site/tools/gestures.py        après screenshots.sh ; il faut rsvg-convert, ImageMagick et Noto Sans
"""
import base64
import subprocess
from pathlib import Path

SHOTS = Path(__file__).resolve().parent.parent / "static/shots"
ORANGE = "#ff8a1f"
# La Libra Colour : 144,6 × 161 mm, un écran de 107 × 142 mm. Une capture fait 840 points de large.
MM = 840 / 107
WIDTH, HEIGHT = 144.6 * MM, 161 * MM
SCREEN_X, SCREEN_Y, SCREEN_WIDTH, SCREEN_HEIGHT = 8 * MM, 9.5 * MM, 840, 1116
BUTTON_X = 131 * MM  # la tranche à droite, et ses deux boutons
BUTTONS = 54 * MM, 84 * MM
POWER = 22 * MM, 22 * MM  # au dos, vu de dos : la tranche est alors à gauche
MARGIN = 24


def touch(x, y, label, twice=False):
    """Un doigt en (x, y) de la capture, et un mot dessous (au-dessus, en bas de l'écran). Le milieu reste vide : on voit l'icône."""
    under = 78 + 32 * twice if y < 1000 else -124
    x, y = x + SCREEN_X, y + SCREEN_Y
    return (ring(x, y, 82) if twice else "") + ring(x, y, 50) + chip(x, y + under, label)


def ring(x, y, radius):
    return (f'<circle cx="{x}" cy="{y}" r="{radius}" fill="none" stroke="#000" stroke-width="20"/>'
            f'<circle cx="{x}" cy="{y}" r="{radius}" fill="none" stroke="{ORANGE}" stroke-width="12"/>')


def chip(x, y, text):
    width = 27 * len(text) + 50 if len(text) > 1 else 60
    x = min(max(x, width / 2 + 10), WIDTH - width / 2 - 10)
    return (f'<rect x="{x - width / 2}" y="{y - 10}" width="{width}" height="68" rx="34" stroke="#fff" stroke-width="6"/>'
            f'<text x="{x}" y="{y + 39}" fill="#fff" font-size="44" text-anchor="middle">{text}</text>')


def arrow(x, y, length):
    """Un glissé vers la droite."""
    x, y = x + SCREEN_X, y + SCREEN_Y
    line = f"M{x + 70} {y}h{length}m-40 -40l40 40l-40 40"
    return "".join(f'<path d="{line}" fill="none" stroke="{color}" stroke-width="{size}" stroke-linecap="round" stroke-linejoin="round"/>'
                   for color, size in (("#000", 28), (ORANGE, 18)))


def front(shot, marks, buttons="#fff"):
    data = base64.b64encode((SHOTS / f"{shot}.png").read_bytes()).decode()
    pills = "".join(f'<rect x="{BUTTON_X - 22}" y="{y}" width="44" height="{24 * MM}" rx="22" fill="{buttons}" stroke="#000" stroke-width="6"/>'
                    for y in BUTTONS)
    return (f'<image x="{SCREEN_X}" y="{SCREEN_Y}" width="{SCREEN_WIDTH}" height="{SCREEN_HEIGHT}" href="data:image/png;base64,{data}"/>'
            f'<rect x="{SCREEN_X}" y="{SCREEN_Y}" width="{SCREEN_WIDTH}" height="{SCREEN_HEIGHT}" fill="none" stroke="#000" stroke-width="4"/>{pills}{marks}')


def back():
    x, y = POWER
    return (f'<path d="M{34 * MM} 0V{HEIGHT}" stroke="#000" stroke-width="4"/><circle cx="{x}" cy="{y}" r="34" fill="{ORANGE}" stroke="#000" stroke-width="8"/>'
            f'{ring(x, y, 78)}<text x="{WIDTH / 2 + 80}" y="{HEIGHT / 2}" font-size="56" text-anchor="middle">The back of the Kobo</text>')


def pen():
    """Le bouton du stylet, à deux moitiés."""
    def half(y, color, text):
        return (f'<rect x="250" y="{y}" width="70" height="170" rx="35" fill="{color}" stroke="#000" stroke-width="8"/>'
                f'<path d="M330 {y + 85}h130" stroke="#000" stroke-width="6"/><text x="490" y="{y + 101}" font-size="52">{text}</text>')

    return ('<path d="M200 90a85 85 0 0 1 170 0V1010L285 1190L200 1010Z" fill="#fff" stroke="#000" stroke-width="10" stroke-linejoin="round"/>'
            '<path d="M200 1010H370M262 1140L285 1190L308 1140Z" stroke="#000" stroke-width="8"/>'
            + half(560, ORANGE, "Top half: erase") + half(750, "#fff", "Bottom half: highlight"))


def save(name, body, frame=True):
    case = f'<rect width="{WIDTH}" height="{HEIGHT}" rx="{7 * MM}" fill="#fff" stroke="#000" stroke-width="10"/>' if frame else ""
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{-MARGIN} {-MARGIN} {WIDTH + 2 * MARGIN} {HEIGHT + 2 * MARGIN}" '
           f'font-family="Noto Sans" font-weight="700">{case}{body}</svg>')
    drawn = subprocess.run(["rsvg-convert", "-w", "840", "-b", "white"], input=svg.encode(), check=True, stdout=subprocess.PIPE)
    subprocess.run(["magick", "-", "-strip", "-colors", "256", SHOTS / f"touch-{name}.png"], input=drawn.stdout, check=True)


ICONS = [(66, 1), (415, 2), (484, 3), (552, 4), (622, 5), (691, 6), (771, 7)]  # la barre d'état : où est chaque icône

save("home", front("settings", touch(415, 35, "Home")))
save("back", front("settings", touch(56, 114, "Back")))
save("menu", front("page", touch(420, 1050, "Hold")))
save("leave", front("page-menu", touch(415, 35, "Home")))
save("buttons", front("page", "", ORANGE))
save("zoom", front("manga-page", touch(246, 140, "Tap twice", twice=True)))
save("move", front("manga-page", touch(300, 600, "Drag") + arrow(300, 600, 260)))
save("word", front("dictionary", touch(372, 581, "Hold")))
save("status", front("settings", "".join(chip(x + SCREEN_X, SCREEN_Y + 82, str(n)) for x, n in ICONS)))
save("power", back())
save("pen", pen(), frame=False)
