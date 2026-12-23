#!/usr/bin/env python3
"""Builds the 4D Write brochure, A4, in two editions: docs/brochure/4D-Write-brochure.pdf
(English) and 4D-Write-brochure.ja.pdf.

  python3 docs/brochure/build.py                 # the PDFs, from the committed images
  python3 docs/brochure/build.py --lang ja       # one edition
  python3 docs/brochure/build.py --shots         # first re-render the product images
  python3 docs/brochure/build.py --preview       # also write page PNGs to .build/preview/<lang>

Each edition is template.html with its {{key}} placeholders filled from strings/<lang>.json.

--shots runs tools/render_images.py, which draws every picture of the product with the plug-in's own code.
The illustrations in images/art are generated (see manifest.json there) and stay as they are.

The PDF is printed by headless Chrome or Chromium (--chrome, or $CHROME, or the usual
install locations). --preview needs pdftoppm (Poppler).
"""
import argparse
import html
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BUILD = HERE / ".build"
PRODUCT = HERE / "images" / "product"
LANGS = ["en", "ja"]


def pdf_path(lang):
    return HERE / ("4D-Write-brochure.pdf" if lang == "en" else f"4D-Write-brochure.{lang}.pdf")

CHROME_CANDIDATES = [
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    "/Applications/Chromium.app/Contents/MacOS/Chromium",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
]


def find_chrome(explicit):
    for c in [explicit, os.environ.get("CHROME")]:
        if c:
            return c
    for name in ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "chrome"):
        found = shutil.which(name)
        if found:
            return found
    for c in CHROME_CANDIDATES:
        if Path(c).exists():
            return c
    sys.exit("Chrome or Chromium not found: pass --chrome or set CHROME")


def shots():
    subprocess.run([sys.executable, str(HERE.parent.parent / "tools/render_images.py")], check=True)


def render(lang):
    """template.html with the edition's strings, as a page in .build that loads from this folder."""
    strings = json.loads((HERE / "strings" / f"{lang}.json").read_text(encoding="utf-8"))
    strings["lang"] = lang
    template = (HERE / "template.html").read_text(encoding="utf-8")
    missing = sorted(set(re.findall(r"{{(\w+)}}", template)) - set(strings))
    if missing:
        sys.exit(f"strings/{lang}.json lacks {', '.join(missing)}")
    page = re.sub(r"{{(\w+)}}", lambda m: strings[m.group(1)], template)
    page = page.replace("<head>", f'<head>\n<base href="{html.escape(HERE.as_uri())}/">', 1)
    out = BUILD / f"brochure.{lang}.html"
    out.write_text(page, encoding="utf-8")
    return out


def pdf(chrome, lang):
    BUILD.mkdir(exist_ok=True)
    page = render(lang)
    tmp = BUILD / f"brochure.{lang}.pdf"
    tmp.unlink(missing_ok=True)
    subprocess.run([chrome, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check",
                    f"--user-data-dir={BUILD / 'chrome-profile'}", "--allow-file-access-from-files",
                    "--no-pdf-header-footer", "--virtual-time-budget=10000", "--run-all-compositor-stages-before-draw",
                    f"--print-to-pdf={tmp}", page.as_uri()],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not tmp.exists() or tmp.stat().st_size < 10000:
        sys.exit(f"Chrome wrote no PDF for {lang}")
    target = pdf_path(lang)
    shutil.move(str(tmp), target)
    print(f"{target.relative_to(HERE.parent.parent)}: {pages(target)} pages, {target.stat().st_size // 1024} KB")


def pages(path):
    return len(re.findall(rb"/Type\s*/Page(?![a-zA-Z])", path.read_bytes()))


def preview(lang):
    folder = BUILD / "preview" / lang
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    subprocess.run(["pdftoppm", "-r", "110", "-png", str(pdf_path(lang)), str(folder / "page")], check=True)
    print(f"previews in {folder}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--shots", action="store_true", help="re-render the product images first")
    parser.add_argument("--chrome", help="Chrome or Chromium executable")
    parser.add_argument("--preview", action="store_true", help="write page PNGs to .build/preview/<lang>")
    parser.add_argument("--lang", choices=LANGS, action="append", help="an edition (default: all)")
    args = parser.parse_args()
    langs = args.lang or LANGS
    if args.shots or any(not (PRODUCT / lang).exists() for lang in langs):
        shots()
    chrome = find_chrome(args.chrome)
    for lang in langs:
        pdf(chrome, lang)
        if args.preview:
            preview(lang)


if __name__ == "__main__":
    main()
