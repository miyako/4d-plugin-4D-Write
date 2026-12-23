#!/usr/bin/env python3
"""Makes a signed macOS package from this checkout, without the release pipeline.

  python3 tools/package_local.py --tool4d ".../tool4d.app/Contents/MacOS/tool4d" --identity "Developer ID Application: ..."

Use it to try the plug-in on another Mac. A release comes from the Build workflow, which also
adds the Windows code, notarizes and publishes. This package has neither: Gatekeeper may ask
before 4D loads it.

Compiles WriteKit, copies the built Write.bundle, signs all code with the identity from the
keychain, verifies the signatures and writes Write/build/local-release/4D-Write-<version>-macos.zip.
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import package  # noqa: E402


def run(*args):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{' '.join(map(str, args[:3]))}…\n{r.stdout}{r.stderr}")
    return r.stdout + r.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tool4d", required=True)
    parser.add_argument("--identity", required=True)
    a = parser.parse_args()
    version = (ROOT / "VERSION").read_text().strip()
    out = ROOT / "Write/build/local-release"
    if out.exists():
        shutil.rmtree(out)
    folder = out / f"4D-Write-{version}"
    folder.mkdir(parents=True)
    release_run = package.run             # the pipeline packs committed files; this packs the checkout
    package.run = lambda args, cwd=None: (ROOT / args[2][5:]).read_bytes() if args[:2] == ["git", "show"] and args[2].startswith("HEAD:") else release_run(args, cwd)
    package.compile_components(a.tool4d)
    for name in package.components():
        shutil.copytree(ROOT / package.config()["build_dir"] / "components" / f"{name}.4dbase", folder / f"{name}.4dbase")
    bundle = folder / "Write.bundle"
    shutil.copytree(ROOT / "Write/Write-test/Plugins/Write.bundle", bundle)
    shutil.copytree(ROOT / "THIRD-PARTY-NOTICES", folder / "THIRD-PARTY-NOTICES")
    shutil.copy(ROOT / "LICENSE", folder)
    run("xattr", "-cr", folder)
    sign = ["codesign", "--force", "--timestamp", "--options", "runtime", "--sign", a.identity]
    libraries = sorted(folder.rglob("*.dylib"))
    for code in [*libraries, bundle]:
        run(*sign, code)
        run("codesign", "--verify", "--strict", "--deep", "--verbose=2", code)
    archs = run("lipo", "-archs", bundle / "Contents/MacOS/Write").split()
    if sorted(archs) != ["arm64", "x86_64"]:
        sys.exit(f"Write is built for {archs}, not for arm64 and x86_64")
    archive = out / f"{folder.name}-macos.zip"
    run("ditto", "-c", "-k", "--keepParent", folder, archive)
    check = out / "check"
    run("ditto", "-x", "-k", archive, check)
    run("codesign", "--verify", "--strict", "--deep", check / folder.name / "Write.bundle")
    shutil.rmtree(check)
    print(run("codesign", "-dvv", bundle))
    print(f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
