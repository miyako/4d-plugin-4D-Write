#!/usr/bin/env python3
"""Pack the plugin's dialog component (the forms it opens with PA_OpenDialog) into a .4DZ.

Sources: Write/dialogs/<name>.4dbase/Project. Output, committed and shipped in the bundle
(bundle_resources "Internal Components"):
    Write/resources/Internal Components/<name>.4dbase/Contents/<name>.4DZ

Why a .4DZ and not the project folder: 4D opens a .4DZ read-only. Given a bare project folder,
4D writes a Project/DerivedData cache into it the first time it opens a form, which breaks the
plugin's signature seal, and in a read-only install it stops while opening the dialog.

Why interpreted (sources only): a compiled component also needs native code per architecture
(4D refuses it on Apple Silicon without Libraries/lib4d-arm64.dylib), which would be a second
binary to sign. The component holds forms only, so it needs no compiled code.
A .4DZ counts as interpreted only if it has a Project/Sources/Methods folder, so the
archive always has one, even when the component has no methods.

The archive is reproducible: sorted entries, fixed timestamps and permissions, stored (no
compression), so the committed bytes can be checked with --check.
"""

import argparse
import io
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "Write" / "dialogs"
OUTPUT = ROOT / "Write" / "resources" / "Internal Components"
STAMP = (1980, 1, 1, 0, 0, 0)
IGNORED = {".DS_Store", "DerivedData", "Trash", "userPreferences"}


def entries(project):
    """Every directory and file of a Project folder, as archive names, sorted."""
    names = [(project.name + "/", project)]
    for path in sorted(project.rglob("*")):
        relative = path.relative_to(project.parent)
        if IGNORED & set(relative.parts):
            continue
        names.append((relative.as_posix() + ("/" if path.is_dir() else ""), path))
    # 4D 21 opens a .4DZ without a Sources/Methods folder in compiled mode, and then refuses it
    # ("not compiled for Apple Silicon"). Git keeps no empty folders: always add the entry.
    methods = f"{project.name}/Sources/Methods/"
    if methods not in {name for name, _ in names}:
        names.append((methods, project / "Sources"))
    return sorted(names)


def pack(project):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_STORED) as archive:
        for name, path in entries(project):
            info = zipfile.ZipInfo(name, STAMP)
            info.create_system = 3
            if name.endswith("/"):
                info.external_attr = (0o40755 << 16) | 0x10
                archive.writestr(info, b"")
            else:
                info.external_attr = 0o100644 << 16
                archive.writestr(info, path.read_bytes())
    return buffer.getvalue()


def components():
    found = sorted(SOURCES.glob("*.4dbase"))
    if not found:
        raise SystemExit(f"No components in {SOURCES}")
    for component in found:
        name = component.stem
        project = component / "Project"
        if not (project / f"{name}.4DProject").is_file():
            raise SystemExit(f"Missing {project / (name + '.4DProject')}")
        yield name, project, OUTPUT / f"{name}.4dbase" / "Contents" / f"{name}.4DZ"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="verify the committed archives")
    args = parser.parse_args()
    expected = {target: pack(project) for _, project, target in components()}
    shipped = {p for p in OUTPUT.rglob("*") if p.is_file()} if OUTPUT.exists() else set()
    if args.check:
        stale = [str(t.relative_to(ROOT)) for t, data in expected.items()
                 if not t.is_file() or t.read_bytes() != data]
        extra = sorted(str(p.relative_to(ROOT)) for p in shipped - set(expected))
        if stale or extra:
            print(f"dialogs: stale={stale} extra={extra}; run tools/build_dialogs.py", file=sys.stderr)
            return 1
        print("Dialog components verified.")
        return 0
    for path in shipped - set(expected):
        path.unlink()
    for target, data in expected.items():
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    print(f"Packed {len(expected)} dialog component(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
