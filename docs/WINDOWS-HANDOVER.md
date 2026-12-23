# Windows handover

For the agent, or person, who takes over on **Windows**. On macOS the plugin builds, passes its
automated tests, and runs in 4D. **Windows builds and passes them too since 24 December 2026.**
[STATUS.md](STATUS.md) lists what is still open. The text below was written before the first build.

Read first: [AGENTS.md](../AGENTS.md) and [SKILL.md](../SKILL.md) for the rules of this repository, then
[STATUS.md](STATUS.md) for what is tested, and [DESIGN.md](../DESIGN.md) for the requirement behind a
code such as `INP-1`.

Your work, in this order:

1. [Build](#1-build) `Write.4DX` and fix what the compiler finds.
2. Pass the [automated checks](#2-automated-checks).
3. Write the [UI Automation provider](#3-the-one-part-to-write-ui-automation). It is the one part of the Windows code that is missing.
4. Do the [checks by hand](#4-what-to-check-in-particular).
5. Fill in [Done means](#7-done-means) and the Windows part of `docs/STATUS.md`.

## Ground rules

- Do not run the **Build** release workflow, create releases or tags, or touch credentials or the
  signing policy. Each needs the owner's explicit approval.
- Never edit `.github/workflows/{bump-version,test,release}.yml` by hand. They are generated:
  `python scripts/generate_plugin_pipeline.py --config .github/plugin-pipeline.json --output . --check`.
- Work on a branch. Commit or push only when the owner asks.
- After changing shared code (everything but `HostWin.cpp`, `System_win.cpp`, `Icu_win.cpp`), say in the
  pull request that macOS must be tested again.
- The 4DX may import system DLLs only. Load anything else at run time, as `HostWin.cpp` does with
  `winspool.drv`.
- Never call 4D while `Area::mutex` is held. 4D may answer with an area event, which takes the same lock.
- No exception may leave the plugin. `dispatch()` and `areaEvent()` catch them.
- `references/` holds the original manuals. They are copyrighted and not in Git: do not copy text from them.
- 4D's commands and constants come from `contracts/*.json`. Change them there and run
  `python tools/gen_contract.py`; never edit `manifest.json`, `constants.xlf` or `Tables.inc`.

## 1. Build

You need Visual Studio 2022 with **C++ Clang tools for Windows** (ClangCL) and the Windows 11 SDK,
CMake 3.24 or later, Git, Python 3.12 or later and 4D 21 LTS.

```powershell
git submodule update --init --recursive
./tools/build-windows.ps1
```

That builds the plugin alone. With the tests and the command-line tool:

```powershell
cmake -S Write -B Write/build -A x64
cmake --build Write/build --config Release --parallel
```

The result is `Write/Write-test/Plugins/Write/Contents/Windows64/Write.4DX`. Configuring downloads two
archives and checks their SHA-256: Skia (`SKIA_ARCHIVE_DIR` for an offline build) and lexbor
(`LEXBOR_ARCHIVE_DIR`). A computer that built 4D View or 4D Draw has the same Skia archive in
`View/build/_deps` or `Draw/build/_deps`.

`cmake` is not on the `PATH` with Visual Studio alone. It is in
`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin` of the Visual Studio folder.

The build files come from 4D View, where they work with ClangCL 19.1.5. Look here first when the build fails:

| Suspect | Where | Why |
|:--|:--|:--|
| Never compiled at all | `Write/src/render/System_win.cpp`, `Write/src/typography/Icu_win.cpp` | They need `windows.data.pdf.h` and the Windows archive of Skia, which a Mac does not have |
| Compiled with mingw's headers only | `Write/src/plugin/HostWin.cpp`, `Write/src/plugin/Net.cpp`, `Write/src/cli/Files.cpp`, `wmain` in `Write/src/cli/main.cpp` | Microsoft's headers differ in details |
| `long` and `int` | calls to the SDK | `PA_long32` is `long` on Windows and `int` on macOS: `std::min` with an `int32_t` needs a cast |
| ICU | `Icu_win.cpp`, `Write/cmake/icu.rc.in` | The archive's ICU functions end in `_skiko`. Its data is embedded as the resource `ICUDTL` in every program. Without it text has no line breaks, or the first text call fails |
| ICU converters | `Write/src/formats/RtfText.cpp`: RTF in Shift-JIS, Big5, … | If the Windows archive has fewer converters than the Mac's, the `rtf_` tests fail on old code pages. `MultiByteToWideChar` is the way out |
| lexbor | `Write/cmake/Lexbor.cmake` | Built from source as a static library, with `LEXBOR_STATIC` and the files in `ports/windows_nt`. That branch has never run |
| Linker map | `linkmap.rsp`, `Write/cmake/CollectMap.cmake` | The Visual Studio generator drops a literal `/MAP` with ClangCL |
| Long string literals | `StringsData.inc` | Split for MSVC's limit |
| C runtime | `CMAKE_MSVC_RUNTIME_LIBRARY` | Must be `/MT` in every configuration, like the Skia archive |
| Line endings | files compared byte for byte | `.gitattributes` forces LF. In an older checkout delete those files and check them out again |

## 2. Automated checks

```powershell
ctest --test-dir Write/build -C Release --output-on-failure
python tools/run_4d_tests.py --engine "C:\Program Files\4D\<version>\tool4d\tool4d.exe" test_component_compile
python tools/run_4d_tests.py --engine "C:\Program Files\4D\<version>\tool4d\tool4d.exe"
python tools/run_4d_tests.py --engine "C:\Program Files\4D\<version>\tool4d\tool4d.exe" test_compile
python tools/run_4d_tests.py --engine "C:\Program Files\4D\<version>\tool4d\tool4d.exe" --compiled
python tools/run_gui_tests.py --engine "C:\Program Files\4D\<version>\4D\4D.exe" --keep gui-results
```

| Command | Expected |
|:--|:--|
| `ctest` | `write_tests` (118), `fuzz`, `sources`, `contract`, `dialogs`, `test_methods`, `cli`, `link_closure` |
| `run_4d_tests.py test_component_compile` | `PASS`: WriteKit compiles. Run it first: a compiled project cannot load WriteKit before that |
| `run_4d_tests.py` | One `ok` line for each of 9 tests, then `PASS` |
| `run_4d_tests.py test_compile`, then `--compiled` | `PASS` both times. Warnings 533.4 (a parameter left out) are normal |
| `run_gui_tests.py` | `ok` for `gui_form`, `gui_ime`, `gui_vertical`, `gui_record`, `gui_full`, `gui_print` |

All of these pass on macOS, and `gui_ime_system`, which is for macOS only ([STATUS.md](STATUS.md)).

These messages belong to tests and are not errors: `-10508 Project method not found`,
`1078 No style sheet is called Missing`, `1032 This file does not exist`.

Run one native test with `Write/build/Release/write_tests.exe <name>`. With `WRITE_TEST_OUTPUT=<folder>` the
tests write their pictures there: `ui-*.png` shows the editor without 4D. Compare them by eye; fonts differ from macOS.

`Write/build/Release/write_fuzz.exe 60 7` feeds damaged files to every reader for 60 seconds, with seed 7.
`write_bench.exe` prints times. It ends with 1, because memory is over its budget on every
platform ([STATUS.md](STATUS.md)); the times are what to compare.

Run one 4D at a time. Two of them on the same project fight over its `DerivedData`. Do not touch the
computer during `run_gui_tests.py`: clicks and keys go to the front application. Repeat a failed test
before looking for a bug. A test that does not end is usually showing a dialog.

`GET WINDOW RECT` is relative to 4D's main window on Windows, and `POST CLICK(…; *)` wants screen
coordinates: use `CONVERT COORDINATES`. `__COMPAT_LAYER=DpiUnaware` in the environment runs 4D at 100%
without changing the display settings. `tools/run_pipeline_tests.py` is for macOS and Linux.

Environment variables for unattended runs:

| Variable | Effect |
|:--|:--|
| `WR_TRACE=1` | Area events and commands on stderr. `run_gui_tests.py` puts it in `<test>.trace.txt` |
| `WR_IME_TEST=1` | Types `a`, `b`, then composes にほん and commits 日本, through the subclassed window procedure (`Script`, `testTick`) |
| `WR_FILE` | Answers for the open and save dialogs, separated by <code>&#124;</code>. Empty means Cancel |
| `WR_PAGE_SETUP=1` | Accepts 4D's page setup without its dialog |

## 3. The one part to write: UI Automation

`ACC-1` to `ACC-3` ask that a screen reader can read the document and use every control. The editor
already describes itself. macOS hands that description to VoiceOver in `HostMac.mm`
(`WRElement`, `WRTextElement`, `elementOf`); Windows has nothing yet.

What you can use, all through `TextInputClient` in `Adapter.h`, on the main thread and without a lock:

| Call | Gives |
|:--|:--|
| `accessible()` | The tree of `ui::Accessible`: role, name, value, rectangle in the area, enabled, focused, on, id, children |
| `press(id)` | Clicks the control with that id. Then invalidate the area; the next idle event runs what it asked for |
| `document()` | The text of the story being edited and its selection, as UTF-16 positions |
| `select(range)` | Changes the selection and scrolls to it |
| `rectOf(position)` | The caret rectangle of a position |

A way to do it:

1. In `inputProc`, answer `WM_GETOBJECT` with `lParam == UiaRootObjectId` by
   `UiaReturnRawElementProvider` with a provider for the area. Its `HostRawElementProvider` comes from
   `UiaHostProviderFromHwnd`, so that 4D's own window stays in the tree.
2. Fragments (`IRawElementProviderFragment`) made from the tree each time they are asked for. Keep an area id and a
   path, never a pointer into the editor: the area may be closed between two calls.
3. `IInvokeProvider` for buttons, `IToggleProvider` for toggles and check boxes, `IValueProvider` for fields and
   choices, `ITextProvider` and `ITextRangeProvider` for the role `text`. The first five methods that Narrator needs
   are `DocumentRange`, `GetSelection`, `GetText`, `Move` and `GetBoundingRectangles`.
4. `UiaRaiseAutomationEvent` for a changed focus and selection, only while `UiaClientsAreListening()`.
5. `uiautomationcore.dll` is a system DLL and may be imported.

Two limits that macOS has too: the tree exists while the area has the keyboard, and it gives text without its
formatting. Both are gaps against `ACC-1`. Check with Accessibility Insights and with Narrator.

## 4. What to check in particular

### Drawing

`present()` in `HostWin.cpp` puts the pixels into 4D's device context. Run `gui_form` at **100%, 150% and
200%** scaling and look at the screenshots and at the screen. The area must be in place, the right way up,
clipped and sharp. `backingScale()` reads the device context's transform and falls back to
`LOGPIXELSX / 96`. Drag the window to a display of another scale, and repeat in a project that uses
Fluent UI. Look at dark appearance (`AppsUseLightTheme`) and at a contrast theme (`SPI_GETHIGHCONTRAST`).

### Fonts and vertical text

- The core maps old font names and falls back per script. Check a document with ＭＳ 明朝, Yu Mincho and
  Meiryo in horizontal and **vertical** writing: brackets, ー, small kana and 、。 must be in their vertical forms, and tate-chu-yoko upright.
- Text with ruby, emphasis marks and a line grid. `writectl convert a.docx a.pdf` is the fastest way to look.
- An emoji and a character outside the basic plane (𠮷): one press of Backspace deletes it whole.

### Japanese input

`gui_ime` must leave `日本` in the document. Then by hand with the Microsoft IME: click in the text, type
`nihon`, convert, commit. The first key must not be lost, and the candidate window must be beside the
text, also in vertical writing, at 150% and after scrolling. Escape cancels. Close the form while
composing: no crash, and the window works normally (its procedure is restored). Undo removes the whole word.

In vertical writing also check, by hand: the composition stands upright, goes on in the next column when it is long, and the view
follows its caret. A click elsewhere commits it once, not twice (`WinTextInput::discard`), and the arrows and dragging select after that.
`place()` tells the input method the direction with a font turned by 270°. The candidates are vertical then.

While candidates are chosen there is no caret, and the clause has a thick line (`GCS_COMPATTR`). Click a menu or a button of the area, then
type at once: the input method must still work. On macOS it did not, because the click took the focus from the input view.

4D gives its windows an input context only while one of its own fields is edited. `lendContext()` gives the window one while the
area takes text: without it no input method opens. `gui_ime` stops when there is none.

This differs from macOS: there a hidden view takes the keys, here 4D sends key events to the area and only
the composition is caught.

### Keyboard

The keys follow the system since 24 December 2026: `ui::convention()` in `editor/Editor.h`, the table in
`docs/manual/03-editor.md`. Tried on Windows with real key presses on 24 December: Page Up/Down move the caret, Ctrl+↓ goes to the start of
the next paragraph, Ctrl+Y, L, E, R, J and H, F3, Ctrl+Insert, Shift+Insert, Shift+Delete, and Enter on the keypad as Enter.
4D's menu shortcuts take none of these, nor Ctrl+B, I, U, Z.
`gui_window` answers the question to save when a `cs.Write.Window` closes, but runs the method of the close box; a real click on it was tried by hand.

### Clipboard and drag and drop

- Copy to Word and back: RTF, HTML with colours, and between two areas the native fragment with tables and references.
  `wrapHtml()` writes byte offsets, so test with Japanese text.
- Paste a picture from another program (`pngOfDib()`).
- Drag text within the area, to a second area on the form; drop a picture file and a document from Explorer.

### Printing

- 4D refuses the PDF destination (3) on Windows. The tests use **Microsoft Print to PDF** with the file destination (2).
- An area on a printed form needs `SET PRINT OPTION(Legacy printing layer option; 1)`. 4D's default
  printing layer never asks the area to draw. `gui_print` sets it.
- `WinPrinter` renders at up to 600 dpi for the printer that 4D has chosen. macOS prints vectors. The sheet
  is the whole paper: the printer's offset is subtracted. Text must be sharp, the margins right and the paper white.
- `WR PRINT MERGE` with 3 records is **one** job. On paper: copies, both sides, black and white, landscape, and Cancel in the dialog.

### Files, pictures, network, spelling

- Open and save paths with Japanese characters, longer than 260 characters, and on a network share.
- PDF pictures use `Windows.Data.Pdf`, BMP and TIFF use WIC (`System_win.cpp`). Insert one of each.
- `download()` uses WinHTTP. It follows redirects itself and checks every address with `publicUrl()`:
  `http:`, `file:`, `localhost`, `10.0.0.1` and a redirect to any of them must be refused.
- `misspelled()` uses `ISpellChecker`: languages without an installed dictionary must mark nothing.

### The rest by hand

- Every menu and panel by keyboard, in English and Japanese; Tab order; the window at its smallest size.
- Open an exported document in Word for Windows, change it, save it, and open it again in the area. Word must not
  offer to repair it. **Word has not been tried on macOS either.**
- A document from 4D Write Pro (`.docx` saved by it), and one with tracked changes, a table across pages and footnotes.
- A clean Windows computer without Visual Studio: text must lay out, which proves the ICU data is found.

### Added on macOS on 24 December 2026

Tried on Windows the same day, at 200%, but for client/server.

`tools/run_gui_tests.py` has three new tests: `gui_tooltip`, `gui_template`, `gui_print_vertical`.

- **Tooltips** are drawn by the editor. `eAE_Idle` asks 4D for the pointer, to take the tooltip away when it left the area.
  `gui_pointer` moves the pointer through PowerShell, in 4D's screen coordinates; right at 200%. Its picture makes 4D draw
  the form, so the test passed while no tooltip came to the screen. `PA_RedrawArea` corrected that.
- **Printing a form** draws one picture for each 2,000 points on Windows. No seam with bands of 130 points; an area of more than 2,000 was not printed.
- **Hyphenation**: `resources/hyphenation` is compiled in. German is the largest, 270 KB in short strings.
- **Templates**: `gui_template` writes `writeArea_.4wwt` beside the structure file and removes it.
- **Client/server**: templates go through `PA_SendDocumentToServer`. Nobody tried that yet, on either system.

## 5. Facts learned on macOS

- The area type is `4D Write`, with a space and a digit first. 4D 21.3 accepts it.
- Real parameters are `&8` in the manifest. `&R` is 4D's old 10-byte type and gives garbage.
- An area in a form starts with event 602 (`eAE_InitAdvancedProperties`), not 16. 4D then sizes it in several
  steps, from nothing. Scrolling must wait until there is room (`reveal()`).
- 4D does not always send the mouse up. `PluginArea.cpp` asks the system whether the button is down.
- 4D may send Deselect (22) while the area's text input still has the focus. It is ignored then.
- A 4D command that fails inside the plugin stops the method that called the plugin, silently.
- Do not call 4D's `GET SYSTEM FORMAT` from the plugin.
- Pointer parameters (`&Z`): in interpreted code the parameter is the pointer itself, in compiled code a
  `PA_Variable`. `setPointer()` in `Marshal.cpp` handles both. Getting this wrong crashes compiled 4D only.
- `PA_ExecuteObjectMethod` in the SDK leaves a byte of two variables unset, and 4D crashes at random.
  `callObject()` in `SdkHost.cpp` makes the same call with cleared variables.
- `Open external window` no longer exists in 4D 21. `cs.Write.Window` replaces it.
- Printing a form makes a second instance of the area.
- tool4d reports 0 × 0 for every SVG picture. 4D itself measures them.
- Skia built without sanitizers lays out containers differently from code built with AddressSanitizer:
  `svgSize()` avoids one such call. An ASan report inside Skia is probably this.

## 6. Where things are

| Part | Files in `Write/src` |
|:--|:--|
| Windows: drawing, printing, clipboard, input method, spelling, download | `plugin/HostWin.cpp` (macOS: `HostMac.mm`; interface: `Adapter.h`) |
| Area events, record field, full window, drag and drop | `plugin/PluginArea.cpp` |
| Arguments of the commands, calls to 4D | `plugin/Marshal.cpp`, `plugin/SdkHost.cpp`, generated `core/Tables.inc` |
| The 173 commands, without 4D | `commands` |
| Document, styles, undo | `core` |
| Fonts, shaping, line breaks | `typography` |
| Lines, pages, tables, vertical text | `layout` |
| Screen, PDF, pictures | `render` |
| Native format, DOCX, RTF, HTML, text | `formats` |
| Editor: menus, panels, rulers, keys | `editor` |
| 4D tests | `../Write-test/Project/Sources/Methods/{test_*,gui_*}` |

`writectl run script.jsonl` runs the same commands outside 4D, and `writectl convert a.docx a.pdf` renders a
file. `writectl snapshot a.4ww a.png` draws the editor with its menus and panels, without 4D. If `writectl` works and the plugin does not, look in `plugin`.

## 7. Done means

- [x] The build has no errors, and `link_closure` lists only declared components.
- [x] `dumpbin /dependents` shows system DLLs only: no `VCRUNTIME`, `MSVCP` or `api-ms-win-crt`.
- [x] All automated checks of section 2 pass, interpreted and compiled.
- [x] The UI Automation provider works with Narrator, or is listed as open in `docs/STATUS.md`.
- [ ] `gui_form` looks right at 100%, 150% and 200%.
- [x] Japanese input checked with the Microsoft IME, horizontal and vertical.
- [ ] Clipboard with Word, both ways. An exported document opens in Word without repair.
- [ ] Printing checked with Microsoft Print to PDF and with a real printer.
- [x] The other hand checks done, or listed as open with the reason.
- [x] After the build and with everything committed: `python scripts/package.py stage --platform windows --output .package-inputs`.
- [x] The Windows part of `docs/STATUS.md` filled in, with the Windows version, scaling and printer.

Report anything you could not do. A build that succeeds is not a test that passed.
