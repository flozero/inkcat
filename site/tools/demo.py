#!/usr/bin/env python3
"""Fabrique les données de démonstration des captures (voir screenshots.sh) : des livres de Project Gutenberg,
trois mangas dessinés ici, des carnets, des mots, une météo, tout inventé.

  tools/demo.py DOSSIER LIVRES   DOSSIER : un build à part (bin, fonts…) ; LIVRES : où garder les EPUB téléchargés
"""
import json
import math
import random
import subprocess
import sys
import time
import urllib.request
from datetime import date, datetime, timedelta
from pathlib import Path

from PIL import Image, ImageDraw

BOOKS = {  # le nom du fichier : son numéro chez Project Gutenberg
    "Alice's Adventures in Wonderland": 11, "The Adventures of Sherlock Holmes": 1661, "Frankenstein": 84,
    "Moby Dick": 2701, "The Time Machine": 35, "The Wonderful Wizard of Oz": 55,
}
NOW = int(time.time())
DAY = 86400


# --- Les dessins des mangas ------------------------------------------------------------------------------------

def cat(x, y, s, body, eye=None, flip=1):
    """Un chat assis, de face ; (x, y) : ses pattes ; s : l'échelle (1 : 215 de haut)."""
    face = "" if eye is None else (
        f'<circle cx="-17" cy="-140" r="6" fill="{eye}"/><circle cx="17" cy="-140" r="6" fill="{eye}"/>'
        f'<path d="M-5-126h10l-5 6z" fill="{eye}"/>'
        f'<path d="M-28-126l-34-6M-28-120l-34 4M28-126l34-6M28-120l34 4" stroke="{eye}" stroke-width="2.5"/>')
    return (f'<g transform="translate({x} {y}) scale({s * flip} {s})">'
            f'<path d="M52-8C120-6 128-70 96-92" fill="none" stroke="{body}" stroke-width="20" stroke-linecap="round"/>'
            f'<path d="M-62 0C-82-60-56-96-44-112C-58-140-54-170-48-182L-46-222L-16-194Q0-198 16-194L46-222L48-182'
            f'C54-170 58-140 44-112C56-96 82-60 62 0Z" fill="{body}"/>{face}</g>')


def lighthouse(x, y, s, wall, stripe, line, lamp):
    """Un phare ; (x, y) : son pied ; s : l'échelle (1 : 560 de haut)."""
    stripes = "".join(f'<path d="M{-70 + t * .075:.0f}-{t}h{140 - t * .15:.0f}l-6-70h{-128 + t * .15:.0f}z" fill="{stripe}"/>'
                      for t in (70, 210, 350))
    return (f'<g transform="translate({x} {y}) scale({s})" stroke="{line}" stroke-width="6" stroke-linejoin="round">'
            f'<path d="M-70 0L-38-430H38L70 0Z" fill="{wall}"/><g stroke="none">{stripes}</g>'
            f'<path d="M-70 0L-38-430H38L70 0Z" fill="none"/><path d="M-54-430h108v-16h-108z" fill="{wall}"/>'
            f'<path d="M-32-446v-66h64v66z" fill="{lamp}"/><path d="M0-446v-66" /><path d="M-44-512L0-560L44-512Z" fill="{stripe}"/></g>')


