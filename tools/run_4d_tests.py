#!/usr/bin/env python3
"""Run a test method of Write-test in tool4d with a fresh data file, and report its result.

    tools/run_4d_tests.py [--engine <tool4d or 4D executable>] [method …]     (default: test_all)

Several methods run one after the other, each in its own tool4d with its own data file: two copies
of 4D cannot write the project's caches at the same time.
Exit code 0 only when every method printed PASS."""
import argparse
import glob
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLACES = ["/Applications/4D*/tool4d.app/Contents/MacOS/tool4d", "/Applications/tool4d/tool4d.app/Contents/MacOS/tool4d",
          r"C:\Program Files\4D\*\tool4d\tool4d.exe", r"C:\Program Files\4D\*\tool4d.exe"]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--engine", default=os.environ.get("TOOL4D"))
    parser.add_argument("--compiled", action="store_true")
    parser.add_argument("--timeout", type=int, default=40)
    parser.add_argument("methods", nargs="*", default=["test_all"])
    a = parser.parse_args()
    engine = a.engine or next((p for place in PLACES for p in sorted(glob.glob(place), reverse=True)), None)
    if not engine:
        sys.exit("tool4d not found: pass --engine or set TOOL4D")
    def run(method, mode, step=False):
        with tempfile.TemporaryDirectory(prefix="write-tests-") as folder:
            command = [engine, "--create-data", f"--data={Path(folder) / 'data.4DD'}", "--opening-mode", mode,
                       f"--startup-method={'test_all' if step else method}", f"--project={ROOT / 'Write/Write-test/Project/Write.4DProject'}"]
            if step:
                command += ["--user-param", method]
            try:
                r = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=a.timeout)
                text = r.stdout.decode("utf-8", "replace")
            except subprocess.TimeoutExpired as e:
                text = (e.stdout or b"").decode("utf-8", "replace") + f"no answer after {a.timeout} s\n"
        print("".join(line + "\n" for line in text.splitlines() if not line.startswith("IndexManager")), end="", flush=True)
        return "PASS" in text and "FAIL" not in text
    if a.compiled and not (run("test_component_compile", "interpreted") and run("test_compile", "interpreted")):      # never test old compiled code
        return 1
    mode = "compiled" if a.compiled else "interpreted"
    if len(a.methods) == 1 and a.methods[0] == "test_all":
        return 0 if run(a.methods[0], mode) else 1
    return 0 if all([run(m, mode, True) for m in a.methods]) else 1


if __name__ == "__main__":
    sys.exit(main())
