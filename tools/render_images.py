#!/usr/bin/env python3
"""Renders the pictures of the product for the manual, the brochure and the site with the plug-in's own code.

  python3 tools/render_images.py [--writectl Write/build/writectl]

The documents are in tools/showcase. Writes docs/manual/images/editor*.png,
docs/brochure/images/product and site/public/gallery; the tutorial's own pictures (docs/manual/images/lesson*.png)
go to the gallery too. The illustrations in docs/brochure/images/art and site/src/assets are
generated, not drawn here, and are left alone."""
import argparse
import concurrent.futures
import json
import os
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHOWCASE = ROOT / "tools/showcase"
MANUAL = ROOT / "docs/manual/images"
PRODUCT = ROOT / "docs/brochure/images/product"
GALLERY = ROOT / "site/public/gallery"
FULL = ["--width", "1000", "--height", "760"]
SECTION = {"vertical": 1, "width": 2, "height": 3, "top": 4, "bottom": 5, "left": 6, "right": 7, "number": 11}
# Documents that need more than HTML can say: commands for writectl run
HYPHENATION, HANGING = 107, 108
VERTICAL = [["WR OPEN DOCUMENT", str(SHOWCASE / "vertical.html"), ""], ["WR SET DOC PROPERTY", 21, 2], ["WR SET DOC PROPERTY", HANGING, 1],
            *[["WR SET SECTION PROPERTY", 1, SECTION[k], v] for k, v in {"vertical": 1, "width": 595, "height": 420, "top": 56, "bottom": 50, "left": 56, "right": 56}.items()]]


def news(page, title, columns, option):
    """A newsletter: the title, then two columns from the character `columns` on, with the page number at the bottom."""
    return [["WR OPEN DOCUMENT", str(SHOWCASE / page), ""], ["WR SET DOC PROPERTY", 21, 2], ["WR SET DOC PROPERTY", option, 1], ["WR SET FRAME", 2], ["WR SET TEXT PROPERTY", 32, 1],
            ["WR INSERT TEXT", title + " · "], ["WR INSERT PAGE NUMBER", 0, 0], ["WR SET FRAME", 0], ["WR SET SELECTION", columns, columns], ["WR INSERT SECTION BREAK", 1],
            ["WR SET SECTION PROPERTY", 2, 8, 2], ["WR SET SECTION PROPERTY", 2, 9, 20], *[["WR SET SECTION PROPERTY", n, 3, 470] for n in (1, 2)]]


LESSONS = [("lesson4_picture", "Pictures", "In the text, or anywhere on the page. From the tutorial."),
           ("lesson4_table", "A table from data", "Filled from a collection. From the tutorial."),
           ("lesson3_columns", "Columns", "A title above two columns with a line between them. From the tutorial."),
           ("lesson3_headers", "Header and footer", "The footer has the page number. From the tutorial.")]
LETTERS = [{"name": "Ada Brandt", "street": "4 Mill Lane", "city": "Northam", "books": "31", "day": "3 April"}, {"name": "Ben Okoro", "street": "18 Harbour Road", "city": "Westport", "books": "12", "day": "3 April"},
           {"name": "花田 みずき", "street": "9 Orchard Row", "city": "Northam", "books": "57", "day": "4 April"}]
LETTERS_JA = [{"name": "花田 みずき", "street": "みどり町 3-9", "city": "北浜市", "books": "57", "day": "4月3日"}, {"name": "大川 健", "street": "港通り 18-2", "city": "西浜市", "books": "12", "day": "4月3日"},
              {"name": "Ada Brandt", "street": "水車小路 4", "city": "北浜市", "books": "31", "day": "4月4日"}]
DOCUMENTS = {"vertical": VERTICAL, "news": news("news.html", "Courtyard news", 51, HYPHENATION), "news-ja": news("news.ja.html", "中庭だより", 18, HANGING)}
# picture: (document, arguments)
SCREENS = {
    "en-editor": ("offer.en.html", FULL), "ja-editor": ("offer.ja.html", [*FULL, "--language", "ja"]),
    "en-dark": ("offer.en.html", [*FULL, "--dark"]), "ja-dark": ("offer.ja.html", [*FULL, "--dark", "--language", "ja"]),
    "en-character": ("offer.en.html", [*FULL, "--panel", "751", "--select", "0,27"]), "ja-character": ("offer.ja.html", [*FULL, "--panel", "751", "--select", "0,8", "--language", "ja"]),
    "en-find": ("news.4ww", [*FULL, "--panel", "208"]),
    "en-menu": ("offer.en.html", [*FULL, "--menu", "Insert"]), "ja-menu": ("offer.ja.html", [*FULL, "--menu", "挿入", "--language", "ja"]),
    "ja-vertical": ("vertical.4ww", [*FULL, "--language", "ja"]), "en-vertical": ("vertical.4ww", FULL)}
