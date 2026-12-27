#!/usr/bin/env python3
"""Fabrique le site dans public/ : src/index.html et docs/*.md dans leurs gabarits, plus static/ copié tel quel.
Sans dépendance. Pour voir : python3 build.py && python3 -m http.server -d public 8000

Dans les pages : {{icon:books}} met src/icons/books.svg.
Le Markdown compris : titres, paragraphes, listes, tableaux, ```code```, > note, images (![texte](nom) :
static/shots/nom.png, plusieurs à la suite : côte à côte), **gras**, `code`, [liens](…).
L'ordre du menu : le nombre au début du nom des fichiers.
"""
import html
import os
import re
import shutil
import struct
from pathlib import Path

SITE = Path(__file__).resolve().parent
PUBLIC = SITE / "public"


# Où sont les programmes à télécharger ; un essai donne une autre adresse.
DOWNLOAD = os.environ.get("INKCAT_DOWNLOAD", "https://github.com/flozero/inkcat/releases/latest/download")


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


def read_docs():
    pages = []
    for path in sorted((SITE / "docs").glob("*.md")):
        head, body = path.read_text().split("\n\n", 1)
        title, description = head.removeprefix("# ").split("\n", 1)
        pages.append({"url": f"/docs/{path.stem.split('-', 1)[1]}/", "title": title, "description": description, "body": markdown(body)})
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
    return icons(out.replace("{{download}}", DOWNLOAD))


def main():
    shutil.rmtree(PUBLIC, ignore_errors=True)
    shutil.copytree(SITE / "static", PUBLIC)
    write("/", page("Inkcat, an interface for the Kobo Libra Colour", "A free interface for the Kobo Libra Colour, in place of Kobo's own: "
                    "books, manga, audiobooks, drawing and games.", source("index.html"), "home"))
    write("/404.html", page("Page not found, Inkcat", "This page does not exist.", source("404.html"), "home"))
    pages = read_docs()
    for i, doc in enumerate(pages):
        menu = "".join(f'<li><a href="{p["url"]}"{" aria-current=page" if p is doc else ""}>{html.escape(p["title"])}</a></li>' for p in pages)
        body = source("doc.html")
        for name, value in {"menu": menu, "heading": html.escape(doc["title"]), "lead": html.escape(doc["description"]),
                            "content": doc["body"], "pager": pager(pages, i)}.items():
            body = body.replace("{{%s}}" % name, value)
        write(doc["url"], page(f'{doc["title"]}, Inkcat', doc["description"], body, "docs"))
    write("/docs/", (PUBLIC / pages[0]["url"].strip("/") / "index.html").read_text())
    print(f"public/ : {len(pages) + 2} pages")


main()
