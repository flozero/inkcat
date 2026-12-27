#!/usr/bin/env python3
"""Vérifie public/ : chaque lien et chaque image du site existe (l'ancre aussi), rien n'est chargé d'ailleurs."""
import re
import sys
from pathlib import Path

PUBLIC = Path(__file__).resolve().parent.parent / "public"
pages = {p: p.read_text() for p in PUBLIC.rglob("*.html")}
wrong, outside, count = [], set(), 0
for path, text in pages.items():
    for kind, link in re.findall(r'\b(href|src)="([^"]+)"', text):
        count += 1
        if re.match(r"https?:", link):
            outside.add(link)
            if kind == "src" or f'<link rel="stylesheet" href="{link}"' in text:
                wrong.append(f"{path} charge {link}")
            continue
        file, _, anchor = link.partition("#")
        target = PUBLIC / file.strip("/") if file else path
        target = target / "index.html" if target.is_dir() else target
        if not target.is_file() or anchor and f'id="{anchor}"' not in target.read_text():
            wrong.append(f"{path.relative_to(PUBLIC)} : {link}")
for link in re.findall(r"url\(([^)]+)\)", (PUBLIC / "style.css").read_text()):
    if not (PUBLIC / link.strip("/")).is_file():
        wrong.append(f"style.css : {link}")
print(f"{len(pages)} pages, {count} liens, {len(wrong)} cassés", *wrong, "Vers l'extérieur :", *sorted(outside), sep="\n")
sys.exit(bool(wrong))