PAGES = {"offer": "offer.en.html", "offer-ja": "offer.ja.html", "news": "news.4ww", "news-ja": "news-ja.4ww", "vertical": "vertical.4ww"}
CAPTIONS = {
    "en-editor": ("The editor", "Menus, tools, a ruler and the pages, in a 4D form."), "en-dark": ("Dark appearance", "The bars follow the system. The paper stays white."),
    "en-character": ("Panels", "Fonts, sizes, colors and spacing, inside the area."), "en-find": ("Find", "A text, or a pattern as a regular expression."), "ja-editor": ("Japanese", "Menus and messages in five languages."),
    "ja-vertical": ("Vertical writing", "Edit from top to bottom, with readings beside the characters."), "en-menu": ("Insert", "Fields, expressions, tables, footnotes, page numbers."),
    "offer": ("An offer", "Headings, a list and a table."), "news": ("A newsletter", "Two columns with divided words, below a title across the page."), "vertical": ("A page of prose", "Vertical text with ruby. A full stop may stand outside a full line."), "offer-ja": ("御見積書", "The same offer in Japanese."),
    "news-ja": ("中庭だより", "The newsletter in Japanese.")}


def size(path):
    with open(path, "rb") as f:
        return struct.unpack(">II", f.read(24)[16:24])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--writectl", type=Path, default=ROOT / "Write/build/writectl")
    tool = parser.parse_args().writectl.resolve()
    for d in (PRODUCT, GALLERY):
        shutil.rmtree(d, ignore_errors=True)
        d.mkdir(parents=True)
    MANUAL.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)

        def run(*args, **more):
            r = subprocess.run([str(tool), *map(str, args)], capture_output=True, text=True, **more)
            if r.returncode:
                raise SystemExit(f"{args}: {r.stdout}{r.stderr}")
        for name, lines in DOCUMENTS.items():
            (t / f"{name}.txt").write_text("\n".join(json.dumps(l, ensure_ascii=False) for l in lines) + "\n", encoding="utf-8")
            run("run", t / f"{name}.txt", "--output", t / f"{name}.4ww")
        pages = dict(PAGES)
        for i, page, letter in [(str(i), "letter.html", l) for i, l in enumerate(LETTERS, 1)] + [(f"{i}-ja", "letter.ja.html", l) for i, l in enumerate(LETTERS_JA, 1)]:
            html = (SHOWCASE / page).read_text(encoding="utf-8")
            for k, v in letter.items():
                html = html.replace("{" + k + "}", v)
            (t / f"letter{i}.html").write_text(html, encoding="utf-8")
            (t / f"letter{i}.txt").write_text("\n".join(json.dumps(l) for l in [["WR OPEN DOCUMENT", str(t / f"letter{i}.html"), ""], ["WR SET DOC PROPERTY", 21, 2], ["WR SET SECTION PROPERTY", 1, 2, 420], ["WR SET SECTION PROPERTY", 1, 3, 480], *[["WR SET SECTION PROPERTY", 1, k, 44] for k in (4, 5, 6, 7)]]), encoding="utf-8")
            run("run", t / f"letter{i}.txt", "--output", t / f"letter{i}.4ww")
            pages[f"letter{i}"] = f"letter{i}.4ww"
        where = lambda f: t / f if f.endswith(".4ww") else SHOWCASE / f
        jobs = [("snapshot", where(d), t / f"{n}.png", *a) for n, (d, a) in SCREENS.items()] + [("convert", where(d), t / f"{n}.png", "--scale", "2") for n, d in pages.items()]
        with concurrent.futures.ThreadPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
            list(pool.map(lambda j: run(*j), jobs))
        shutil.copy(t / "en-editor.png", MANUAL / "editor.png")
        shutil.copy(t / "ja-editor.png", MANUAL / "editor-ja.png")
        shutil.copy(t / "vertical.png", MANUAL / "vertical.png")
        index = []

        def show(path, name, group, title, caption):
            shutil.copy(path, GALLERY / f"{name}.png")
            w, h = size(path)
            index.append({"name": name, "group": group, "title": title, "caption": caption, "width": w, "height": h})
        for n in SCREENS:
            lang, _, rest = n.partition("-")
            (PRODUCT / lang).mkdir(exist_ok=True)
            shutil.copy(t / f"{n}.png", PRODUCT / lang / f"{rest}.png")
        for n in pages:
            shutil.copy(t / f"{n}.png", PRODUCT / f"{n}.png")
        for n, (title, caption) in CAPTIONS.items():
            show(t / f"{n}.png", n, "screen" if n in SCREENS else "sheet", title, caption)
        for name, title, caption in LESSONS:                    # drawn by the tutorial, see Samples/WriteTutorial/README.md
            path = ROOT / f"docs/manual/images/{name}.png"
            if path.exists():
                show(path, name, "sheet", title, caption)
        (GALLERY / "gallery.json").write_text(json.dumps(index, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(index)} pictures")


if __name__ == "__main__":
    main()
