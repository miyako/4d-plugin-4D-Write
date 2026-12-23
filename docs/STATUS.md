# Status

Version 1.0.0, in preparation. Nothing has been released yet, and the Windows version has not been built.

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

Not built, not tested. All sources except two were checked for syntax with a Windows cross-compiler. The [handover](WINDOWS-HANDOVER.md) has the steps, and its [last section](WINDOWS-HANDOVER.md#7-done-means) lists what must be true. The UI Automation provider for screen readers is missing.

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