def waves(y, w, color, width, step=90, rows=4, gap=44):
    out = ""
    for row in range(rows):
        x0 = -step + (row % 2) * step // 2
        curve = "".join(f"q{step // 4}-22 {step // 2} 0t{step // 2} 0" for _ in range(w // step + 3))
        out += f'<path d="M{x0} {y + row * gap}{curve}" fill="none" stroke="{color}" stroke-width="{width}"/>'
    return out


def stars(seed, count, w, h, color):
    r = random.Random(seed)
    return "".join(f'<circle cx="{r.randrange(w)}" cy="{r.randrange(h)}" r="{r.choice((2, 3, 3, 5))}" fill="{color}"/>'
                   for _ in range(count))


def hills(w, h, colors, seed):
    r, out = random.Random(seed), ""
    for i, color in enumerate(colors):
        y = h * (.52 + .13 * i)
        a, b = r.randint(60, 150), r.randint(60, 150)
        out += f'<path d="M0 {y}C{w * .25} {y - a} {w * .4} {y - a} {w * .55} {y}S{w * .85} {y + b} {w} {y - 40}V{h}H0Z" fill="{color}"/>'
    return out


def rain(seed, count, w, h, color):
    r = random.Random(seed)
    return "".join(f'<path d="M{(x := r.randrange(w))} {(y := r.randrange(h))}l-14 60" stroke="{color}" stroke-width="3"/>'
                   for _ in range(count))


def title(lines, x, y, size, fill):
    return "".join(f'<text x="{x}" y="{y + i * size * 1.05}" font-size="{size}" font-weight="700" fill="{fill}">{t}</text>'
                   for i, t in enumerate(lines))


def tram(x, y, s, body, dark, window):
    windows = "".join(f'<rect x="{40 + i * 105}" y="-190" width="85" height="80" rx="8" fill="{window}"/>' for i in range(5))
    return (f'<g transform="translate({x} {y}) scale({s})"><path d="M300-240l-46-50 46-50M250-342h100" fill="none" stroke="{dark}" stroke-width="8"/>'
            f'<rect width="600" height="225" y="-235" rx="34" fill="{body}"/><rect y="-80" width="600" height="22" fill="{dark}"/>{windows}'
            f'<circle cx="130" cy="0" r="28" fill="{dark}"/><circle cx="470" cy="0" r="28" fill="{dark}"/></g>')


def svg(w, h, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" font-family="Noto Sans">'
            f'<defs><pattern id="dots" width="14" height="14" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">'
            f'<rect width="14" height="14" fill="#fff"/><circle cx="7" cy="7" r="3.4" fill="#000"/></pattern></defs>{body}</svg>')


def covers():
    w, h = 800, 1200
    yield "The Lighthouse Cat", svg(w, h, (
        f'<rect width="{w}" height="{h}" fill="#1d3f8f"/>{stars(4, 60, w, 640, "#ffe9a8")}'
        f'<path d="M505 398L-40 250V560Z" fill="#ffd34d"/>{lighthouse(540, 940, 1.02, "#fff", "#e0442e", "#111", "#ffd34d")}'
        f'<path d="M0 960Q300 860 800 930V1200H0Z" fill="#111"/>{waves(1040, w, "#5f8fe8", 9, rows=4)}'
        f'{cat(250, 945, 1.25, "#f08a24", "#111")}{title(["The Light-", "house Cat"], 50, 130, 96, "#fff")}'))
    yield "Night Tram", svg(w, h, (
        f'<rect width="{w}" height="{h}" fill="#0f6b62"/>'
        + "".join(f'<rect x="{x}" y="{y}" width="150" height="700" fill="#0a4741"/>'
                  + "".join(f'<rect x="{x + 24 + c * 42}" y="{y + 40 + line * 60}" width="22" height="32" fill="#ffd970"/>'
                            for line in range(6) for c in range(3) if (x // 10 + line * 5 + c * 7) % 4 == 0)
                  for x, y in ((0, 520), (170, 400), (350, 560), (520, 440), (690, 540)))
        + f'<rect y="1010" width="{w}" height="190" fill="#062b27"/>{tram(70, 1010, 1.1, "#e8552f", "#111", "#ffe9a8")}'
        f'{rain(2, 90, w, h, "#7fc4bb")}{title(["Night", "Tram"], 50, 160, 140, "#fff")}'))
    yield "Kite Season", svg(w, h, (
        f'<rect width="{w}" height="{h}" fill="#8fd0f5"/><circle cx="640" cy="330" r="90" fill="#fff4c2"/>'
        f'{hills(w, h, ("#7ccf6b", "#3fa34d", "#1f7a3a"), 5)}'
        f'<path d="M250 1010C330 860 300 700 470 560" fill="none" stroke="#111" stroke-width="4"/>'
        f'<path d="M470 400L570 480L470 640L370 480Z" fill="#e0442e"/><path d="M470 400V640M370 480H570" stroke="#111" stroke-width="5"/>'
        f'{cat(215, 1080, .8, "#111")}{title(["Kite", "Season"], 50, 160, 130, "#111")}'))


def bubble(x, y, rx, ry, lines, tail):
    text = "".join(f'<text x="{x}" y="{y - (len(lines) - 1) * 23 + i * 46 + 13}" text-anchor="middle" font-size="38">{t}</text>'
                   for i, t in enumerate(lines))
    return (f'<path d="{tail}" fill="#fff" stroke="#000" stroke-width="5"/><ellipse cx="{x}" cy="{y}" rx="{rx}" ry="{ry}" fill="#fff" stroke="#000" stroke-width="5"/>'
            f'<path d="{tail}" fill="#fff"/>{text}')


def panel(x, y, w, h, body):
    key = f"p{x}-{y}"
    return (f'<clipPath id="{key}"><rect width="{w}" height="{h}"/></clipPath><g transform="translate({x} {y})">'
            f'<g clip-path="url(#{key})"><rect width="{w}" height="{h}" fill="#fff"/>{body}</g>'
            f'<rect width="{w}" height="{h}" fill="none" stroke="#000" stroke-width="8"/></g>')


def lighthouse_page():
    night = f'<rect width="1184" height="640" fill="#000"/>{stars(9, 90, 1184, 380, "#fff")}'
    one = panel(40, 40, 1184, 640, (
        night + f'<path d="M0 470H1184V640H0Z" fill="url(#dots)"/>{waves(500, 1184, "#000", 6, 110)}'
        f'<path d="M640 640Q880 470 1184 520V640Z" fill="#000"/>{lighthouse(930, 540, .82, "#fff", "#000", "#fff", "#000")}'
        + bubble(330, 160, 250, 90, ["The light is out.", "Again."], "M470 225L640 330L540 205Z")))
    two = panel(40, 710, 560, 440, (
        f'<rect width="560" height="440" fill="url(#dots)"/><rect x="90" y="60" width="380" height="300" fill="#000"/>{stars(3, 26, 560, 300, "#fff")}'
        f'<path d="M280 60V360M90 210H470" stroke="#fff" stroke-width="10"/><rect x="50" y="352" width="460" height="26" fill="#fff" stroke="#000" stroke-width="6"/>'
        f'{cat(280, 354, 1.1, "#fff", "#000")}'))
    three = panel(630, 710, 594, 440, (
        f'<rect width="594" height="440" fill="#fff"/>'
        + "".join(f'<path d="M297 250L{297 + 700 * math.cos(a / 30 * math.tau):.0f} {250 + 700 * math.sin(a / 30 * math.tau):.0f}" stroke="#000" stroke-width="{3 + a % 3 * 3}"/>' for a in range(30))
        + f'<circle cx="297" cy="270" r="190" fill="#fff"/>{cat(297, 560, 2.1, "#000", "#fff")}'))
    four = panel(40, 1180, 1184, 460, (
        f'<rect width="1184" height="460" fill="#000"/>{stars(12, 60, 1184, 240, "#fff")}<circle cx="330" cy="250" r="280" fill="url(#dots)"/>'
        f'<circle cx="330" cy="250" r="200" fill="#fff"/><path d="M0 390Q300 330 640 400L1184 440V460H0Z" fill="#fff"/>'
        f'<path d="M372 196v-30M344 200h56l10 96h-76z" fill="#fff" stroke="#000" stroke-width="7"/><path d="M372 216q26 40 0 66q-26-26 0-66" fill="#000"/>'
        f'{cat(230, 392, 1, "#000", "#fff")}<path d="M280 270L352 214" stroke="#000" stroke-width="16" stroke-linecap="round"/>'
        + bubble(850, 170, 260, 100, ["Then somebody has", "to hold the lamp."], "M640 215L440 250L650 180Z")))
    return svg(1264, 1680, f'<rect width="1264" height="1680" fill="#fff"/>{one}{two}{three}{four}')


def png(text, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["rsvg-convert", "-o", path], input=text.encode(), check=True)


def make_mangas(root):
    series, recent = [], None
    chapters = {"The Lighthouse Cat": 12, "Night Tram": 8, "Kite Season": 5}
    for i, (name, cover) in enumerate(covers()):
        folder = root / "Mangas" / name
        png(cover, folder / "cover.png")
        jpg = folder / "cover.jpg"
        subprocess.run(["magick", folder / "cover.png", "-quality", "92", jpg], check=True)
        (folder / "cover.png").unlink()
        (folder / "description.txt").write_text({
            "The Lighthouse Cat": "The keeper has gone, and the lamp goes out every night. The cat has to manage.",
            "Night Tram": "One line, one driver, and the same passenger at two in the morning.",
            "Kite Season": "A hill, a kite, and a wind that never comes when it should.",
        }[name])
        for n in range(1, chapters[name] + 1):
            png(lighthouse_page() if i == 0 else svg(1264, 1680, ""), folder / f"Chapter {n}" / "1.png")
            for page in range(2, 6 if i == 0 else 2):
                (folder / f"Chapter {n}" / f"{page}.png").write_bytes((folder / f"Chapter {n}/1.png").read_bytes())
        read = [f"Chapter {n}" for n in range(1, (4, 3, 1)[i])]
        series.append({"source": "local", "id": name, "title": name, "cover": "", "direction": 1, "in_library": 1,
                       "direction_chosen": 0, "view": 0, "newest_first": 0, "last_read": NOW - 3000 - i * DAY,
                       "chapter": f"Chapter {len(read) + 1}", "chapter_name": f"Chapter {len(read) + 1}", "page": 0,
                       "position": 0, "total": chapters[name], "seen": chapters[name] - (0, 2, 1)[i], "read": read})
        if i == 0:
            recent = {"title": name, "detail": "Chapter 4", "cover": str(jpg), "when": NOW - 3000}
    write(root / "data/mangas/library.json", {"settings": {"language": "en", "zoom": 50, "suwayomi_url": ""}, "series": series})
    write(root / "data/mangas/recent.json", recent)


# --- Le reste --------------------------------------------------------------------------------------------------

def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value))


def make_books(root, cache):
    cache.mkdir(parents=True, exist_ok=True)
    (root / "Books").mkdir()
    for name, number in BOOKS.items():
        kept = cache / f"{number}.epub"
        if not kept.exists():
            urllib.request.urlretrieve(f"https://www.gutenberg.org/ebooks/{number}.epub3.images", kept)
        (root / "Books" / f"{name}.epub").write_bytes(kept.read_bytes())


def make_audio(root):
    """Du silence : seuls les titres et les durées se voient."""
    for book, minutes in {"The Time Machine": (21, 18, 24, 16), "Alice in Wonderland": (12, 14)}.items():
        folder = root / "onboard/Audiobooks" / book
        folder.mkdir(parents=True)
        for i, m in enumerate(minutes, 1):
            subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "anullsrc=r=16000:cl=mono", "-t", str(m * 60),
                            "-b:a", "8k", folder / f"{i:02} - Chapter {i}.mp3"], check=True)
    write(root / "data/audiobooks/progress.json", {"The Time Machine": {"track": 1, "position": 431000, "listened": NOW - DAY}})


