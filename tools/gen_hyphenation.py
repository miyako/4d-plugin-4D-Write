#!/usr/bin/env python3
"""Convert TeX hyphenation patterns to Write/resources/hyphenation, and collect their notices.

    python3 -I tools/gen_hyphenation.py <folder with hyph-*.tex>

The files come from https://github.com/hyphenation/tex-hyphen at COMMIT, in hyph-utf8/tex/generic/hyph-utf8/patterns/tex.
Only files whose licence was read and found to fit are in FILES. The patterns are not changed, only their notation."""
import re
import sys
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMMIT = "5684c0f51c0b81133db2efbe60a408b4155a3ff5"
FILES = {"en-us": "en-US", "en-gb": "en-GB", "fr": "fr-FR", "de-1996": "de-DE", "es": "es-ES", "it": "it-IT", "nl": "nl-NL", "pt": "pt-PT"}
MIT = "Permission is hereby granted, free of charge"
LICENCES = {"en-us": "Copying and distribution of this file, with or without modification", "pt": "Redistribution and use in source and binary forms"}


def group(body, name):
    found = re.search(r"\\" + name + r"\s*\{([^}]*)\}", body)
    return unicodedata.normalize("NFC", found.group(1)).split() if found else []


def main():
    source = Path(sys.argv[1])
    out = ROOT / "Write/resources/hyphenation"
    out.mkdir(parents=True, exist_ok=True)
    notices = [f"Hyphenation patterns, from https://github.com/hyphenation/tex-hyphen at {COMMIT}.\n"
               "Write/resources/hyphenation has them in another notation. Each language has its own notice.\n"]
    mit = ""
    for tag, name in FILES.items():
        text = (source / f"hyph-{tag}.tex").read_text(encoding="utf-8")
        header = [line[1:].rstrip() for line in re.split(r"^% ?={10,}", text, maxsplit=1, flags=re.M)[0].splitlines() if line.startswith("%")]
        flat = " ".join(" ".join(header).split())
        if LICENCES.get(tag, MIT) not in flat and not (tag == "nl" and "name: MIT url: https://opensource.org/licenses/MIT" in flat):
            sys.exit(f"{tag}: the licence is not the one that was reviewed")
        if tag == "en-gb":
            mit = "\n".join(header[header.index(next(x for x in header if MIT in x)):header.index("hyphenmins:") if "hyphenmins:" in header else next(i for i, x in enumerate(header) if x.strip() == "hyphenmins:")])
        body = re.sub(r"%.*", "", text)
        patterns, exceptions = group(body, "patterns"), group(body, "hyphenation")
        bad = [p for p in patterns + exceptions if not re.fullmatch(r"[\w.'’\-]+", p)]
        if bad or len(patterns) < 200:
            sys.exit(f"{tag}: not understood: {bad[:5]}")
        least = re.search(r"typesetting: left: (\d) right: (\d)", flat)
        copyright = re.search(r"copyright: (.*?) (?:title|notice|language|licence):", flat).group(1)
        lines = [f"# {name}: hyph-{tag}.tex of tex-hyphen, written by tools/gen_hyphenation.py. Do not edit.", f"# {copyright}", "# The licence is in THIRD-PARTY-NOTICES/hyphenation-patterns.txt",
                 f"min {least.group(1)} {least.group(2)}", *("=" + e for e in exceptions), *patterns]
        (out / f"{name}.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        end = next(i for i, x in enumerate(header) if x.strip() == "hyphenmins:")
        notices.append(f"{'=' * 72}\n{name} (hyph-{tag}.tex)\n{'=' * 72}\n" + "\n".join(header[:end]).strip("\n") + "\n" + ("\nThe text of the MIT licence is not in this file; it is this one:\n" + mit + "\n" if tag == "nl" else ""))
        print(f"{name}: {len(patterns)} patterns, {len(exceptions)} exceptions, at least {least.group(1)} and {least.group(2)} letters")
    (ROOT / "THIRD-PARTY-NOTICES/hyphenation-patterns.txt").write_text("\n".join(notices), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
