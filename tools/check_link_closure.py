#!/usr/bin/env python3
"""Verify that the third-party code statically linked into the plugin binary matches the
components declared in .github/plugin-pipeline.json (dependencies.components).

macOS: pass the Mach-O (symbols are read with nm, after dead stripping).
Windows: pass the linker map produced with /MAP (only referenced code is listed with /OPT:REF).
"""

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Symbol patterns identifying each component. Skia's own skcms is covered by the Skia license.
PATTERNS = {
    "skia": re.compile(r"Sk[A-Z][A-Za-z]+|skcms_"),
    "lexbor": re.compile(r"lxb_|lexbor_"),
    "harfbuzz": re.compile(r"(^|[^A-Za-z])_?hb_[a-z]"),
    "libpng": re.compile(r"(^|[^A-Za-z])_?png_[a-z]"),
    "libjpeg-turbo": re.compile(r"(^|[^A-Za-z])_?(jpeg_[a-z]|jinit_|jcopy_sample_rows|jdiv_round_up)"),
    "zlib": re.compile(r"(^|[^A-Za-z])_?(Cr_z_)?(deflate|inflate|adler32|crc32)"),
    "dng-sdk": re.compile(r"dng_"),
    "expat": re.compile(r"(^|[^A-Za-z])_?XML_[A-Z]"),
    "libwebp": re.compile(r"(^|[^A-Za-z])_?WebP[A-Z]"),
    "wuffs": re.compile(r"wuffs_"),
    "piex": re.compile(r"piex"),
    "icu": re.compile(r"(^|[^A-Za-z])_?(ucnv_|ubrk_|uscript_|u_charType)"),
    "freetype": re.compile(r"(^|[^A-Za-z])_?FT_[A-Z][a-z]"),
}
MINIMUM_HITS = 3  # ignore incidental matches


def symbols(path):
    if path.suffix == ".map":
        text = path.read_text(encoding="utf-8", errors="replace")
        # link.exe: " 0001:00000000       symbol   rva+base   f   lib:object"
        names = [line.split()[1] for line in text.splitlines()
                 if re.match(r"^\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+\S+", line)]
        if not names:
            # lld-link: "Address Size Align Out In Symbol", hex columns then the name
            names = [line.split(None, 4)[-1].strip() for line in text.splitlines()
                     if re.match(r"^\s*[0-9a-fA-F]{8,16}\s+[0-9a-fA-F]{8}\s+[0-9a-fA-F]+\s+\S", line)]
        return names
    out = subprocess.run(["nm", str(path)], check=True, capture_output=True, text=True).stdout
    return [line.split()[-1] for line in out.splitlines() if line.strip()]


def main():
    args = sys.argv[1:]
    search = None
    if len(args) == 3 and args[1] == "--search":
        search = Path(args[2])
        args = args[:1]
    if len(args) != 1:
        sys.exit("usage: check_link_closure.py <binary or .map> [--search <dir>]")
    path = Path(args[0])
    if not path.exists() and search is not None:
        # MSBuild can place the /MAP output under an intermediate directory.
        maps = sorted(search.rglob(path.name)) or sorted(search.rglob("*.map"))
        if len(maps) != 1:
            sys.exit(f"{path} not found; map files under {search}: "
                     + (", ".join(str(m) for m in maps) or "none"))
        path = maps[0]
        print(f"using linker map {path}")
    config = json.loads((ROOT / ".github/plugin-pipeline.json").read_text(encoding="utf-8"))
    platform = "windows" if path.suffix == ".map" else "macos"
    declared = {name for name, c in config["dependencies"]["components"].items() if platform in c["platforms"]}
    names = symbols(path)
    if not names:
        sys.exit(f"No symbols read from {path}; unrecognized format")
    found = {}
    for component, pattern in PATTERNS.items():
        hits = sum(1 for n in names if pattern.search(n))
        if hits >= MINIMUM_HITS:
            found[component] = hits
    print(f"{platform}: linked third-party components: " + ", ".join(f"{k} ({v})" for k, v in sorted(found.items())))
    undeclared = sorted(set(found) - declared)
    unused = sorted(declared - set(found) - {"four-d-chart", "four-d-draw", "four-d-view"})  # source code, not a library
    if unused:
        print("declared but not detected (notice kept, verify): " + ", ".join(unused))
    if undeclared:
        sys.exit("UNDECLARED statically linked components: " + ", ".join(undeclared))
    print("Link closure matches the declared components.")


if __name__ == "__main__":
    main()
