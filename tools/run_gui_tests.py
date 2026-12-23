#!/usr/bin/env python3
"""Run Write-test's tests that need forms, in the 4D application (tool4d has no forms).

    tools/run_gui_tests.py [--engine <4D executable>] [--keep <folder>] [test …]

Each test opens 4D with a fresh data file, leaves its result in the Logs folder and quits 4D. Keep
4D in front and do not touch the computer meanwhile: clicks and keys go to the front application."""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "Write/Write-test/Project/Write.4DProject"
PLACES = ["/Applications/4D*/4D.app/Contents/MacOS/4D", r"C:\Program Files\4D\*\4D\4D.exe", r"C:\Program Files\4D\*\4D.exe"]


def form(first, second):
    return lambda r: {
        "two areas": len(set(r["areas"])) == 2 and r["error1"] == 0 and r["error2"] == 0,
        "typing goes to the area with the focus": r["typed"] == first and r["first"] == first,
        "a click moves the focus": r["second"] == second, "Backspace": not second or r["deleted"] == second[:-1],
        "undo": not second or r["undone"] == second, "the shortcut for bold": not second or r["bold"] == 1,
        "events": r["areas"][0] in {a for a, *_ in r["events"]}}


TESTS = {
    "gui_form": ({}, form("Hello 4D", "Two\rlines")),
    "gui_ime": ({"WR_IME_TEST": "1"}, lambda r: {"composition": "日本" in r["typed"]}),
    "gui_ime_system": ({"WR_IME_TEST": "system"}, lambda r: {"vertical": r["writing"] == 1, "Japanese before and after the switch": len(r["typed"]) >= 2 and not any("!" <= c <= "~" for c in r["typed"]),
                                                                   "a click, then Shift with one up and two down": r["selected"] == [1, 2]}),
    "gui_vertical": ({}, lambda r: {"vertical": r["writing"] == 1 and r["error1"] == 0, "Shift and the up arrow": r["arrows"] == [5, 8], "a click in a column": r["click"] == [6, 6],
                                    "Shift and a click": r["shiftClick"] == [2, 6], "typing over the selection": r["typed"] == "吾輩abる。"}),
    "gui_window": ({}, lambda r: {"Cancel keeps the window, Save and Don't Save close it": r["open"] == [True, False, False], "saved": r["saved"].startswith("Dear reader")}),
    "gui_record": ({}, lambda r: {"documents follow the record": [v.rstrip() for v in r["values"]] == ["", "", "Letter 1"], "records": r["records"] == 1, "document": r["size"] > 500}),
    "gui_full": ({}, lambda r: {"no error": r["error"] == 0, "same document": r["after"].startswith("Before inside")}),
    "gui_print": ({}, lambda r: {"height": r["height"] > 0, "no error": r["error"] == 0, "PDF": r["exists"] and r["size"] > 3000}),
    "gui_print_vertical": ({}, lambda r: {"height": r["height"] > 0, "no error": r["error"] == 0, "PDF": r["exists"] and r["size"] > 3000}),
    "gui_print_record": ({}, lambda r: {"PDF with the text": r["exists"] and r["size"] > 12000}),
    "gui_template": ({}, lambda r: {"no template there before": not r["before"], "saved": r["error"] == 0 and r["file1"], "the next area starts with it": r["text"].startswith("From the template"), "only that area": r["other"] == ""}),
    "gui_tooltip": ({}, lambda r: {"ran (see the two screenshots)": "at" in r}),
}


def front_windows(pid=None):
    from ctypes import WINFUNCTYPE, byref, windll, wintypes
    user32 = windll.user32
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, wintypes.LPDWORD]
    user32.IsWindowVisible.argtypes = user32.SetForegroundWindow.argtypes = user32.BringWindowToTop.argtypes = [wintypes.HWND]

    def owner(window):
        value = wintypes.DWORD()
        user32.GetWindowThreadProcessId(window, byref(value))
        return value.value or None

    if pid and owner(user32.GetForegroundWindow()) != pid:
        found = []
        callback = WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        user32.EnumWindows.argtypes = [callback, wintypes.LPARAM]
        user32.EnumWindows(callback(lambda w, _: found.append(w) or True if owner(w) == pid and user32.IsWindowVisible(w) else True), 0)
        if found:
            # Windows refuses this to a program that is not in front itself, unless both share their input state.
            me = windll.kernel32.GetCurrentThreadId()
            other = user32.GetWindowThreadProcessId(user32.GetForegroundWindow(), None)
            shared = other and other != me and user32.AttachThreadInput(me, other, True)
            user32.BringWindowToTop(found[0])
            user32.SetForegroundWindow(found[0])           # the caller looks again
            if shared:
                user32.AttachThreadInput(me, other, False)
    return owner(user32.GetForegroundWindow())


