# Status

Version 1.0.0, in preparation. Nothing has been released yet. The Windows version builds and passes its automated tests, on one computer.

## Works on macOS

All 158 commands of 2004 and 15 new ones, the editor, printing, WriteKit, the tutorial and the documentation. Checked on 24 December 2026 on Apple silicon with 4D 21.3 LTS:

| Check | How to run it | Result |
|:--|:--|:--|
| Core, layout, files, commands, editor | `ctest --test-dir Write/build` | pass |
| The same with address and undefined-behavior sanitizers | build with `-fsanitize=address,undefined` | pass |
| Commands, classes and the examples of the manual in tool4d, interpreted and compiled | `python3 tools/run_4d_tests.py`, then with `--compiled` | pass |
| Tutorial in tool4d, interpreted and compiled | [tutorial](../Samples/WriteTutorial/README.md#check-it) | 32 of 32 steps |
| Tutorial in the window, in 4D | the same page, `tutorial_form_check` | 32 of 32 steps, an earlier build of the same day |
| Typing, clicking, Backspace, undo and a shortcut in 4D, and a scripted Japanese composition | `python3 tools/run_gui_tests.py gui_form gui_ime` | pass |
| The Japanese input method of macOS in 4D: typing, a switch to vertical text through the menu, converting, a click, Shift and the arrows | `python3 tools/run_gui_tests.py gui_ime_system` | pass |
| Vertical text in 4D: the arrows with Shift, clicks, typing | `python3 tools/run_gui_tests.py gui_vertical` | pass |
| Records, full window and printing in 4D | `python3 tools/run_gui_tests.py gui_record gui_full gui_print` | pass |
| Pipeline scripts | `python3 tools/run_pipeline_tests.py` | 240 tests pass |
| The signed macOS package, unpacked, in tool4d | `python3 tools/package_local.py` | signature valid, 32 of 32 tutorial steps |

The package is universal and signed, but **not notarized**: Gatekeeper rejects a downloaded copy. The Intel code passed the native tests in Rosetta on 23 December; it was not run on an Intel Mac.

### Test macOS again

The Windows work changed shared code after these checks:

| File | Change |
|:--|:--|
| `plugin/PluginArea.cpp` | **Drag and drop from other programs**: the area refused every drop, because `PA_GetDragPositions` gives 0, 0 except for `eAE_Drag`. It now reads the position from the event. macOS runs the same code, so try a drop there. Text comes from `com.4d.private.text.utf16` first, HTML also from `com.4d.private.text.html` |
| `plugin/Adapter.h`, `plugin/PluginArea.cpp` | `positionAt()`, and `TextInput::rest()`, which on macOS ends the input as before |
| `editor/Editor.cpp` | `press()` closes an open menu first: the menu could take the click and run another command. A label is read as what it shows, so that numbers in panels are read |
| `formats/RtfRead.cpp` | A PostScript font name of TextEdit becomes its family also when the font is not installed |
| `layout/Layout.cpp` | A missing `<iterator>` |
| `editor/Editor.cpp` | In the normal view a page of vertical text after a horizontal section was cut too short, so that a click near its foot went to the next page |
| Tutorial | Lesson 6 takes a Japanese font that the computer has. `tutorial_form_check` waits until the area is ready |

### Speed

`Write/build/write_bench`, release build:

| | Measured | Budget |
|:--|--:|--:|
| 10,000 paragraphs, then DOCX | 348 ms | 5 s |
| Open a DOCX of 89 pages and lay it out | 65 ms | 2 s |
| Key press to repaint, median, 177 pages | 7 ms | 16 ms |
| Key press to repaint, 99th percentile | 14 ms | 50 ms |
| **Memory of the model and layout, times the size of the document's JSON** | **47 ×** | **4 ×** |

Memory is over the budget of `DESIGN.md`: about 94 MB for 10,000 paragraphs. `write_bench` ends with an error because of it.

## Windows

24 December 2026. Windows 11 Home 10.0.26300 for ARM, in a virtual machine with two processors on Apple silicon, so
the x64 plugin ran under emulation. 4D 21.2 (x64), Visual Studio 2022 with ClangCL, display at 200%.
By hand it was **not tested on an x64 computer**; the
Build and Test workflow passed the native and 4D tests on one, without windows, for commit b98c5ff.

| Check | Result |
|:--|:--|
| Build, `link_closure`, system DLLs only | Pass |
| `ctest` | Pass, 98 of 98 in `write_tests`. The slowest case of `html_bombs` takes 7 to 8 s here |
| 4D tests, interpreted and compiled | Pass |
| `gui_form`, `gui_ime`, `gui_vertical`, `gui_record`, `gui_full`, `gui_print` | Pass at 200%. `gui_form` also at 100% (`__COMPAT_LAYER=DpiUnaware`) |
| Tutorial in tool4d, interpreted and compiled, and in the window (`tutorial_form_check`) | 32 of 32 steps |
| The eight menus and the Find and Link panels, in Japanese, with real keys | Pass. The first menu needs a click: see below |
| **Microsoft IME**, typed with real key presses, vertical and horizontal: convert, candidates, commit, Escape, Undo; a composition of two columns; a click elsewhere, then Shift and the arrows, and dragging; typing after a button and after a menu; a field of 4D, then the area again; the form closed while composing | Pass, after a fix: 4D gives its windows no input context, so no input method could be opened in the area before. The candidates are vertical beside a column |
| Drag and drop with the real mouse: a selection within the area; a picture and a DOCX from Explorer; text, RTF and HTML from another program | Pass, after a fix |
| `package.py stage` | Pass in a scratch clone with these changes committed |
| UI Automation | Checked with a .NET client: tree, names, toggles, menus, panels, text by character, word, line and paragraph, selection, search, points, events, a locked document, and a form closed while the client held on |
| Ctrl+A, B, C, I, U, Y, Z, Home and End | Reach the area |
| ＭＳ 明朝, Yu Mincho and Meiryo, horizontal and vertical; ruby, emphasis marks, tate-chu-yoko, 𠮷 and an emoji | Right, by eye, in pictures from `writectl` |
| BMP, TIFF and PDF pictures | Drawn |
| Paths in Japanese, over 260 characters, and `\\localhost` | Read and written by `writectl` |
| `download()` | `http:`, `file:`, `localhost` and private addresses refused; a redirect to a public address followed. A redirect to a refused address was not tried |
| Spelling | Marks errors in English; marks nothing without a dictionary |
| Microsoft Print to PDF | A form, and three documents in one landscape job |

### Speed on Windows

`write_bench` under emulation, so these times say little about a real computer:

| | Measured | Budget |
|:--|--:|--:|
| 10,000 paragraphs, then DOCX | 714 ms | 5 s |
| Open a DOCX of 100 pages and lay it out | 135 ms | 2 s |
| Draw a page at 200% | **105 ms** | 100 ms |
| Key press to repaint, median | **28 ms** | 16 ms |
| Key press to repaint, 99th percentile | **50.3 ms** | 50 ms |
| Memory of the model and layout, times the size of the document's JSON | **44 ×** | 4 × |

### Open

- **Narrator** and Accessibility Insights: not tried. UI Automation gives no formatting, and the items of an open
  menu can be read but not invoked: the arrow keys and Enter work. The tree exists while the area has the keyboard.
- 150% scaling, a second display, Fluent UI, a contrast theme.
- Other input methods than that of Microsoft for Japanese, and the candidate window at 150%.
- Clipboard with Word, and Word opening an exported document: Word is not installed.
- **No key opens the menu bar**, on macOS either: people need the mouse for the first menu, then the arrow keys work.
  The owner decided on 24 December 2026 to leave it so.
- A bitmap dragged from a program that offers no file: 4D gives the plug-in no format that it can read.
- Dragging to a second area. The other panels, and English, by keyboard. The window at its smallest size.
- A real printer: copies, both sides, black and white, Cancel in the dialog.
- Documents saved by 4D Write Pro. A clean computer without Visual Studio.
- `package.py stage` in this repository: it wants everything committed, and `cmake` on the `PATH`.
- `tools/run_pipeline_tests.py` does not run on Windows: it needs `fcntl`, symbolic links and `/` in paths. CI runs it on macOS.
- `writectl convert` writes the right file but ends with exit code 2170 when a document holds a PDF picture. The same
  library calls in another program end with 0. The cause is not known.

## Decision for the owner

**Keys on macOS.** The keys follow the original 4D Write. Command + arrows, Home and End differ from other Mac applications. [The table](manual/03-editor.md#the-keyboard) lists them.

## Not done

- **Release**: the workflows are in place and were never run. Windows signing waits for [the policy entry](https://github.com/miyako/4d-windows-signing/pull/148). The Apple secrets of this repository are not set.
- **Original documents** cannot be read. The [migration guide](migration/README.md#old-documents) has the ways around it.
- Automatic hyphenation, hanging punctuation, regular expressions in Find
- Templates cannot be saved through area properties 10 and 11
- No selection handles for touch, no tooltips, and the ruler does not move margins
- Text cannot be dragged to other objects of a form
- A window opened with `cs.Write.Window` closes without asking to save
- A form prints an area up to 14,400 points high, always as horizontal pages, and without pictures placed on the page
- PDF pictures are drawn by the system, not by PDFium as `DESIGN.md` says
- Screen readers get the text only while the area has the keyboard, without its formatting

### What files lose

- **DOCX**: charts, SmartArt, embedded objects and macros are left out; text boxes and equations become text; endnotes become footnotes
- **RTF**: titles and descriptions of tables; references become text; SVG becomes PNG
- **HTML**: tab stops, the line grid, the page number format; page pictures move into the text; importing draws all borders of a cell when only one is given

`WR Get import report` lists what an import left out.

## Not tested

- Dragging over vertical text with a trackpad in 4D, and where the candidate window opens beside a column
- Input methods other than the Japanese one of macOS
- Menus and panels with the mouse in 4D
- VoiceOver
- Exported files in Word, Pages or LibreOffice
- Comparison with the plug-in of 2004, or with one of its documents: the manuals were the only source
- The export methods of the migration guide in 4D 2004, and its way through 4D Write Pro
- A real printer: prints went to PDF
- Client/server
- A thread sanitizer
- The Japanese, French, German and Spanish texts, by a native speaker
