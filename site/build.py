#!/usr/bin/env python3
"""Fabrique le site dans public/ : src/index.html et docs/*.md dans leurs gabarits, plus static/ copié tel quel.
Sans dépendance. Pour voir : python3 build.py && python3 -m http.server -d public 8000

Dans les pages : {{icon:books}} met src/icons/books.svg.
Le Markdown compris : titres, paragraphes, listes, tableaux, ```code```, > note, images (![texte](nom) :
static/shots/nom.png, plusieurs à la suite : côte à côte), **gras**, `code`, [liens](…).
L'ordre du menu : le nombre au début du nom des fichiers.
Une page pour chaque ordinateur (install) : « :::tabs » met les onglets, « :::mac linux » réserve la suite à ceux-là.
"""
import html
import json
import os
import re
import shutil
import struct
import urllib.request
import zipfile
from datetime import datetime
from pathlib import Path

SITE = Path(__file__).resolve().parent
PUBLIC = SITE / "public"


# Les versions que propose /install/ (tools/release package). Elles sont copiées dans le site : GitHub ne laisse pas une
# autre page lire ses téléchargements.
RELEASES = SITE.parent / "build/package"
# L'app, en secours (tools/release installer) : pour les autres navigateurs, et là où Chromium refuse les clés USB.
APPS = SITE.parent / "build/installer"
# Les notes de /changelog/ : les releases de GitHub, lues ici (la page, elle, ne charge rien d'ailleurs). NOTES : la dernière
# lecture, si GitHub ne répond pas.
GITHUB = "https://api.github.com/repos/flozero/inkcat/releases?per_page=100"
NOTES = SITE.parent / "build/changelog.json"


def source(name):
    return (SITE / "src" / name).read_text()


