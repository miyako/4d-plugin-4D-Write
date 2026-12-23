#!/usr/bin/env python3
"""Rules for the sources that a compiler does not enforce.

1. Layers: core uses the standard library only; typography, render and editor add Skia, formats adds lexbor; only plugin sees the 4D SDK.
2. Interface texts: the languages have the same keys and the same {placeholders}, and every key the
   sources name exists."""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "Write/src"
STANDARD = re.compile(r"^[a-z_0-9]+$")
CORE = ("core",)
ENGINE = ("core", "typography", "layout", "render", "formats", "commands")
LAYERS = {"core": CORE, "typography": ("core", "typography"), "layout": ("core", "typography", "layout", "formats"),
          "render": ("core", "typography", "layout", "render", "formats"), "formats": ("core", "typography", "layout", "render", "formats"),
          "commands": ENGINE, "editor": (*ENGINE, "editor"), "cli": (*ENGINE, "editor", "cli"), "plugin": (*ENGINE, "editor", "plugin")}
GENERATED = {"Version.h", "StringsData.inc", "HyphenData.inc"}            # written by CMake
SHARED = {"../cli/Files.h", "cli/Files.h"}                            # file access without 4D or Skia, also used by the plugin
problems = []


def includes():
    for layer, allowed in LAYERS.items():
        for path in sorted((SOURCE / layer).rglob("*")):
            if path.suffix not in (".h", ".cpp", ".mm", ".inc"):
                continue
            for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                m = re.match(r'\s*#\s*(?:include|import)\s*([<"])([^>"]+)[>"]', line)
                if not m:
                    continue
                if m.group(2) in GENERATED | SHARED:
                    continue
                name, where = m.group(2), f"{path.relative_to(ROOT)}:{n}"
                if m.group(1) == '"' and ((path.parent / name).exists() or (SOURCE / name).exists()):
                    owner = (path.parent / name if (path.parent / name).exists() else SOURCE / name).resolve().relative_to(SOURCE).parts[0]
                    if owner not in allowed:
                        problems.append(f"{where}: {layer} may not use {owner}")
                elif layer in CORE and not STANDARD.match(name):
                    problems.append(f"{where}: {layer} may use the standard library only, not {name}")
                elif layer != "plugin" and re.search(r"4DPlugin|PublicTypes|EntryPoints", name):
                    problems.append(f"{where}: only plugin may use the 4D SDK")


def texts():
    folder = ROOT / "Write/resources/strings"
    all_ = {p.stem: json.loads(p.read_text(encoding="utf-8")) for p in sorted(folder.glob("*.json"))}
    english = all_["en"]
    for language, strings in all_.items():
        expected = english.keys()                       # the texts of the errors are in the contract
        for key in sorted(expected ^ strings.keys()):
            problems.append(f"strings/{language}.json: {key} is in one language only")
        for key, text in strings.items():
            if not text.strip():
                problems.append(f"strings/{language}.json: {key} is empty")
            if sorted(re.findall(r"\{\w*\}", text)) != sorted(re.findall(r"\{\w*\}", english.get(key, ""))):
                problems.append(f"strings/{language}.json: {key} has other placeholders than English")
    for path in SOURCE.rglob("*.cpp"):
        for key in re.findall(r'"((?:menu|panel|error|tool|label|cmd|app|button|undo|dialog|field)\.[A-Za-z0-9_.]+)"', path.read_text(encoding="utf-8")):
            if key not in english and not key.endswith("."):
                problems.append(f"{path.relative_to(ROOT)}: no text for {key}")
    same = [k for k in english if len(english[k]) > 6 and all(all_[l].get(k) == english[k] for l in all_)]
    if same:
        print("same in every language:", ", ".join(f"{k}={english[k]}" for k in same))


includes()
texts()
print("\n".join(problems) or "sources: ok")
sys.exit(1 if problems else 0)