def front(pid=None):
    """The process id of the application in front; with pid, brings that one there first."""
    if sys.platform == "win32":
        return front_windows(pid)
    script = 'tell application "System Events"\n'
    if pid:
        script += f"set frontmost of (first process whose unix id is {pid}) to true\n"
    r = subprocess.run(["osascript", "-e", script + "get unix id of first process whose frontmost is true\nend tell"], capture_output=True, text=True, timeout=20)
    return int(r.stdout) if r.stdout.strip().isdigit() else None


def run(engine, name, keep, seconds, away):
    environment, expect = TESTS[name]
    folder = Path(tempfile.mkdtemp(prefix="write-gui-"))
    try:
        with open(folder / "trace.txt", "w+", encoding="utf-8", errors="replace") as trace:
            p = subprocess.Popen([engine, "--project", str(PROJECT), "--opening-mode", "interpreted", "--create-data", "--data", str(folder / "data.4DD"),
                                  "--user-param", name], env={**os.environ, "WR_TRACE": "1", **environment}, stdin=subprocess.DEVNULL, stdout=trace, stderr=trace)
            if sys.platform in ("darwin", "win32"):
                pause, tries = (0.4, 8) if sys.platform == "darwin" else (0.1, 150)
                for _ in range(tries):                     # until 4D is there
                    time.sleep(pause)
                    if p.poll() is not None or front(p.pid) == p.pid:
                        break
                if sys.platform == "win32" and p.poll() is not None:
                    away.append(True)                      # it ended and was never in front
            limit = time.time() + seconds
            while p.poll() is None and time.time() < limit:
                time.sleep(0.7)
                if sys.platform in ("darwin", "win32") and front() not in (p.pid, None) and p.poll() is None:
                    away.append(True)
            if p.poll() is None:
                p.kill()
                p.wait()
                print(f"  no end after {seconds} s: 4D may be showing a dialog")
            trace.seek(0)
            print("".join(line for line in trace if line.startswith("FAIL")), end="")
        file = folder / "Logs" / f"{name}.json"
        if not file.exists():
            return ["no result"]
        result = json.loads(file.read_text(encoding="utf-8"))
        wrong = [what for what, ok in expect(result).items() if not ok]
        if wrong:
            print("  " + json.dumps(result, ensure_ascii=False))
        return wrong
    finally:
        if keep:
            shutil.copytree(folder / "Logs", Path(keep) / name, dirs_exist_ok=True) if (folder / "Logs").exists() else None
            shutil.copy(folder / "trace.txt", Path(keep) / f"{name}.trace.txt")
        shutil.rmtree(folder, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--engine", default=os.environ.get("FOURD"))
    parser.add_argument("--keep", help="copy results, screenshots and traces here")
    parser.add_argument("--timeout", type=int, default=45)
    parser.add_argument("tests", nargs="*", metavar="test", help=", ".join(TESTS))
    a = parser.parse_args()
    engine = a.engine or next((p for place in PLACES for p in sorted(glob.glob(place), reverse=True)), None)
    if not engine:
        sys.exit("4D not found: pass --engine or set FOURD")
    if a.keep:
        Path(a.keep).mkdir(parents=True, exist_ok=True)
    failed = 0
    for name in a.tests or [t for t in TESTS if t != "gui_ime_system" or sys.platform == "darwin"]:
        for attempt in range(3):
            away = []
            wrong = run(engine, name, a.keep, a.timeout, away)
            if not wrong or not away:
                break
            print(f"  {name}: another application was in front, so the clicks and keys did not reach 4D" + ("; once more" if attempt < 2 else ""), flush=True)
        print(("FAIL " if wrong else "ok ") + name + (": " + ", ".join(wrong) if wrong else ""), flush=True)
        failed += bool(wrong)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