def icons(text):
    return re.sub(r"\{\{icon:([a-z-]+)\}\}", lambda m: source(f"icons/{m[1]}.svg").strip(), text)


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", re.sub(r"[`*]", "", text).lower()).strip("-")


def inline(text):
    codes = []

    def keep(m):
        codes.append(f"<code>{html.escape(m[1], quote=False)}</code>")
        return f"\0{len(codes) - 1}\0"

    text = html.escape(re.sub(r"`([^`]+)`", keep, text), quote=False)
    text = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", r'<a href="\2">\1</a>', text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", text)
    return re.sub("\0(\\d+)\0", lambda m: codes[int(m[1])], text)


def image(alt, name):
    """Une capture, avec sa taille : la page ne saute pas quand elle arrive."""
    width, height = struct.unpack(">II", (SITE / f"static/shots/{name}.png").read_bytes()[16:24])
    return f'<img src="/shots/{name}.png" alt="{html.escape(alt)}" width="{width}" height="{height}" loading="lazy">'


def cells(line):
    return [inline(c.strip()) for c in line.strip().strip("|").split("|")]


def markdown(text):
    out = []
    for block in re.findall(r"```.*?```|(?:(?!```)[^\n]+\n?)+", text, re.S):
        block = block.strip("\n")
        lines = block.split("\n")
        if block.startswith("```"):
            code = html.escape("\n".join(lines[1:-1]), quote=False)
            out.append(f'<pre tabindex="0"><code>{code}</code></pre>')
        elif m := re.match(r"(#+) (.*)", block):
            level = len(m[1])
            out.append(f'<h{level} id="{slug(m[2])}">{inline(m[2])}</h{level}>')
        elif block.startswith("!["):
            shots = "".join(image(*shot) for shot in re.findall(r"!\[([^\]]*)\]\(([^)]+)\)", block))
            out.append(f'<div class="shots">{shots}</div>')
        elif block.startswith("|"):
            head = "" if not any(cells(lines[0])) else (
                "<thead><tr>" + "".join(f'<th scope="col">{c}</th>' for c in cells(lines[0])) + "</tr></thead>")
            body = "".join("<tr>" + "".join(f"<td>{c}</td>" for c in cells(line)) + "</tr>" for line in lines[2:])
            out.append(f'<div class="table" tabindex="0"><table>{head}<tbody>{body}</tbody></table></div>')
        elif block.startswith("> "):
            note = " ".join(line.lstrip("> ") for line in lines)
            out.append(f'<div class="window note"><p>{inline(note)}</p></div>')
        elif re.match(r"(- |\d+\. )", block):
            items = re.split(r"\n(?=- |\d+\. )", block)
            tag = "ul" if block.startswith("- ") else "ol"
            texts = [inline(" ".join(re.sub(r"^(- |\d+\. )", "", item).split())) for item in items]
            out.append(f"<{tag}>" + "".join(f"<li>{t}</li>" for t in texts) + f"</{tag}>")
        else:
            out.append(f"<p>{inline(' '.join(lines))}</p>")
    return "\n".join(out)


# Les onglets : une adresse chacun, pour les liens et sans code dans la page. Le premier est la page elle-même.
SYSTEMS = {"windows": "Windows", "mac": "Mac", "linux": "Linux"}


def variants(url, body):
    """[(adresse, nom de l'ordinateur, texte)] : une seule fois la page, ou une par ordinateur."""
    if ":::tabs" not in body:
        return [(url, "", markdown(body))]
    first, *parts = re.split(r"^:::(.+)\n", body, flags=re.M)
    found = []
    for system, name in SYSTEMS.items():
        texts = [first]
        for who, text in zip(parts[::2], parts[1::2]):
            if who == "tabs" or system in who.split():
                texts.append(text)
        links = "".join(f'<a href="{system_url(url, s)}"{" aria-current=page" if s == system else ""}>{n}</a>' for s, n in SYSTEMS.items())
        tabs = f'<nav class="tabs" aria-label="Your computer">{links}</nav>'
        found.append((system_url(url, system), name, tabs + "\n" + markdown("".join(texts))))
    return found


def system_url(url, system):
    return url if system == next(iter(SYSTEMS)) else f"{url}{system}/"


def read_docs():
    pages = []
    for path in sorted((SITE / "docs").glob("*.md")):
        head, body = path.read_text().split("\n\n", 1)
        title, description = head.removeprefix("# ").split("\n", 1)
        pages.append({"url": f"/docs/{path.stem.split('-', 1)[1]}/", "title": title, "description": description, "body": body})
    return pages


def pager(pages, i):
    def side(j, label, rel):
        if not 0 <= j < len(pages):
            return "<span></span>"
        return f'<a class="button" rel="{rel}" href="{pages[j]["url"]}">{label}<span class="sr">: {html.escape(pages[j]["title"])}</span></a>'

    return f'{side(i - 1, "Previous", "prev")}<span>{i + 1} / {len(pages)}</span>{side(i + 1, "Next", "next")}'


def write(url, text):
    path = PUBLIC / url.strip("/")
    path = path if path.suffix else path / "index.html"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def page(title, description, body, kind):
    out = source("layout.html")
    for name, value in {"title": html.escape(title), "description": html.escape(description), "kind": kind, "body": body}.items():
        out = out.replace("{{%s}}" % name, value)
    return icons(out)


def public_key():
    """La clé qui vérifie les versions, celle de la liseuse (apps/update/key.h) ; un essai donne la sienne."""
    lines = re.findall(r'"([A-Za-z0-9+/=]+)\\n"', (SITE.parent / "apps/update/key.h").read_text())
    return os.environ.get("INSTALLER_KEY") or "".join(lines)


def releases():
    found = []
    folder = PUBLIC / "releases"
    folder.mkdir()
    # Les stables d'abord, la plus récente en tête (la date est dans le nom), puis la beta si elle est plus récente.
    stable = RELEASES / "stable"
    stable = set(stable.read_text().split()) if stable.exists() else set()
    newest = max(stable, default="")
    paths = {path.name.removeprefix("inkcat-").removesuffix(".zip"): path for path in RELEASES.glob("inkcat-*.zip")}
    betas = [version for version in paths if version not in stable and version > newest]
    for version in sorted(stable & paths.keys(), reverse=True) + sorted(betas, reverse=True)[:1]:
        path = paths[version]
        shutil.copy(path, folder)
        shutil.copy(f"{path}.sig", folder)
        with zipfile.ZipFile(path) as package:
            info = json.loads(package.read("info.json"))
        found.append({"version": info["version"], "notes": info["notes"], "file": path.name, "size": path.stat().st_size,
                      "beta": version not in stable})
    (folder / "list.json").write_text(json.dumps(found, ensure_ascii=False))
    for path in APPS.glob("inkcat-installer-*"):
        shutil.copy(path, folder)


def changelog():
    try:
        request = urllib.request.Request(GITHUB, headers={"User-Agent": "inkcat-site", "Accept": "application/vnd.github+json"})
        with urllib.request.urlopen(request, timeout=20) as response:
            found = json.load(response)
        NOTES.parent.mkdir(exist_ok=True)
        NOTES.write_text(json.dumps(found))
    except OSError as error:
        print(f"GitHub ne répond pas ({error}) : le changelog de la dernière fois")
        found = json.loads(NOTES.read_text()) if NOTES.exists() else []
    found = [r for r in found if not r["draft"] and not r["prerelease"] and re.match(r"\d{4}-\d\d-\d\d\.\d{4}-", r["tag_name"])]
    days = [r["tag_name"][:10] for r in found]
    out = []
    for r in sorted(found, key=lambda r: r["tag_name"], reverse=True):
        date = datetime.strptime(r["tag_name"][:15], "%Y-%m-%d.%H%M")
        title = f"{date.day} {date:%B %Y}" + (f", {date:%H:%M}" if days.count(r["tag_name"][:10]) > 1 else "")
        # Seulement ce qui change : comment installer est le même partout, et déjà sur le site.
        blocks = r["body"].replace("\r\n", "\n").split("\n\n")
        notes = "\n\n".join(b for b in blocks if not b.startswith(("**Install", "The installer has been tried", ">")))
        out.append(f'<h2 id="{r["tag_name"][:15].replace(".", "-")}">{title}</h2>\n{markdown(notes)}')
    return "\n".join(out)


def main():
    shutil.rmtree(PUBLIC, ignore_errors=True)
    shutil.copytree(SITE / "static", PUBLIC)
    write("/", page("Inkcat, an interface for the Kobo Libra Colour", "A free interface for the Kobo Libra Colour, in place of Kobo's own: "
                    "books, manga, audiobooks, drawing and games.", source("index.html"), "home"))
    write("/404.html", page("Page not found, Inkcat", "This page does not exist.", source("404.html"), "home"))
    write("/install/", page("Install Inkcat", "Install Inkcat on a Kobo Libra Colour, from this page.", source("install.html"), "home"))
    write("/support/", page("Support Inkcat", "The goals of Inkcat: more Kobo readers, then another brand.", source("support.html"), "home"))
    write("/drive/", page("Google Drive, Inkcat", "Sends the answer of Google to your eReader.", source("drive.html"), "home"))
    write("/privacy/", page("Privacy, Inkcat", "What Inkcat does with your data: it stays on your eReader.", source("privacy.html"), "home"))
    write("/changelog/", page("Changelog, Inkcat", "What is new in each version of Inkcat.",
                              source("changelog.html").replace("{{versions}}", changelog()), "docs"))
    script = PUBLIC / "install/package.js"
    script.write_text(script.read_text().replace("{{key}}", public_key()))
    releases()
    pages = read_docs()
    for i, doc in enumerate(pages):
        menu = "".join(f'<li><a href="{p["url"]}"{" aria-current=page" if p is doc else ""}>{html.escape(p["title"])}</a></li>' for p in pages)
        for url, system, content in variants(doc["url"], doc["body"]):
            body = source("doc.html")
            for name, value in {"menu": menu, "heading": html.escape(doc["title"]), "lead": html.escape(doc["description"]),
                                "content": content, "pager": pager(pages, i)}.items():
                body = body.replace("{{%s}}" % name, value)
            title = f'{doc["title"]} on {system}' if system else doc["title"]
            write(url, page(f"{title}, Inkcat", doc["description"], body, "docs"))
    write("/docs/", (PUBLIC / pages[0]["url"].strip("/") / "index.html").read_text())
    print(f"public/ : {len(list(PUBLIC.rglob('*.html')))} pages")


main()
