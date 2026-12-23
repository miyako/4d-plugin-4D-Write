#!/usr/bin/env python3
"""Tests of writectl from the outside: options, scripts, answers, and the files it writes, read by Python.

    tests/cli.py <writectl>"""
import json
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

TOOL = sys.argv[1]
failed = 0


def run(*args, data=None):
    r = subprocess.run([TOOL, *map(str, args)], input=data, capture_output=True, timeout=60)
    return r.returncode, r.stdout, r.stderr.decode("utf-8", "replace")


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print("FAIL", what)


with tempfile.TemporaryDirectory(prefix="writectl-") as folder:
    d = Path(folder) / "日本 é"
    d.mkdir()
    script = '\n'.join(json.dumps(x, ensure_ascii=False) for x in [
        ["WR INSERT TEXT", "Title 題\rBody text"], ["WR SET SELECTION", 0, 5], ["WR SET TEXT PROPERTY", 0, 1], ["WR Get text property", 0],
        ["WR Get text", 0, 7]]).encode()
    code, out, err = run("run", "-", "--output", "a.docx", "--root", d, data=script)
    lines = [json.loads(x) for x in out.splitlines()]
    check(code == 0 and len(lines) == 5, f"run {code} {err}")
    check(lines[3]["result"] == 1 and lines[3]["sameProperty"] == 1, lines[3])
    check(lines[4]["result"] == "Title 題", lines[4])
    with zipfile.ZipFile(d / "a.docx") as z:
        check(z.testzip() is None, "zip")
        for n in z.namelist():
            if n.endswith((".xml", ".rels")):
                ET.fromstring(z.read(n))
        check("Title 題" in "".join(ET.fromstring(z.read("word/document.xml")).itertext()), "text in document.xml")
    for e, start in {"4ww": b"PK", "rtf": b"{\\rtf", "html": b"<!DOCTYPE", "txt": b"", "pdf": b"%PDF-", "png": b"\x89PNG", "jpg": b"\xff\xd8", "svg": b"<"}.items():
        code, _, err = run("convert", d / "a.docx", d / f"b.{e}")
        check(code == 0 and (d / f"b.{e}").read_bytes().startswith(start), f"{e} {code} {err}")
    for e in ("4ww", "rtf", "html", "txt"):
        code, out, err = run("info", d / f"b.{e}")
        check(code == 0 and json.loads(out)["words"] >= 4, f"info {e} {out} {err}")
    check(run("convert", d / "a.docx", d / "c.png", "--page", "9")[0] == 1, "no such page")
    check(run("convert", d / "a.docx", d / "c.png", "--scale", "nan")[0] == 2, "scale")
    check(run("convert", d / "missing.docx", d / "c.png")[0] == 4, "missing file")
    (d / "bad.docx").write_bytes(b"PK\3\4nothing")
    code, out, _ = run("validate", d / "bad.docx", d / "a.docx")
    check(code == 3 and [json.loads(x)["valid"] for x in out.splitlines()] == [False, True], f"validate {code}")
    code, out, _ = run("run", "-", data=b'["WR SET FRAME", 12]\n')
    check(code == 1 and json.loads(out)["error"] == 1091, "an error is reported")
    check(run("run", "-", data=b'["WR NOTHING"]\n')[0] == 3, "no such command")
    check(run("nothing")[0] == 2 and run()[0] == 2 and run("help")[0] == 0, "usage")
print("cli: ok" if not failed else f"cli: {failed} failed")
sys.exit(1 if failed else 0)