def make_words(root):
    alice = "Alice's Adventures in Wonderland"
    words = [("bough", "branche", "the cat went on, resting on the bough of a tree.", alice, 0),
             ("lantern", "lanterne, fanal", "He held the lantern up and looked about him.", "Frankenstein", 0),
             ("dwindle", "diminuer, décroître", "The light began to dwindle as we went on.", "The Time Machine", 0),
             ("hearth", "foyer, âtre", "He sat by the hearth, his long legs stretched out.", "The Adventures of Sherlock Holmes", 0),
             ("brisk", "vif, animé", "It was a cold morning, with a brisk wind.", "The Adventures of Sherlock Holmes", 0),
             ("threshold", "seuil", "She stopped on the threshold.", "Frankenstein", 1)]
    write(root / "data/livres/words.json",
          [dict(zip(("word", "meaning", "sentence", "book", "known"), w)) for w in words])


def make_weather(root):
    start = datetime.combine(date.today(), datetime.min.time())
    codes = [2, 3, 61, 1, 0, 2, 3]
    hours = [start + timedelta(hours=i) for i in range(48)]
    temperature = [round(11 + 5 * math.sin((t.hour - 9) / 24 * math.tau)) for t in hours]
    here = datetime.now().hour
    write(root / "data/meteo/place.json", {"name": "Lisbon", "region": "Portugal", "latitude": 38.72, "longitude": -9.14})
    # La ville sans son fuseau : screenshots.sh met l'heure des captures dans TZ.
    write(root / "data/system/settings.json", {"timezone_city": "Lisbon"})
    write(root / "data/meteo/forecast.json", {
        "utc_offset_seconds": time.localtime().tm_gmtoff,
        "current": {"temperature_2m": temperature[here], "apparent_temperature": temperature[here] - 1, "weather_code": 2,
                    "wind_speed_10m": 14, "precipitation_probability": 10, "is_day": int(8 <= here < 18)},
        "hourly": {"time": [t.strftime("%Y-%m-%dT%H:%M") for t in hours], "temperature_2m": temperature,
                   "weather_code": [(0, 1, 2, 2, 3, 61, 3, 2)[(i // 3) % 8] for i in range(48)],
                   "is_day": [int(8 <= t.hour < 18) for t in hours]},
        "daily": {"time": [(start + timedelta(days=i)).strftime("%Y-%m-%d") for i in range(7)],
                  "temperature_2m_min": [7, 8, 9, 6, 5, 6, 8], "temperature_2m_max": [16, 15, 13, 14, 16, 17, 15],
                  "weather_code": codes, "precipitation_probability_max": [10, 25, 80, 15, 0, 10, 30]}})


def make_events(root):
    today = date.today()
    events = [("Dentist", 1, "14:30", 60), ("Lunch with Maria", 4, "12:30", 15), ("Library books due", 4, "", 0),
              ("Train to Porto", 9, "08:15", 1440)]
    out = []
    for name, days, hour, remind in events:
        event = {"title": name, "date": (today + timedelta(days=days)).isoformat(), "remind": remind}
        if hour:
            event["time"] = hour
        out.append(event)
    write(root / "data/calendar/events.json", {"events": out})


def make_sleep_picture(root):
    w, h = 1264, 1680
    png(svg(w, h, (
        f'<rect width="{w}" height="{h}" fill="#1d3f8f"/>{stars(9, 90, w, 900, "#ffe9a8")}'
        f'<circle cx="240" cy="260" r="110" fill="#ffd34d"/><path d="M830 505L-40 330V720Z" fill="#ffd34d"/>'
        f'{lighthouse(870, 1190, 1.25, "#fff", "#e0442e", "#111", "#ffd34d")}'
        f'<path d="M0 1200Q500 1070 {w} 1170V{h}H0Z" fill="#111"/>{waves(1290, w, "#5f8fe8", 11, rows=9)}'
        f'{cat(400, 1185, 1.5, "#f08a24", "#111")}')), root / "onboard/Sleep/lighthouse.png")


def make_stats(root):
    minutes = [(20, 25, 0), (0, 40, 0), (35, 15, 20), (10, 0, 0), (25, 30, 0), (0, 55, 15), (18, 24, 0)]
    write(root / "data/system/stats.json", {
        (date.today() - timedelta(days=6 - i)).isoformat():
            {"manga": m * 60, "book": b * 60, "audio": a * 60, "chapters": m // 10} for i, (m, b, a) in enumerate(minutes)})


def curve(points, steps=14):
    """Une courbe lisse par tous les points (Catmull-Rom)."""
    p, out = [points[0], *points, points[-1]], []
    for a, b, c, d in zip(p, p[1:], p[2:], p[3:]):
        for i in range(steps):
            t = i / steps
            out.append(tuple(.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                                   + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in (0, 1)))
    return out + [points[-1]]


def sketch_harbour():
    s = [[(80, 1040), (300, 1034), (620, 1044), (900, 1036), (1190, 1040)]]
    s += [[(x, 1090 + r * 60), (x + 40, 1078 + r * 60), (x + 80, 1090 + r * 60), (x + 120, 1080 + r * 60)] for r in range(5) for x in range(90 + r % 2 * 70, 1080, 230)]
    s += [[(850, 1035), (870, 800), (888, 560)], [(1050, 1035), (1030, 800), (1012, 560)], [(860, 560), (950, 552), (1040, 560)],
          [(900, 556), (902, 470)], [(1000, 556), (998, 470)], [(880, 472), (950, 380), (1020, 472)], [(880, 472), (950, 478), (1020, 472)]]
    s += [[(866 + i * 10, 900 - i * 130), (950, 912 - i * 130), (1036 - i * 10, 900 - i * 130)] for i in range(3)]
    s += [[(250, 940), (300, 1000), (480, 1004), (540, 936)], [(250, 940), (400, 950), (540, 936)], [(395, 940), (392, 640)],
          [(392, 650), (520, 800), (540, 900), (400, 905)], [(384, 690), (290, 800), (262, 900), (384, 904)]]
    s += [[(170, 300), (230, 262), (300, 290), (360, 250), (440, 290), (470, 330), (330, 340), (170, 336), (170, 300)]]
    s += [[(x, y), (x + 26, y - 20), (x + 44, y), (x + 66, y - 22), (x + 92, y - 4)] for x, y in ((560, 380), (660, 320), (620, 460))]
    return s


def sketch_cat():
    return [[(420, 560), (380, 380), (500, 460), (630, 440), (760, 460), (880, 380), (840, 560), (870, 700), (760, 830), (630, 850), (500, 830), (390, 700), (420, 560)],
            [(520, 640), (545, 610), (570, 640)], [(690, 640), (715, 610), (740, 640)], [(605, 710), (630, 730), (655, 710), (605, 710)],
            [(630, 730), (600, 770), (565, 760)], [(630, 730), (660, 770), (695, 760)],
            *[[(470, 720 + d), (380, 710 + 2 * d), (300, 690 + 3 * d)] for d in (0, 25)], *[[(790, 720 + d), (880, 710 + 2 * d), (960, 690 + 3 * d)] for d in (0, 25)],
            [(470, 830), (400, 1000), (390, 1200), (470, 1260), (630, 1250), (790, 1260), (870, 1200), (860, 1000), (790, 830)],
            [(870, 1200), (1020, 1180), (1060, 1040), (1000, 960)], [(560, 1250), (570, 1120)], [(700, 1250), (690, 1120)]]


def sketch_plant():
    s = [[(480, 1080), (520, 1330), (740, 1330), (780, 1080), (480, 1080)], [(460, 1080), (450, 1020), (810, 1020), (800, 1080)]]
    for x, y, bend in ((330, 520, -60), (630, 300, 10), (930, 500, 70), (450, 760, -40), (820, 760, 50)):
        s.append([(630, 1020), (630 + bend, (1020 + y) // 2), (x, y)])
        s.append([(x, y), (x - 90, y + 40), (x - 70, y + 150), (x, y + 190), (x + 70, y + 150), (x + 90, y + 40), (x, y)])
    return s


def make_notes(root):
    for i, (name, sketch) in enumerate((("Harbour", sketch_harbour), ("Mina", sketch_cat), ("Plants", sketch_plant))):
        folder = root / f"data/notes/2026120{3 - i}-101500"
        folder.mkdir(parents=True)
        small = Image.new("L", (1264, 1560), 255)
        draw, lines = ImageDraw.Draw(small), ["template 0"]
        for stroke in sketch():
            points = curve(stroke)
            count = len(points)
            sized = [(round(x), round(y), round(60 + 60 * math.sin(math.pi * k / count))) for k, (x, y) in enumerate(points)]
            lines.append(f"v 9 {count} " + " ".join(f"{x} {y} {size}" for x, y, size in sized))
            draw.line([(x, y) for x, y, _ in sized], fill=0, width=12, joint="curve")
        (folder / "page-001.txt").write_text("\n".join(lines) + "\n")
        (folder / "notebook.txt").write_text(f"name {name}\nmodified {NOW - (i * 3 + 1) * DAY}\n")
        small = small.resize((240, 240 * 1560 // 1264), Image.LANCZOS)
        (folder / "thumb.pgm").write_bytes(b"P5\n%d %d\n255\n" % small.size + small.tobytes())


def main():
    root, cache = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    make_books(root, cache)
    make_mangas(root)
    make_audio(root)
    make_words(root)
    make_weather(root)
    make_events(root)
    make_sleep_picture(root)
    make_stats(root)
    make_notes(root)


main()
