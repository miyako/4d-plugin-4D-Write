# 4D Write Next: implementation specification

Dec 23, 2026 · @keisuke miyako

## 1. What to build

Build a modern replacement for the 4D Write plug-in: existing 4D code that calls `WR` commands keeps working, on a new Unicode document engine with DOCX, Japanese vertical writing and a current editor. Compatibility comes first, and it means existing code and forms. It does not mean reading old 4D Write files or copying the original’s exact look. Where a modern convenience conflicts with documented `WR` behaviour, the documented behaviour wins unless this spec says otherwise.

There are four deliverables:

1. **Document engine.** A C++20 library with the model, editing transactions, layout, rendering and file formats. It builds and runs with no 4D and no user interface.
2. **`WR` compatibility layer.** All 109 original commands, their numbers, properties, events and errors, translated to the engine.
3. **Editor.** A 4D plug-in area, plus an external window, with native text input, accessibility and high-DPI rendering.
4. **WriteKit.** A 4D component with readable classes over the same public commands.

### How to read this spec

- **Must** is required for release. **Should** is expected; record a reason in the pull request if you skip it. **May** is optional.
- Requirement IDs such as `TXT-3` are stable. Use them in test names, commits and issues.
- A number marked *(proposed)* is a starting value chosen here. Confirm it during WP-0.
- Items marked *(verify)* depend on original behaviour that the public manuals leave unclear. They are collected in section 24.

### Which source wins

| Question | Authority |
| --- | --- |
| Command names, parameters, constants, menu numbers, errors | 4D Write 2004.6 Language Reference |
| Unicode behaviour and anything 2004.6 leaves open | The later [4D Write v11 reference](https://documentation.help/4D-Write/), which already covers Unicode mode |
| Workflows and what the user sees | 4D Write 2004 User Reference |
| Host lifecycle, callbacks, parameter passing | [4D Plug-in SDK](https://github.com/4d/4D-Plugin-SDK) |
| Everything else | This document |

If a manual contradicts this spec on original behaviour, stop and raise it. Do not silently pick one. The manuals also contradict themselves in places; section 7.8 lists those cases and says which reading to use.

## 2. Decisions

These decisions are fixed for v1. Changing one is a specification change, not an implementation detail.

### 2.1 Product decisions

| ID | Topic | Decision | Why |
| --- | --- | --- | --- |
| D-1 | Language | C++20 throughout. No Rust. | One toolchain; the SDK is C. |
| D-2 | Default save format | DOCX when neither a type nor a recognised extension is given. Area property 102 restores the native default. | Interchange is the main reason to modernise. |
| D-3 | Native format | Versioned ZIP package, `.4ww` for documents and `.4wwt` for templates. | `.4wt` is already the [legacy template extension](https://documentation.help/4D-Write/CMU89218.HTM), so reusing it would make two formats look alike. |
| D-4 | Original 4D Write files (`.4w7`, `.4wt`, and their blobs and pictures) | Not supported: no reader, no writer, no migration tool. The plug-in recognises them only to return error 1101 and to avoid overwriting them. | Product owner’s decision. See 11.5. |
| D-5 | Word 97–2003 `.doc` | Optional, separately installed converter. The core ships the interface and returns error 1110 without it. Never write DOCX bytes to a `.doc` file. | Keeps an office suite out of the plug-in. |
| D-6 | Editor toolkit | Editor chrome is drawn with Skia from a small retained widget set. Dear ImGui is allowed only in internal debug tools. | Its [README](https://flutter.googlesource.com/third_party/imgui.git/+show/ac06ad7b48f196d206c867a0638f65a723196cb2/docs/README.md) says accessibility, text shaping and right-to-left text are not supported. This spec requires all three. |
| D-7 | Vertical writing | Set per section. Menu command 9001 applies it to the whole document. | Mixed documents need it, and DOCX stores it the same way. |
| D-8 | Comments and tracked changes | Not in v1. Stable IDs are reserved in the model. DOCX import takes the final text and reports what it removed. | Keeps the future open at low cost. |
| D-9 | New features | Separate `WR Extensions` theme and separate number ranges. Original numbers are never reused. | Protects existing code. |
| D-10 | Python | Build-time code generation and tests only. Never at run time. | No runtime dependency for customers. |
| D-29 | Visual match with the original | Not required, for documents or for the interface. Line and page breaks, spacing, icons and control layout may all differ. Values that code sets or reads, such as margins, sizes and positions, must still be right. | Product owner’s decision. New fonts and text engines change line breaks anyway. |

### 2.2 Compatibility corrections

Each of these replaces something in the source proposals that would have broken existing code or produced an invalid file.

| ID | Correction |
| --- | --- |
| D-11 | New error codes start at **1101**. Code 1100 already means that [some pictures could not be imported from a Word document](https://documentation.help/4D-Write/CMU89156.HTM). |
| D-12 | Existing errors keep their codes: invalid area is **1022**, unknown menu command is **1092**, reserved stylesheet is **1094**. No new code duplicates them. |
| D-13 | Zoom stays on area property **13** and as-you-type spellcheck on area property **16**. Both [already exist](https://documentation.help/4D-Write/CMU89479.HTM), so no extension number is added for either. |
| D-14 | Type code `ASCU` means UTF-16 and `ASC8` means UTF-8, as in the [v11 reference](https://4d.developpez.com/documentation/4DDocV11/CMU/CMU89219.HTM). |
| D-15 | The private PNG chunk that carries a document is named `wrDC`. The proposed name `4dWr` is invalid, because PNG chunk names may contain only letters. |
| D-16 | 4D data inside DOCX goes in a standard custom XML part under `/customXml/`, so that Word can keep it when it saves. |
| D-17 | Minimum systems follow what 4D 21 supports: Windows 11 and macOS 14. See 3.3. |
| D-18 | `WR SAVE DOCUMENT` must refuse to overwrite a legacy binary file with a new-format one. It returns error 1116. The old file may be the only copy. |
| D-19 | Hyphenation uses Liang’s method in our own code, with the patterns of the tex-hyphen project. Decided on 24 December 2026 instead of the `hyphen` library: it is one short function, and each pattern file has a licence that we could check. |

### 2.3 Decisions from the 2004 manuals

These follow from the 2004.6 Language Reference and the 2004 User Reference. All three proposals missed or contradicted them.

| ID | Decision |
| --- | --- |
| D-20 | Register the plug-in area type as **4D Write**. Existing forms select that name, and existing code opens windows with `Open external window (...; "_4D Write")`. A type called `Write` would break both. |
| D-21 | A form area must load from and save to the field named after it plus an underscore: area `Letter`, field `Letter_`. This is how most applications store documents. See 11.6. |
| D-22 | Where the manual gives two numbers for a menu constant, use the one in the Constants chapter. Compiled code holds those values. See 7.8. |
| D-23 | HTML and RTF expressions are raw code passed through on export. They are never computed and never shown as formatted text. See 15.1. |
| D-24 | `WR Insert picture area` inserts a whole 4D Write document held in a picture. It is not a picture reference. |
| D-25 | `WR ON ERROR` and `WR Error text` take no area. The error method is global and receives area, number and text. |
| D-26 | Reuse three more original errors: **1074** for a blob of the wrong kind, **1017** for a picture that holds no document, and **1014** when no printer is selected. |
| D-27 | References are computed when a document opens, as before. `WR PRINT` does not compute them. See 15.2. |
| D-28 | Locking a command stops the user, not the developer. `WR EXECUTE COMMAND` still runs a locked command. |

## 3. Scope and platforms

### 3.1 In v1

- All 109 commands in Appendix A, the obsolete `WR O` aliases, all original menu numbers, properties, events, frames and error codes.
- Form areas that load and save their matching field, offscreen areas and an external editor window.
- Unicode text everywhere, 32-bit integers, no 32,000-character limit.
- Real tables, multilevel lists, sections, columns, headers and footers, footnotes, bookmarks and a table of contents.
- DOCX, RTF 1.9.1 and HTML5 import and export. PDF, SVG, PNG and JPEG export. Plain text both ways.
- Field and expression references, mail merge and printing.
- Japanese horizontal and vertical writing: IME, ruby, bouten, tate-chu-yoko, kinsoku and line grid.
- Bidirectional text, font fallback and international line breaking.
- Light and dark appearance, per-monitor DPI, gestures and accessibility.
- Autosave and crash recovery.
- WriteKit, tutorial project, manuals and a generated compatibility matrix.

### 3.2 Not in v1

- Real-time collaboration, comments and tracked changes.
- Macros, embedded scripting and form controls.
- Editing SmartArt or charts, grammar checking, OCR and PDF text import.
- A browser-based editor. HTML is an interchange format, not the model.
- Writing PICT or EMF.
- Reading 4D Write Pro `.4wp` files directly. Use DOCX between the two.

* Reading, writing or converting original 4D Write documents, templates, blobs and area pictures.
* Matching the original’s appearance or pagination.

### 3.3 Platforms

| Item | Requirement |
| --- | --- |
| 4D | 4D 21 LTS or later |
| macOS | 14 Sonoma or later, universal binary (Apple silicon and Intel) |
| Windows | Windows 11 x64, and Windows Server 2016 to 2025 for server use |
| Plug-in | `Write.bundle`, area type name `4D Write` |
| Component | `WriteKit.4dbase` |

The operating systems come from [4D 21.1’s minimum requirements](https://us.4d.com/211-lts). 4D [no longer certifies new versions on Windows 10](https://blog.4d.com/?p=68950). The requirements page does not name processors, so confirm Intel Mac support in WP-0 *(verify)*.

## 4. Architecture

*Diagram: Every change to a document goes through the Area API (Architecture: layers and the direction of calls)*

+ 4D host process
  + 4D methods and WriteKit
  + Form area or external window
+ SDK adapter and WR commands · Decode parameters, convert units, map errors. · No document logic here.
+ Editor · Caret, selection, IME, panels, gestures, · accessibility. No file formats here.
+ Area API · Validates first, then changes the model in one undoable transaction
+ Document model · Plain C++ values with no 4D, Skia, UI or file-format types
+ Layout · Shaping, lines, tables, pages. · Reads the model, never changes it.
+ Reference engine · Fields, expressions and mail merge. Stores cached values in the model.
+ Format adapters · Native, DOCX, RTF, HTML, · text. Every loss goes in · the import report.
+ Renderer · Skia for screen, print, PDF, SVG and PNG
+ Host bridge · The only route back into 4D. · Tests use a fake one.
+ Files and blobs · Identified by content, written atomically
+ 4D methods and WriteKit → SDK adapter and WR commands
+ Form area or external window → Editor
+ SDK adapter and WR commands → Area API
+ Editor → Area API
+ Area API → Document model
+ Document model → Layout
+ Document model ↔ Reference engine
+ Document model ↔ Format adapters
+ Layout → Renderer
+ Reference engine ↔ Host bridge
+ Format adapters ↔ Files and blobs

Commands and the editor are two callers of the same Area API, so both get the same validation, undo and events.

### 4.1 Layer rules

| ID | Rule |
| --- | --- |
| `ARC-1` | The model must not include headers or types from the 4D SDK, Skia, Cocoa, Win32 or any format library. CI checks this by building the engine target alone. |
| `ARC-2` | Layout must be a pure function of model, fonts and page settings. The same input gives the same output, whatever the thread count. |
| `ARC-3` | Rendering consumes layout output. It never becomes document state. |
| `ARC-4` | One layout engine must serve editing, preview, printing and export. |
| `ARC-5` | Command handlers must stay thin: check the area, check parameters, convert units, call the Area API, set the error, fire events. |
| `ARC-6` | All calls into 4D must go through the host bridge. No other code calls the SDK. |
| `ARC-7` | No C++ exception may cross the plug-in boundary. |
| `ARC-8` | Format adapters must not touch selection, undo or view state. |

### 4.2 Host bridge

This interface is the only way back into 4D. The plug-in implements it with the SDK; unit tests implement it with a fake.

```cpp
struct HostBridge {
  virtual ~HostBridge() = default;
  virtual Result<Value>   evaluateExpression(std::u16string_view expr) = 0;
  virtual Result<Value>   fieldValue(FieldRef field) = 0;
  virtual Result<int32_t> callMethod(std::u16string_view name,
                                     std::span<const Value> args) = 0;
  virtual Result<void>    forEachRecord(int32_t table,
                                        function_ref<bool(int32_t)> visit) = 0;
  virtual Result<Bytes>   readAreaField(AreaBinding binding) = 0;
  virtual Result<void>    writeAreaField(AreaBinding binding, Bytes data) = 0;
  virtual void            setOkVariable(bool ok) = 0;
  virtual bool            isMethodAllowed(std::u16string_view name) = 0;
  virtual bool            isPreemptive() const = 0;
  virtual Path            recoveryFolder() const = 0;
  virtual std::string     uiLanguage() const = 0;
};
```

### 4.3 Areas and sessions

- `ARC-9` Each area must own its document, caret, selection, undo history, zoom, scroll position, panels and event methods. Opening one file in two areas gives two independent documents.
- `ARC-10` Destroying an area must cancel its background work and release its input adapters, surfaces and subscriptions before the call returns.
- `ARC-11` The SDK reports area size in [16-bit coordinates](https://github.com/4d/4D-Plugin-SDK/blob/master/4D%20Plugin%20API/PublicTypes.h) and has no area event for pinch, touch or appearance changes. The editor must therefore host a native child view: `NSView` on macOS, `HWND` on Windows. Gate G1 proves this works inside 4D.

## 5. Document model

### 5.1 Structure

```text
Document
  info        title, subject, author, company, comment
  settings    language, default tab, unit, widow/orphan, first page number
  styles[]    character | paragraph | table | list
  numbering[] multilevel list definitions
  assets{}    pictures, keyed by SHA-256 of the original bytes
  sections[]  always at least one

Section
  page        width, height, margins, binding, facing pages, dead margins
  columns     count, spacing, separator, balance last page
  writingMode horizontal-tb | vertical-rl | vertical-lr
  numbering   start value or continue, format
  stories     body, plus header and footer for first, left and right pages

Story    -> Block[]
Block    =  Paragraph | Table | FloatingObject
Paragraph   styleId, direct properties, list reference, Inline[]
Inline   =  TextRun | Reference | Hyperlink | InlinePicture | Break | Tab
         |  SoftHyphen | Ruby | FootnoteRef | BookmarkStart | BookmarkEnd
Table       column grid, styleId, borders, header rows, row split policy
Row -> Cell gridSpan, rowSpan, vertical alignment, shading, Block[]
```

### 5.2 Model rules

| ID | Requirement |
| --- | --- |
| `MOD-1` | Sections, blocks, rows, cells, pictures, references, bookmarks and styles must have stable IDs that do not depend on position. Runs do not need them. |
| `MOD-2` | All geometry must be stored in points as double-precision values. |
| `MOD-3` | Every character and paragraph property must be either set or unset. The effective value comes from document defaults, then the paragraph style chain, then the character style chain, then direct formatting. |
| `MOD-4` | Adjacent runs may merge only when their formatting and meaning are identical. |
| `MOD-5` | Identical pictures must be stored once, by content hash. A logo repeated in headers and merge output takes space once. |
| `MOD-6` | Comments and revisions found on import must be reported, never dropped silently. |
| `MOD-7` | Vertical writing, tables and footnotes must be in the model from WP-1, even though their editing tools arrive later. |

**Page pictures repeat.** A page picture is placed on one page, on every page, on right pages or on left pages. The model must store which, not just a page number. See 13.1.

### 5.3 Character properties

Font family (with separate East Asian and complex-script slots), size, bold, italic, underline style and colour, strikethrough and colour, superscript or subscript, capitals or small capitals, shadow and colour, text colour, background, highlight, character spacing, kerning, ligatures, language, link appearance, user property, style, emphasis mark, text orientation and tate-chu-yoko.

### 5.4 Paragraph properties

Alignment, left, right and first-line indent, space before and after, line spacing (multiple, at least, exact), tabs, borders, shading, bullet or list level, outline level 0–9, keep with next, keep lines together, widow and orphan control, page break before, language, direction and hyphenation.

### 5.5 Styles

- `STY-1` Setting text property 15 only assigns a stylesheet. `WR APPLY STYLESHEET` applies its formatting. These must stay two operations, as [documented](https://documentation.help/4D-Write/CMU89480.HTM).
- `STY-2` Editing a stylesheet must not reformat text until `WR UPDATE STYLESHEET` runs. WriteKit may offer live styles as an explicit option.
- `STY-3` Stylesheet numbers follow list order from 1. Deleting one renumbers those after it.
- `STY-4` Names are Unicode with no length limit, and duplicates are allowed.
- `STY-5` Deleting a reserved stylesheet returns error 1094. Editing one is allowed; the manual forbids only deletion.
- `STY-6` List the built-in stylesheets from a running copy. The manuals say they exist and are counted, but never name them *(verify)*.

* `STY-7` Each stylesheet property has an applied flag. A property that is not applied leaves the text as it was. This maps to the unset state in `MOD-3`.
* `STY-8` Pasting text brings its stylesheets along. A missing one is created and an identical one is reused. If the name exists with other properties, assign it but keep the text’s original look.
* `STY-9` Deleting a stylesheet leaves its text looking the same, with no stylesheet assigned.
* `STY-10` Stylesheets can be imported from another document, including ones with duplicate names.

### 5.6 Tables and lists

- `TBL-1` Tables must be model objects with row and column insert and delete, merge and split, borders, shading, cell margins, vertical alignment, fixed, percentage and automatic column widths, repeated header rows and row-split control.
- `TBL-2` Nested tables must survive import and export. Creating them in the editor is optional.
- `TBL-3` Old tab-based tables import as paragraphs. Command 9009 converts a selection of them to a real table.
- `LST-1` Lists must support nine levels, bullets, numbering formats, restart and continue. DOCX numbering must round-trip.

### 5.7 Transactions and undo

| ID | Requirement |
| --- | --- |
| `UND-1` | Every change must be validated in full, then applied as one transaction. A failed step leaves the document as it was. |
| `UND-2` | Undo must restore content, selection, caret and active frame. |
| `UND-3` | Typing must group by word. A new group starts after a caret move, a formatting change or a one-second pause *(proposed)*. |
| `UND-4` | Applying a panel, Replace All, creating a table and moving a picture must each be one undo step. |
| `UND-5` | Keep at least 100 steps, within a memory cap of 256 MB per area *(proposed)*. |
| `UND-6` | Area property 2 set to 0 must stop recording, as before. |
| `UND-7` | Computing references and print merge are not undoable. Freezing references is. |

## 6. Compatibility contract

### 6.1 Types

| ID | Requirement |
| --- | --- |
| `TYP-1` | Original Integer parameters and results become Longint. String and Alpha become Text. Real stays Real. |
| `TYP-2` | Nothing may be cut at 31, 255 or 32,000 characters. Error 1024 is kept but never raised. |
| `TYP-3` | Arrays are resized only where the original resized them. |
| `TYP-4` | Values the original accepted must mean the same. Values it rejected may now be accepted, such as font sizes outside 9–255. |
| `TYP-5` | A font number is an index into the document’s own font table, stable within that document. It is never an operating system font ID. |

### 6.2 Text positions

| ID | Requirement |
| --- | --- |
| `TXT-1` | Every position in the `WR` language must count UTF-16 code units, so it matches 4D `Text` indexing. |
| `TXT-2` | `WR SET SELECTION` selects from [`first` + 1 to `last`](https://4d.developpez.com/documentation/4DDocV11/CMU/CMU89198.HTM). Equal values place the caret after character `first`. A `last` beyond the end selects to the end. |
| `TXT-3` | Positions count within one story. Table cells count in row order, left to right, and a merged cell counts once. |
| `TXT-4` | A reference, inline picture, break or footnote mark counts as one position. A hyperlink counts as its visible label. |
| `TXT-5` | Ruby text and bookmarks take no positions. |
| `TXT-6` | `WR Get text` returns CR between paragraphs, keeps tabs, and returns U+FFFC for each object in `TXT-4`. The manual [does not say](https://documentation.help/4D-Write/CMU89194.HTM) what the original returned for objects *(verify)*. |
| `TXT-7` | A position inside a grapheme cluster moves to the start of the cluster for `first` and to its end for `last`. The getter returns the adjusted value. |
| `TXT-8` | The caret must never split a surrogate pair or grapheme cluster. |
| `TXT-9` | `WR GET WORDS` uses ICU word boundaries for the run’s language. |
| `TXT-10` | Store and return text exactly as given, without Unicode normalisation. Find compares canonically equivalent text as equal. |

Counting rules from the manuals:

- `TXT-11` A selected reference is always one position long, whatever its value. This has been true since version 6.5.
- `TXT-12` The character count leaves out text shown by references and page numbers. It includes spaces and paragraph marks.
- `TXT-13` `WR GET WORDS` includes one trailing space in the last word and then returns 1 in `smartCutPaste`. Without a trailing space it returns 0.
- `TXT-14` `WR GET PARAGRAPHS` returns the paragraph mark’s position as the end. The manual’s loops set the selection to that value to reach the next paragraph, so this must work.
- `TXT-15` `WR Get text` returns an empty string when `last` is not greater than `first`.

### 6.3 Units, margins and colour

- `UNI-1` Commands use the document unit: 0 cm, 1 inch, 2 pixel (1/72 inch). Extensions add 3 mm and 4 point.
- `UNI-2` Left and right margin properties are distances from the dead margins. Convert them only in the command layer.
- `UNI-3` Treat first indent as an offset from the left margin, positive to the right. The Language Reference defines `wr first indent` (36) with the [same words as the right margin](https://documentation.help/4D-Write/CMU89480.HTM), which looks like a copy error. The User Reference shows it as where the first line starts, moving with the left margin. *Use this reading*.
- `UNI-4` Colours stay `0x00RRGGBB`, and -1 stays automatic. Transparency is available only through extension attributes.

* `UNI-5` `WR RGB to color` and `WR COLOR TO RGB` use components from 0 to 65535, not 0 to 255. Convert to and from 8 bits so that a round trip gives the same colour.
* `UNI-6` Setting the paper size in code switches to a virtual printer: dead margins become zero and the printable area equals the paper.
* `UNI-7` The first page number may be zero or negative. Pages numbered zero or below show no number. The manual uses this to start numbering on a later page.

### 6.4 Errors

| ID | Requirement |
| --- | --- |
| `ERR-1` | Every command must set the area’s error state. Success clears it. |
| `ERR-2` | Original codes keep their numbers and meanings. New codes are 1101–1199 and are listed in Appendix B. |
| `ERR-3` | If a call has no valid area, keep the error per 4D process, so two processes never read each other’s error. |
| `ERR-4` | `WR ON ERROR` must run after the command has finished, never in the middle of a change. |
| `ERR-5` | `WR Error text` takes only an error number, so its text follows the application’s interface language. |
| `ERR-6` | An offscreen area must never show a dialog. |

- `ERR-7` `WR ON ERROR (method)` installs one method for the whole application. It receives `$1` area, `$2` error number and `$3` error text. An empty name removes it.
- `ERR-8` Opening, saving, print options and print settings blobs must also set 4D’s `OK` variable: 1 on success, 0 on failure or when the user cancels a dialog. A cancelled dialog also returns an empty path.
- `ERR-9` `WR Direct find` works on a blob without opening an area. It returns the position, -1 if not found, or -2 if the blob is not a 4D Write document. It must read the text without layout, because its purpose is speed over many records.

### 6.5 Area identity

- `ARE-1` Public area references are 32-bit integers. The plug-in must never reuse one within a 4D session, so a stale reference cannot reach a newer area.
- `ARE-2` An unknown or deleted area returns error 1022, including deleting the same area twice. It must never crash.
- `ARE-3` Area 0 sets defaults for areas created later, wherever the original allows it.
- `ARE-4` Form-area references come from 4D. Confirm in gate G1 how the area variable and `PA_SetAreaReference` relate on 64-bit builds *(verify)*.

## 7. Commands, properties, menus and events

### 7.1 Contract files

The `contracts/` folder is the single source of truth for the public interface. A generator produces the plug-in manifest, the C++ dispatch table, constants, the compatibility matrix, reference stubs and test skeletons from it.

- `CON-1` CI must fail if generated files differ from what the contracts produce. Never edit generated files by hand.
- `CON-2` Every command entry must state its thread safety and whether it works offscreen. The generator rejects entries without both.
- `CON-3` Every signature must be checked against the manual page before its status can become `verified`.
- `CON-4` The generator must write the SDK’s [`manifest.json`](https://github.com/4d/4D-Plugin-SDK/tree/master/4D%20Plugin%20Wizard) form, including `threadSafe`. Commands without that flag cannot run in preemptive processes.

```json
{
  "name": "WR SET TEXT PROPERTY",
  "theme": "WR Text Manipulation",
  "legacySyntax": "WR SET TEXT PROPERTY (area; property; value)",
  "params": [
    {"name": "area",     "type": "longint", "dir": "in"},
    {"name": "property", "type": "longint", "dir": "in"},
    {"name": "value",    "type": "real",    "dir": "in"}
  ],
  "result": null,
  "errors": [1022, 1075, 1076],
  "threadSafe": true,
  "offscreen": true,
  "undoable": true,
  "compatibility": "exact",
  "differences": ["font size range is no longer 9-255"],
  "manualPage": "CMU89480",
  "tests": ["cmd_set_text_property"],
  "status": "planned"
}
```

`compatibility` is one of `exact`, `adapted`, `deprecated` or `unsupported`. Each `unsupported` entry needs written approval from the product owner.

### 7.2 What every command does

1. Resolve the area, or return 1022.
2. Check every parameter before changing anything.
3. Convert units and types.
4. Apply the change as one transaction, if undo is on.
5. Set the modified flag and mark layout dirty from the first changed block.
6. Set or clear the error state.
7. Queue events.

### 7.3 Behaviour worth stating

| Command | Requirement |
| --- | --- |
| `WR EXECUTE COMMAND` | Runs a menu command by number, even if it is locked. Commands that open a panel return at once. Menu and submenu numbers do nothing. Unknown number: 1092. Unavailable in the current state: 1107. Panel on an offscreen area: 1108. |
| `WR LOCK COMMAND` | Greys out a command for the user in one area only. Locking a menu greys the menu, but its shortcuts and toolbar buttons keep working until each command is locked. |
| `WR ON COMMAND` | The method runs instead of the command when a user picks it from a menu or toolbar. It receives area and command number. It does not run for locked commands or for `WR EXECUTE COMMAND`. |
| `WR GET COMMAND INFO` | Returns applied (0 no, 1 yes, 2 partly), value text, localised name and status (0 disabled, 1 enabled). |
| `WR UPDATE MODE` | 0 stops screen updates caused by commands and 1 resumes them. User actions still redraw. It is a simple switch and does not nest. Commands that return positions must still give correct values while updates are off. |
| `WR REDRAW` | Draws once without turning updates back on. |
| `WR SCROLL TO SELECTION` | Does nothing while updates are off. |
| `WR GET CURSOR POSITION` | Returns page, column, line and position, all counted from 1, for the start of the selection. Page uses the document’s own numbering. In vertical text, columns count from the right. |
| `WR GET CURSOR COORDINATES` | Returns horizontal, vertical and height in document units from the top left of the page. After a selection made in code, the cursor is at its end; after a mouse selection, where the button was released. |
| `WR SET FRAME` | Choosing a header or footer in Normal view switches to Page view. Each frame remembers its caret. |
| `WR TEXT ACCESS` | Mode 1 is read only and hides menus, rulers and zoom. Mode 0 does not bring them back; code must set document properties 2 and 10. It does not block drag and drop. |
| `WR Area to picture` | Optional `savedDoc` and `preview`. Returns a PNG of page 1 with the native document in a `wrDC` chunk. With `preview` 0, return a small blank PNG that still carries the document. |
| `WR Build preview` | Returns a page image with no document inside, at page size and 300 dpi. The original was a vector picture used for printing in forms, so a screen-resolution image is not enough. Area property 109 selects SVG or PDF. |
| `WR Insert picture area` | Inserts the document held in a picture at the end (1) or at the insertion point (0). Returns an error code, 0 for success. |
| `WR OPEN DOCUMENT` | A bare file name means the folder of the structure file. An empty path opens a dialog, in form areas only. `TEXT` shows an HTML file’s source. The type parameter returns what was actually found. |
| `WR SAVE DOCUMENT` | The type decides the format. Without a type, use the extension, then area property 102. The extension is changed to match the type, so `Report.RTF` saved as `HTML` becomes `Report.HTML`. Returns the real path. |
| `WR SAVE DOCUMENT` with `4WR7` | Keep the `.4W7` extension and write native content, subject to D-18. Existing code reopens the same path. |
| `WR LOCK DOCUMENT` | Blocks typing, cutting, pasting and formatting. Scrolling, copying, searching and printing still work. It is a courtesy lock, not encryption. |
| `WR GET DOCUMENT INFO` | Also returns creation and modification dates and times, and the lock state. The dates update on save. |
| `WR Find` | Returns 1 and selects the match, 0 if not found, or -1 if the area does not exist. |
| `WR Mouse to selection` | Returns 0 over text and 1 over a picture. In offscreen areas, coordinates are page coordinates. |
| `WR INSERT HYPERLINK` | Types are 0 method, 1 URL, 2 document. A method link passes `$1` area, `$2` label, `$3` the stored number. A document link replaces the current document, so ask to save changes first. If the target is missing, do nothing. |

Accept `RTF` and `PDF` with or without their trailing space. The original’s [silent fallback](https://kb.4d.com/assetid=4487) to native format when the space was missing is not worth keeping.

### 7.4 Obsolete `WR O` commands

The manual documents [49 of these](https://documentation.help/4D-Write/CMU89417.HTM), most with a named replacement.

- `OBS-1` Each must be registered and share the implementation of its replacement.
- `OBS-2` Where no direct replacement exists, as with `WR O MOVE PICTURE`, provide the nearest behaviour and mark it `adapted`.
- `OBS-3` When diagnostics are on, write one structured log line per call site: command, area, replacement.
- `OBS-4` Eleven commands removed in version 6.5 appear in old code with an R prefix and did nothing. Leave them out and list them in the migration guide.

* `OBS-5` `WR O ON MENU`, `WR O DO COMMAND`, `WR O EXPERT COMMAND` and `WR O MENU STATUS` use version 6.0 command numbers that the 2004 manual does not list. Return error 1092 for them until someone supplies the 6.0 table, and mark them `adapted`.
* `OBS-6` Obsolete commands use points and their own codes: 0 inches, 1 centimetres and 2 points for units, unlike document property 21. Convert each one separately.

### 7.5 Properties

All original numbers keep their meaning. Appendix B has the full lists.

- `PRP-1` Section properties, such as margins, columns, paper size and headers, act on the section holding the caret. View properties act on the area. With one section this matches the original.
- `PRP-2` An invalid text property returns 1075, and an invalid value 1076. For document properties the codes are 1079 and 1080. For area properties the code is 1048 or 1089 *(verify)*.
- `PRP-3` When an area is smaller than area properties 8 and 9 (minimum width and height), it must turn into a button that opens the full window, as before. The original defaults are 400 wide and 550 high. Compare logical size, not device pixels.

### 7.6 Menu commands

- `MNU-1` Original [Appendix B numbers](https://documentation.help/4D-Write/CMU89157.HTM) are frozen. Toolbar buttons use the same numbers.
- `MNU-2` New commands start at 9001 and are listed in Appendix B.

### 7.7 Events

The event method receives six Longint parameters: `$1` area, `$2` Shift, `$3` Alt or Option, `$4` Ctrl or Command, `$5` event, `$6` detail. Returning 1 in `$0` stops the default action.

| Event | `$6` |
| --- | --- |
| 0 key | Unicode code point (formerly the character code) |
| 1 double click, 2 single click | 1 if a reference was clicked, otherwise 0 |
| 3 triple click | Not meaningful |
| 4 right click | 1 header or footer, 2 body text, 3 picture |
| 5 activate | 1 activated, 0 deactivated |
| 7 printing | Table number in a mail merge, otherwise 0 |
| 8 ruler | Not meaningful |
| 9 compute references | 0 body, 1 header, 2 footer |
| 10 close, 11 drag, 12 drop | Not documented *(verify)* |
| 13 timer | Not documented *(verify)*. Interval is area property 17, default 3,600 ticks |

These meanings come from the [`WR ON EVENT` page](https://documentation.help/4D-Write/CMU89174.HTM). Event 6 stays unused.

- `EVT-1` Passing -1 installs the method for all original events. It must not include extension events, so old methods never receive numbers they do not know.
- `EVT-2` Area 0 sets the default method. An area’s own method replaces it.
- `EVT-3` Extension events 100–109 are notifications, sent at most once per run-loop turn. Only tap and long press can be stopped with `$0`.
- `EVT-4` Text committed by an IME fires event 109, not one key event per character.
- `EVT-5` No event may fire from a layout or worker thread.
- `EVT-6` An event method may call any `WR` command on its own area. Changes made there must not corrupt the operation in progress.

* `EVT-7` For clicks, the method runs before the editor acts only when the click is on a reference or uses the right button.
* `EVT-8` Key events include arrows, Return and Tab.
* `EVT-9` The method for the close, drag, drop and timer events receives 0 in `$6`, because the manuals define no value.

### 7.8 Where the manual contradicts itself

| Topic | Conflict | Use |
| --- | --- | --- |
| Underline commands | Appendix B: 521 none, 522 single, 523 word, 524 double, 525 hatched, 530 button. Constants: 521 button, 522 none, 523 single, 524 word, 525 double, 530 hatched. | Constants *(verify)* |
| Inside borders | Appendix B: 1006 bottom, 1008 top. Constants: 1006 top, 1008 bottom. | Constants *(verify)* |
| Commands missing from Appendix B | 10 about, 11 help, 212 replace all, 1000 stylesheet list, 1001 size list, 1002 font list, 1031–1035 tab types | Include them |
| Error 1014, no printer selected | Used by both print settings commands, missing from Appendix C | Include it |
| Picture depth | `behind` 0 is in front of the text in three places. One table says the reverse. | 0 in front, 1 behind |
| `WR SET STYLESHEET INFO` | Text says -1 means both “no change” and “paragraph” | -1 no change, 1 paragraph |
| Tab count property | `WR GET TAB` says 45. The constant is 64, and 45 is border spacing. | 64 |
| Font size | Language Reference says 9–255, User Reference 1–255 | Any positive size |

Some of the manual’s own samples do not compile or do something else. Do not use these as tests without correcting them:

- `WR SET CURSOR POSITION`: the text says page 4, the code passes 10.
- `WR INSERT PICTURE`: calls `WR GET PICTURE SIZE` with four parameters instead of five.
- `WR SET PICTURE IN PAGE INFO`: calls the setter where it means the getter.
- `WR Get text property`: calls `WR SET TEXT PROPERTY` with two parameters instead of three.
- `WR INSERT HYPERLINK`: the first sample leaves out `urlStyle`.
- `WR LOCK DOCUMENT`: passes 0 to lock a command, which unlocks it.
- `WR Get RTF expression`: calls the HTML command.

## 8. Extension commands

New features live in one theme, `WR Extensions`. They are not part of the 109 and are documented as new. Numbers and names below are *(proposed)* and become final when they enter the contracts.

```text
WR INSERT TABLE (area; rows; columns)
WR SET TABLE PROPERTY (area; property; value)
WR Get table property (area; property) -> Real
WR INSERT SECTION BREAK (area; kind)
WR SET SECTION PROPERTY (area; section; property; value)
WR Get section property (area; section; property) -> Real
WR SET RUBY (area; rubyText {; alignment})
WR INSERT FOOTNOTE (area; text)
WR INSERT BOOKMARK (area; name)
WR INSERT TOC (area)
WR SET ATTRIBUTE (area; scope; name; valueText)
WR Get attribute (area; scope; name) -> Text
WR Get import report (area) -> Object
WR Get event info (area) -> Object
WR Validate references (area) -> Object
```

### 8.1 Values

| Parameter | Values |
| --- | --- |
| Section break `kind` | 0 next page, 1 continuous, 2 even page, 3 odd page |
| `section` | 0 the caret’s section, 1 to n by position |
| Ruby `alignment` | 0 centre, 1 distribute, 2 start, 3 end. Empty text removes the ruby. |
| Attribute `scope` | `text`, `paragraph`, `section`, `document`, `table`, `cell`, `picture` |

| Section property | Meaning |
| --- | --- |
| 1 | Writing mode: 0 horizontal, 1 vertical-rl, 2 vertical-lr |
| 2, 3 | Page width, page height |
| 4, 5, 6, 7 | Margins: top, bottom, left or inside, right or outside |
| 8, 9, 10 | Column count, spacing, separator (0 or 1) |
| 11 | First page number. 0 continues from the previous section |
| 12 | Number format: 0 decimal, 1 lower letters, 2 upper letters, 3 lower Roman, 4 upper Roman, as in `WR INSERT PAGE NUMBER`. New: 5 Japanese |
| 13, 14 | Different first page, different left and right pages |
| 15 | Line grid pitch. 0 is off |

| Table property | Applies to | Meaning |
| --- | --- | --- |
| 1, 2 | Table | Row count, column count (read only) |
| 3 | Table | Header row count |
| 4 | Table | Allow a row to split across pages |
| 5 | Table | Alignment: 0 left, 1 centre, 2 right |
| 6 | Column | Width |
| 7, 8 | Row | Height, height rule (0 automatic, 1 at least, 2 exact) |
| 9 | Cell | Vertical alignment: 0 top, 1 middle, 2 bottom |
| 10 | Cell | Shading colour |
| 11 to 14 | Cell | Margins: top, right, bottom, left |
| 15, 16 | Cell | Border width, border colour |
| 17 | Cell | 1 merges the selected cells, 0 splits a merged cell |

If the selection is not in a table, table commands return error 1119.

### 8.2 Text attributes

Use `WR SET ATTRIBUTE` for values that are not numbers. Names in v1: `language` (BCP 47 tag), `altText`, `styleName`, `tableTitle`, `tableDescription`, `lineSpacingRule`, `textColorAlpha`.

### 8.3 Event details

`WR Get event info` is valid only inside an event method; elsewhere it returns error 1109. It gives modern code more than `$6` can hold without changing the original six parameters.

```json
{
  "event": "tap",
  "x": 210.5, "y": 96.0,
  "page": 2,
  "pointer": "touch",
  "modifiers": ["shift"],
  "target": "tableCell",
  "position": 1482,
  "zoom": 125
}
```

- `event` is `key`, `click`, `doubleClick`, `tap`, `longPress`, `pinch`, `scroll`, `zoom`, `hover`, `drop`, `composition` or `selection`.
- `pointer` is `mouse`, `pen` or `touch`.
- `target` is `text`, `tableCell`, `picture`, `reference`, `hyperlink`, `ruler` or `margin`.
- `x` and `y` are points from the top left of the page.

### 8.4 Checking references before a merge

`WR Validate references` checks every field, expression and method in the document without computing or changing anything. It returns `{"ok": false, "problems": [{"kind", "text", "story", "position", "reason"}]}`. Call it before a long merge so a missing field fails on record 0, not record 4,000.

## 9. Layout, typography and pagination

### 9.1 Pipeline

1. Resolve styles and properties for each run.
2. Split text by script, language, direction and font. Shape it with HarfBuzz.
3. Break lines with ICU, then apply Japanese kinsoku rules.
4. Lay out paragraphs, tables, lists and floating pictures.
5. Fill columns and pages. Place headers, footers and footnotes.
6. Keep the result for drawing, hit testing, caret geometry and accessibility.

### 9.2 Rules

| ID | Requirement |
| --- | --- |
| `LAY-1` | Layout must use unhinted font metrics in points. Zoom, display scale and printer resolution must never change where a line or page breaks. |
| `LAY-2` | Relayout must start at the first changed block and stop once the following pages are unaffected. |
| `LAY-3` | Adding text at the end of a document must take the same time however long the document is. |
| `LAY-4` | Line breaking follows Unicode UAX #14 and bidirectional text follows UAX #9. Greedy line filling is enough for v1. |
| `LAY-5` | Justification widens spaces. For Chinese, Japanese and Korean text it may also widen gaps between characters. |
| `LAY-6` | Soft hyphens always work. Automatic hyphenation is off unless document property 107 is 1. It has patterns for English, French, German, Spanish, Italian, Dutch and Portuguese; other languages are not divided. With document property 108, a comma or full stop of Japanese or Chinese text may stand outside the end of a full line. |
| `LAY-7` | Tabs support left, centre, right, decimal and vertical separator, with any Unicode leader character. Decimal tabs use the locale’s separator. |
| `LAY-8` | Caret movement is logical, with visual affinity where text direction changes. |

### 9.3 Pagination

The page composer must support:

- widow and orphan control, keep with next, keep lines together and page break before;
- page and column breaks, and all four kinds of section break;
- columns, balanced on the last page of a section when asked;
- separate headers and footers for first, left and right pages;
- floating pictures with text wrapped around them;
- footnotes that reserve space and split across pages;
- table rows that split across pages, and repeated header rows;
- page numbers that start or continue per section.

If keep rules cannot all be met, for example when a kept block is taller than a page, break anyway and never loop.

### 9.4 Fonts

- `FNT-1` Use the same HarfBuzz version on both platforms. Pagination matches across platforms only when the same font files are used, so golden tests must use fonts shipped with the test suite.
- `FNT-2` Define fallback chains for Latin, Japanese, Chinese, Korean, Arabic, Hebrew and emoji.
- `FNT-3` Substitute a font only when the named one is missing. Keep the original name in the document and record the substitution in the import report.
- `FNT-4` PDF embeds font subsets. If a font’s licence flags forbid embedding, substitute it and report that.

## 10. Japanese vertical writing and IME

Vertical text must be laid out as vertical text. Rotating a horizontal page is not acceptable.

### 10.1 Geometry and editing

| ID | Requirement |
| --- | --- |
| `JPN-1` | In `vertical-rl`, characters run top to bottom, and columns, pages and facing pages run right to left. The binding edge moves to the right. |
| `JPN-2` | The ruler sits on the right and the view scrolls horizontally. |
| `JPN-3` | Up and Down move along the column. Left moves to the next column and Right to the previous one. In `vertical-lr`, Left and Right swap. |
| `JPN-4` | Home and End go to the start and end of the column. |
| `JPN-5` | Text positions stay in logical order. Only geometry changes. |
| `JPN-6` | Selection, hit testing, caret and IME windows must follow the column. |

### 10.2 Typography

| Feature | Requirement |
| --- | --- |
| Kinsoku | Follow JIS X 4051. Strict mode (document property 103) also keeps small kana, the prolonged sound mark and iteration marks off the start of a line. Hanging punctuation is optional. |
| Glyph forms | Use the OpenType `vert` feature, with `vrt2` as fallback. |
| Latin text | Rotate it 90°, unless text property 111 asks for upright. |
| Tate-chu-yoko | Text property 112 is automatic unless something sets it: two to four half-width digits that are not part of a longer half-width word (not “12.5” or “10:30”) stand across the column. On takes any half-width run; off takes none. |
| Ruby | Right of the column in vertical text, above the line in horizontal text. Widen line spacing when it would collide. |
| Bouten | Sesame, dot and circle marks through text property 110. |
| Line grid | Pitch from document property 104. Ruby and bouten sit outside the grid. |
| Numbers and dates | Japanese list and page numbering, and era dates. |

### 10.3 How each format carries it

| Feature | DOCX | HTML | RTF | PDF |
| --- | --- | --- | --- | --- |
| Vertical, right to left | `w:textDirection` `tbRl` | `writing-mode: vertical-rl` | Section text-flow control | Positioned glyphs, logical reading order in tags |
| Vertical, left to right | `w:textDirection` `tbLrV` | `writing-mode: vertical-lr` | Report as degraded | As above |
| Ruby | `w:ruby` | `<ruby>` | `EQ` field, as Word writes it | Drawn, tagged as ruby |
| Tate-chu-yoko | `w:eastAsianLayout` with `w:vert`; automatic is reported as degraded | `text-combine-upright`; automatic is not written | Report as degraded | Drawn |
| Bouten | `w:em` | `text-emphasis` | Matching accent control | Drawn |
| Line grid | `w:docGrid` | Report as degraded | Section grid control | Drawn |

Check each RTF entry against Word output in WP-7 *(verify)*. If a format cannot hold a feature, keep the logical text order and add a report entry.

### 10.4 IME

- `IME-1` Use `NSTextInputClient` on macOS and Text Services Framework on Windows.
- `IME-2` Text being composed is an overlay. It enters the document, undo history and change events only when committed.
- `IME-3` The candidate window must sit at the real caret. In vertical text it opens beside the column.
- `IME-4` Support reconversion of selected text where the system offers it.
- `IME-5` Losing focus must commit or cancel the composition as the platform normally does, and never leave stray text.
- `IME-6` Text fields in panels must use the same input path, so Japanese works in Find as well as in the document.

## 11. Native format, blobs and autosave

### 11.1 Package

```text
mimetype             "application/vnd.4d.write" (first entry, not compressed)
manifest.json        schema version, writer version, entry list with SHA-256
document.json        the model
assets/<sha256>.<ext>  original picture bytes
settings.json        view settings that travel with the document
preview.png          optional, when area property 1 is on
```

```json
{
  "schema": {"major": 1, "minor": 0},
  "settings": {"language": "ja", "unit": "cm"},
  "sections": [{
    "id": "s1",
    "writingMode": "vertical-rl",
    "page": {"width": 595.28, "height": 841.89},
    "body": [{
      "id": "p1", "type": "paragraph", "style": "title",
      "inlines": [
        {"type": "text", "text": "請求書"},
        {"type": "reference", "id": "r1", "kind": "field",
         "field": {"table": 3, "field": 7,
                   "tableName": "Invoices", "fieldName": "Total"},
         "format": "###,##0", "cached": "128,000"}
      ]
    }]
  }]
}
```

| ID | Requirement |
| --- | --- |
| `NAT-1` | JSON is UTF-8. Lengths are points. Colours are `#RRGGBB` or `#RRGGBBAA`. |
| `NAT-2` | Readers ignore unknown keys and refuse a higher major version with error 1102. |
| `NAT-3` | Saving an unchanged document twice must give identical `document.json` bytes. |
| `NAT-4` | Write to a temporary file in the same folder, flush, check it, then replace the target. If any step fails, the old file is untouched and the command returns error 1012. |
| `NAT-5` | Publish a JSON Schema for the format and validate against it in CI. |

### 11.2 Type codes

| Code | Meaning |
| --- | --- |
| `4WWD`, `4WWT` | Native document, native template *(proposed)* |
| `4WR7`, `4WT7` | Accepted from old code. They mean the native format. |
| `DOCX`, ` RTF  `, `HTML`, `HTM3` | `HTM3` is treated as HTML5 |
| ` PDF  ` | Save only |
| `DOC8`, `DOC6` | Need the optional converter |
| `ASCU`, `ASC8` | UTF-16 text, UTF-8 text |
| `ASCW`, `ASCM` | Windows-1252 and Mac Roman text. Characters that do not fit are reported. |
| `TEXT` | Open any file as plain text |

Content decides the format, not the extension. Check the ZIP contents, RTF header, OLE2 header, HTML tags, byte order mark and legacy Write signature, in that order.

### 11.3 Blobs and pictures

- `BLB-1` `WR Area to blob` returns a native package. The `savedDoc` parameter keeps its meaning. Offscreen areas never prompt.
- `BLB-2` `WR BLOB TO AREA` accepts native, DOCX, RTF, HTML and text. A legacy blob returns 1101. A styled fragment returns 1074, with text pointing to WR INSERT STYLED TEXT.
- `BLB-3` `WR Get styled text` returns a versioned fragment with formatting but no stylesheets.
- `BLB-4` `WR INSERT STYLED TEXT` accepts a fragment, or a native package whose body it inserts.
- `BLB-5` `WR PICTURE TO AREA` returns 1017 if the picture has no `wrDC` chunk.
- `BLB-6` Gate G6 must prove that the `wrDC` chunk survives being stored in a 4D picture field, read back, and sent from client to server. If it does not, the area picture needs another carrier *(verify)*.

### 11.4 Templates, autosave and recovery

- `SAV-1` A template named after the area loads into each new form area of that name. Area properties 10 and 11 still choose client or server. With property 10, Save as Template keeps the document as the template of its area without asking for a file.
- `SAV-2` Area property 107 sets the autosave interval in seconds. 0 turns it off, and that is the default.
- `SAV-3` Recovery files go to a separate folder and never replace the user’s file. Keep the last good one if a write fails.
- `SAV-4` After a crash, a form area with the same document offers to recover it.
- `SAV-5` Delete the recovery file after a clean save or close.

### 11.5 Original 4D Write files

The original format is not supported in any version: 6.0, 6.5 or 2004, as a file, template, blob or picture.

- `OLD-1` Recognise the original file signature well enough to return error 1101. Do not parse any further.
- `OLD-2` Never overwrite such a file (D-18) or a field that holds one (`REC-4`). This is a guard against data loss, not format support.
- `OLD-3` The type codes `4WR7` and `4WT7` stay valid in code and mean the new native format. `4WR6` returns error 1101.
- `OLD-4` The error text and the manual say that old documents can be exported to RTF from 4D Write, or opened in [4D Write Pro](https://developer.4d.com/docs/WritePro/importing-4d-write-documents) and saved as DOCX. We do not build or test that path.

### 11.6 Saving with the record

Most applications never call a save command. They name a form area `Letter`, add a BLOB or Picture field called `Letter_` to the form’s table, and 4D Write does the rest.

| ID | Requirement |
| --- | --- |
| `REC-1` | When a record loads, an area must load the document in the matching field. An empty field gives the area’s template, or a blank document. |
| `REC-2` | When the record is accepted, the area must write its document to that field. |
| `REC-3` | A BLOB field gets a native package. A Picture field gets the PNG with the `wrDC` chunk. |
| `REC-4` | If the field holds an original 4D Write document, show the error 1101 text, make the area read only and **never write to the field**. Accepting the record must not destroy the original. |
| `REC-5` | If no matching field exists and the document has changed, offer to save it as a file when the record is accepted, unless area property 0 is off. |
| `REC-6` | Moving to another record without accepting must not write the field. |
| `REC-7` | In the form editor, show the area name and whether a matching field exists. |
| `REC-8` | Saving to the field clears the modified flag. |

The SDK sends `eAE_LoadRecord` and `eAE_SaveRecord` to plug-in areas for this. Test it in gate G1, including on a client connected to 4D Server.

Templates follow the same naming: `Letter_` plus the template extension, in the database folder or on the client, set by area properties 10 and 11. A legacy `Letter_.4WT` is ignored with a diagnostic message.

## 12. Interchange formats

### 12.1 Import report

Silent data loss is a defect. Every import and export must produce a report, available through `WR Get import report` and WriteKit.

```json
{
  "source": "DOCX",
  "stripped":  [{"kind": "comment", "count": 2}],
  "preserved": [{"kind": "chart", "count": 1}],
  "degraded":  [{"kind": "lineGrid", "count": 1}],
  "substitutedFonts": [{"requested": "MS Mincho", "used": "Hiragino Mincho"}],
  "unresolvedFields": [],
  "convertedResources": [{"from": "BMP", "to": "PNG", "count": 1}],
  "warnings": []
}
```

### 12.2 DOCX

Write and read OOXML Transitional.

| Model | OOXML | Note |
| --- | --- | --- |
| Section | `w:sectPr` | Page size, margins, columns, text direction, `w:titlePg` |
| Left and right headers | `w:evenAndOddHeaders` in `settings.xml` | Applies to the whole file. If sections differ, turn it on and repeat the same header for left and right where needed. |
| Facing pages | `w:mirrorMargins` in `settings.xml` | Applies to the whole file. Report it if sections differ. |
| Paragraph, run | `w:p`, `w:r` with their properties | Fonts use the ascii, hAnsi, eastAsia and cs slots |
| Style | `w:style` | OOXML styles have no shortcut key, so keep shortcuts in the custom part |
| List | `numbering.xml` and `w:numPr` |  |
| Table | `w:tbl` | `w:gridSpan`, `w:vMerge`, `w:tblHeader`, `w:cantSplit` |
| Picture | DrawingML inline or anchored | SVG is written with a PNG fallback |
| Page number, contents | `w:fldSimple` or `w:fldChar` |  |
| Field, expression | Content control showing the cached value | Definition in the custom part, linked by tag |
| Hyperlink | `w:hyperlink` | Method links go in the custom part |
| Footnote | `footnotes.xml` |  |
| Ruby | `w:ruby` |  |

- `DOC-1` Store 4D data in `/customXml/item1.xml` with its properties part and relationship, under our own namespace.
- `DOC-2` A Write Next document saved to DOCX and reopened must be equivalent to the original. Any exception must appear in the report.
- `DOC-3` If another application changed or removed a content control, trust what is visible and drop the orphaned definition, with a report entry.
- `DOC-4` Unsupported parts, such as charts, SmartArt and embedded objects, are kept and written back, or removed and reported.
- `DOC-5` Accept files from Word, LibreOffice, Google Docs and Pages for the supported features.
- `DOC-6` Output must pass Open XML SDK validation and open without repair in current Word and LibreOffice.

### 12.3 RTF

- `RTF-1` Write RTF 1.9.1: font, colour, style and list tables, Unicode escapes with fallback, PNG and JPEG pictures, tables, headers, footers, fields, columns and document information.
- `RTF-2` Read with a real tokenizer. Skip unknown destinations as the specification says.
- `RTF-3` Output must open in Word and TextEdit without repair.

* `RTF-4` An RTF expression goes into the output unchanged. If its braces do not balance, leave it out and report it, because it would corrupt the file.

### 12.4 HTML

- `HTM-1` Write semantic HTML5 in UTF-8: headings from outline levels, paragraphs, lists, tables, links, images with alternative text, and ruby.
- `HTM-2` Put styles in one stylesheet with a class per document style. Use inline styles only for direct formatting.
- `HTM-3` Embed images as data URIs by default, or as files beside the page when asked.
- `HTM-4` Keep reference definitions in `data-wr-*` attributes. On import, treat them as plain text, never as live expressions.
- `HTM-5` Import with a real HTML5 parser and the supported part of the CSS cascade, after the clean-up in section 18.

* `HTM-6` An HTML expression goes into the output unchanged, scripts included. The developer wrote it for that purpose, and the original did the same. The clean-up rules apply to import, not to this. If the document is not trusted (see 15.4), leave the expression out and report it.

### 12.5 PDF, images and text

- `PDF-1` PDF must come from the same page layout as printing.
- `PDF-2` Target PDF/UA-1: language, headings, lists, tables, alternative text, links, bookmarks and reading order. Claim conformance only for files that pass the checker.
- `PDF-3` Text must copy out in logical order, including vertical text.
- `IMG-1` Export any page as PNG, JPEG or SVG at a given resolution.
- `TEX-1` Text export uses CR between paragraphs, tabs between table cells and cached values for references. Import accepts CR, LF and CRLF.

### 12.6 Optional DOC converter

The converter is a separate file beside the plug-in: `WriteDocConverter.bundle` or `.dll`. Use a C interface, because C++ classes are not safe across separately built binaries.

```c
typedef struct WdcBuffer { const uint8_t* data; size_t size; } WdcBuffer;

uint32_t wdc_abi_version(void);
uint32_t wdc_capabilities(void);            /* 1 = read, 2 = write */
int32_t  wdc_to_docx  (WdcBuffer doc,  WdcBuffer* docx, WdcBuffer* reportJson);
int32_t  wdc_from_docx(WdcBuffer docx, WdcBuffer* doc,  WdcBuffer* reportJson);
void     wdc_free(WdcBuffer buffer);
```

The converter exchanges DOCX bytes, so it never needs the model’s internal types. It needs its own licence review.

## 13. Pictures

| ID | Requirement |
| --- | --- |
| `PIC-1` | Accept PNG, JPEG, GIF, WebP, SVG and a chosen page of a PDF. Convert BMP and TIFF to PNG on import and report it. |
| `PIC-2` | Keep the original bytes. Cropping and resizing are properties, so they never damage the source. |
| `PIC-3` | Store display size, crop, rotation, alternative text and aspect lock with each use of a picture. |
| `PIC-4` | Inline pictures behave like a character. Page pictures keep their original page, position, size and front or back layer. |
| `PIC-5` | Text wrap around floating pictures is an extension: square, tight, top and bottom, or none. |
| `PIC-6` | Moving, resizing, layering and deleting page pictures must be undoable. |
| `PIC-7` | SVG stays vector on screen, in print and in PDF. DOCX gets SVG plus PNG. RTF gets PNG. |
| `PIC-8` | Use PDFium to draw PDF pages. In PDF export, embed the page as vector if the WP-0 spike succeeds; otherwise use a 300 dpi image and report it. |
| `PIC-9` | `WR INSERT PICTURE` takes the best modern representation in a 4D picture. If there is only PICT or EMF and the system cannot convert it, return error 1113. |
| `PIC-10` | Never write PICT or EMF. |

`WR Get selected picture` keeps its results: -1 for none, 0 for a picture in the text, or the number of the page picture.

### 13.1 Placing page pictures

| Page value | Where the picture appears |
| --- | --- |
| Greater than 0 | That page, using the document’s own numbering |
| 0 | In the text, at the insertion point |
| -4 | When inserting: the page with the insertion point. When changing: leave the page as it is |
| -11 | Right pages if left and right differ, otherwise every page |
| -12 | Left pages, if left and right differ |

- `PIC-11` If the first page has its own headers, repeating pictures skip page 1.
- `PIC-12` A picture on a page that no longer exists is hidden, not deleted. It returns if the page does.
- `PIC-13` Passing -1 for depth, position or size leaves that value unchanged.
- `PIC-14` `firstPage` is obsolete. Accept it and ignore it.
- `PIC-15` Page pictures are numbered from 1, and deleting one renumbers those after it. A repeating picture counts once.
- `PIC-16` Support the six original display modes: cropped, cropped and centred, tiled, stretched, fitted, and fitted and centred.
- `PIC-17` Dropping or dragging a picture into the area places it in the text.

## 14. Editor and user interface

### 14.1 Layout and views

- `UI-1` Menus are File, Edit, View, Insert, Format, Style, Tools and Find.
- `UI-2` The toolbar keeps the original order: standard, format, style, borders. Groups move into an overflow menu as the area narrows.
- `UI-3` Document properties 2–17 must still show and hide each part.
- `UI-4` The ruler shows margins, indents and tabs, and fires event 8 when dragged.
- `UI-5` The status bar shows page, section, word count, language, reference mode and zoom.

| View | Behaviour |
| --- | --- |
| Page (0) | Real pages, facing pages when on, headers and footers editable |
| Normal (1) | Continuous text, no page geometry, headers and footers not editable |
| Outline (2) | New. Heading tree with drag to reorder |
| Draft (property 58) | One font, no pictures, fastest typing |

Zoom runs from 25% to 800%. The original stopped at 500%.

### 14.2 Panels

- `UI-6` Find, stylesheets, paragraph, borders, tabs, columns, page setup, preferences, tables, hyperlinks, references, spelling and word count must open as panels inside the area, not as modal dialogs.
- `UI-7` Every panel must work with the keyboard alone. Escape cancels it.
- `UI-8` Cancelling a panel must leave no trace in the document or undo history.

### 14.3 Appearance and display scale

- `UI-9` Follow the system’s light or dark appearance, unless area property 101 overrides it. Also follow high-contrast settings.
- `UI-10` The page stays white in dark mode. Area property 106 dims it on screen only. Print and export never change.
- `UI-11` Draw at the real display scale. Moving to another monitor must redraw, never stretch.
- `UI-12` Take every interface colour from a named token, so both appearances can be tested as one set:

```text
chrome.background  chrome.surface  chrome.border  chrome.text  chrome.accent
ruler.tick  selection.fill  selection.inactive  reference.background
invisible.glyph  canvas.background  page.background  page.dimmed
```

### 14.4 Input

| Gesture | Result |
| --- | --- |
| Wheel, Shift + wheel | Scroll, scroll sideways |
| Ctrl or Command + wheel, pinch | Zoom around the pointer |
| Tap, double tap, triple tap | Caret, word, paragraph |
| Long press | Context menu and selection handles |
| Pen, pen button | Select, right click |

- `INP-1` Keep the original [Appendix A shortcuts](https://documentation.help/4D-Write/CMU89158.HTM). List any that clash with the current systems and get them approved. **Decided on 24 December 2026:** keys follow the conventions of each system; shortcuts of the original stay where they are free.
- `INP-2` Pinching must never select text, and scrolling must never edit it.
- `INP-3` Area property 105 turns gesture zoom off.

### 14.5 Accessibility

- `ACC-1` The document must be readable through NSAccessibility on macOS and the UI Automation text pattern on Windows. That covers text, formatting, selection, caret, headings, tables with headers, links and alternative text.
- `ACC-2` Every toolbar and panel control must have a name, role, value and keyboard focus.
- `ACC-3` The widget set must publish an accessibility tree from its first version. Adding it later is not acceptable. Evaluate AccessKit for the chrome in WP-0.
- `ACC-4` Text and controls must meet WCAG 2.2 AA contrast in both appearances.

### 14.6 Languages

Ship English, Japanese, French, German and Spanish. Follow the 4D database language unless area property 100 overrides it. Keep all text in resource files. A native reader must review each language, Japanese first.

### 14.7 Clipboard and drag and drop

- `CLP-1` Copy must offer the native fragment, RTF, HTML and plain text, plus PNG for a picture.
- `CLP-2` Paste uses the richest format it understands. Paste Special lets the user choose.
- `CLP-3` Pasted content gets the same clean-up and limits as an imported file.
- `CLP-4` Dropping DOCX, RTF, HTML, text or image files inserts them and fires event 108.
- `CLP-5` The three original drag and drop commands work only inside events 11 and 12. Elsewhere they return error 1109.

### 14.8 Find, replace and spelling

- `FND-1` Search by text, character format, paragraph format, border and stylesheet, in any combination, as before.
- `FND-2` Add regular expressions, search across all stories and replace with formatting. Use a regular expression engine with guaranteed linear time. It is our own (`commands/Regex.cpp`), because it has to know references, pictures and soft hyphens. It has no backreferences and no look-around.
- `FND-3` Never match ruby text or reference definitions. Match cached reference values only while values are shown.
- `SPL-1` Check spelling by each run’s language. Use the system checker on macOS and Hunspell elsewhere.
- `SPL-2` Offer suggestions, ignore once, ignore all and a user dictionary per database.
- `SPL-3` Do not check Japanese text by default.

* `FND-4` An empty search text with formats set finds and replaces formatting alone.
* `SPL-4` Spelling as you type is one switch for all open documents, as in the original.
* `SPL-5` Use 4D’s current dictionary, set with `SET DICTIONARY`, unless the text or document has its own language.

### 14.9 Original behaviour to keep

This list is about what the editor does. How it looks is free (D-29).

- `KEEP-1` Dragging text or a picture moves it, within one area or between two. Ctrl on Windows or Option on macOS copies instead.
- `KEEP-2` Dragging text from a 4D field or variable needs Alt or Option. Most field and variable types can be dropped, as text or as a picture.
- `KEEP-3` External windows allow drag and drop by default. Form areas follow the form’s Draggable and Droppable settings.
- `KEEP-4` Goto Full Window (command 20) expands a form area to the whole window, and Return to Form brings it back.
- `KEEP-5` The editing area can be split horizontally and vertically into panes that scroll separately. Document properties 45 and 46 show the splitters.
- `KEEP-6` Print Preview shows references for the first record of the selection.
- `KEEP-7` Copy Ruler and Paste Ruler use their own storage and leave the clipboard alone. They carry margins, indent, alignment, spacing, tabs, borders and background.
- `KEEP-8` Clicking in the left margin selects a line, and double-clicking selects a paragraph. Double-clicking a word also selects the space after it.
- `KEEP-9` Ruler markers snap to 0.25 cm, 1/8 inch or 10 pixels. Ctrl or Command turns snapping off.
- `KEEP-10` Double-clicking a reference, link or picture opens its panel.
- `KEEP-11` Draft mode changes the screen only. Printing always uses the full layout.

## 15. References, mail merge and trust

### 15.1 References

A reference stores its definition, its display format and its last computed value. Kinds are field, expression, page number, page count, date and time, table of contents and bookmark. HTML and RTF expressions are stored beside them as raw code. In value view they are invisible; in reference view they show their code.

| ID | Requirement |
| --- | --- |
| `REF-1` | A field is found by table and field number. If those no longer match, fall back to the stored names and report it. |
| `REF-2` | Expressions must be stored so that they survive renaming and a change of 4D language, using 4D’s tokenised form as well as the text *(verify)*. |
| `REF-3` | A reference that cannot be computed keeps its last value and is listed in the report. |
| `REF-4` | Compute in a fixed order: headers, body, footnotes, footers, then page pictures. Page numbers and the table of contents come last, after pagination. |
| `REF-5` | Event 9 fires before each computation. Returning 1 skips it. |
| `REF-6` | Freezing replaces a reference with its last value as normal text. |
| `REF-7` | Showing references or their values is a view setting. It never changes the document. |
| `REF-8` | HTML and RTF expressions return their source text exactly, are never computed, and appear only in files exported to their own format. |

### 15.2 When references are computed

| Trigger | Fields and expressions computed? |
| --- | --- |
| A reference is inserted | Yes, that one |
| A document is opened or loaded into an area | Yes, subject to 15.4 |
| Compute References Now, or command 803 | Yes |
| `WR PRINT MERGE` | Yes, for each record |
| `WR PRINT`, save, export, switching between values and references | No. Use the last values. |
| Page number and page count | Always current, from pagination |
| Date and time | On opening and on computing, if inserted with automatic update. Otherwise plain text. |

Both 2004 manuals agree on this. Two of the proposals computed on every print, which would change what existing applications print.

- `REF-9` Values come from the current record of the current process. With no current record they are blank.
- `REF-10` Text returned by an expression may contain tabs and paragraph marks. Lay it out with the settings of the paragraph that holds the reference. Applications build simple tables this way.
- `REF-11` Date formats are 1–7 and time formats 1–5, with 0 for none, as in `WR INSERT FIELD`.
- `REF-12` Freezing works on the selected references or the whole document. The original could not undo it; here it is one undo step.

### 15.3 Print merge

- `MRG-1` `WR PRINT MERGE` walks the current selection of the table, computes once per record and fires event 7 with the table number.
- `MRG-2` Table 0 opens the merge panel in a form area and returns error 1108 offscreen.
- `MRG-3` The source document must be unchanged after the merge. The current record and selection must be restored.
- `MRG-4` Merge output streams page by page, so 10,000 records must not need memory for 10,000 documents.
- `MRG-5` Output can go to the printer, one PDF, or one file per record in PDF, DOCX or native format. File output is a WriteKit feature.
- `MRG-6` If one record fails, stop by default and name the record. An option continues and reports every failure.

### 15.4 Trust

A document holding expressions or method links is code. The rule below protects users who open unknown files, without breaking applications that open their own templates.

| Area property 104 | Meaning |
| --- | --- |
| 0 | Never compute expressions or run method links |
| 1 | Always allow |
| 2 (default) | Allow if the document was created in this database, loaded from a field, or opened by code with an explicit path or blob. If a user opened, dropped or pasted it, show a bar asking first. Offscreen areas do not ask; they leave it uncomputed. |

- `SEC-1` Field references are always computed, because they read only what the application already exposes.
- `SEC-2` Imported DOCX, RTF and HTML from other sources must never create live expressions or method links. References in the custom part of a Write Next DOCX follow the table above.
- `SEC-3` Methods must also pass 4D’s own filter, set with [`SET ALLOWED METHODS`](https://developer.4d.com/docs/commands/set-allowed-methods), when the database has it enabled. Confirm how a plug-in can read that setting *(verify)*.
- `SEC-4` Links may open `http`, `https` and `mailto`, plus internal bookmarks. Anything else asks first in a form area and does nothing offscreen.
- `SEC-5` Skipped references return error 1118 and are listed in the report.

## 16. Printing

- `PRN-1` Editor, preview, print and PDF must use the same page layout. A page that breaks at a line on screen breaks there on paper.
- `PRN-2` Print options 1–9, 11 and 12 keep their numbers: paper, orientation, scale, copies, paper source, first page, last page, colour, destination, double sided and job name.
- `PRN-3` Printing must use 4D’s current printer and honour file and PDF destinations.
- `PRN-4` `WR Print settings to BLOB` writes versioned JSON: paper, orientation, scale, copies, collate, page range, colour, duplex, margins and driver hints. An unknown printer falls back to the default one with a warning.
- `PRN-5` A print settings blob from the original plug-in returns error 1074, the documented code for an invalid blob. It holds driver data from systems that no longer exist.
- `PRN-6` When 4D prints a form, the area asks for the height of its whole document, like a variable-frame text field. 4D 21.3 ignores that and cuts the rest. Area property 4 keeps it at a fixed size instead. Page setup, headers, footers and breaks from the document do not apply there. Vertical text keeps the height of the area and goes on in blocks of that height below. A picture on the page keeps its distance from the text that its page starts with.

* `PRN-7` `WR PRINT (area; mode; nbCopies)` prints values (0) or references (1) with no dialog.
* `PRN-8` `WR PRINT MERGE (area; table; display)` shows the print settings dialog only when `display` is 1.
* `PRN-9` Print options belong to one area and last until it is deleted. Orientation and similar layout options are saved with the document. Other areas and 4D’s own settings do not change.
* `PRN-10` `WR BLOB TO PRINT SETTINGS` takes a third parameter: 0 applies layout and print settings, 1 print settings only.

| Option | Values |
| --- | --- |
| 1 Paper | Height and width in pixels, or 0, 0 and the paper name |
| 2 Orientation | 1 portrait, 2 landscape |
| 3 Scale | Percentage |
| 4 Copies | Number |
| 5 Paper source | Tray index, Windows only |
| 6, 7 Pages | First page (default 1), last page (-1 for the end) |
| 8 Colour | 1 black and white, 2 colour |
| 9 Destination | 1 printer, 2 file, 3 PDF on macOS. The path goes in the third value. An existing file is replaced. |
| 11 Double sided | 0 single, 1 double. Second value: 0 left binding, 1 top |
| 12 Job name | Third value. Applies to the whole session until cleared. |

New: destination 3 (PDF) also works on Windows. An invalid or unavailable value returns an error and leaves the option unchanged.

### 16.1 Windows form printing

4D on Windows prints through Direct2D by default, and some plug-in areas then [come out blank](https://kb.4d.com/assetid=78818). The known remedy is `SET PRINT OPTION(Legacy printing layer option; 1)`, which selects the older GDI layer.

Test printing a form that contains a Write area in gate G1. If the area needs that option:

1. Detect the missing option and return error 1002 with text naming the fix. Never print a blank page silently.
2. Say so in the manual and tutorial wherever form printing appears.
3. Do not change the option on the developer’s behalf, because it affects the whole application.

`WR PRINT` and PDF export draw their own pages and must not depend on it.

## 17. Threading

| Operation | Preemptive process |
| --- | --- |
| Create, change, lay out and delete offscreen areas | Yes |
| Export and save with last-computed values | Yes |
| WriteKit merge over a collection | Yes |
| Compute fields and expressions | No in v1. Returns error 1114. |
| `WR PRINT MERGE` | No |
| Anything on a form area | No. Host rules apply. |
| Panels, dialogs, clipboard | No |

- `THR-1` One command at a time may run on an area. A second one waits for the first. Commands on different areas run in parallel.
- `THR-2` An area must not hold its lock while it calls into 4D, or an event method that uses the same area would deadlock.
- `THR-3` Background work such as pagination, thumbnails and image decoding must use immutable snapshots, never the live model.
- `THR-4` Worker threads must never touch an SDK call, a 4D variable or a native view. The macOS interface runs on the main thread through `PA_RunInMainProcess`.
- `THR-5` Results must not depend on the number of threads.
- `THR-6` Long operations must yield to 4D and be cancellable. The user must be able to stop an import, export or merge.
- `THR-7` The test suite must pass under ThreadSanitizer.

The SDK marks `PA_ExecuteMethod` as [thread safe](https://github.com/4d/4D-Plugin-SDK/blob/master/4D%20Plugin%20API/EntryPoints.h), so preemptive expressions may be possible later. The method called would have to be preemptive too, which is why v1 leaves it out.

## 18. Security limits

Treat every opened file, pasted fragment and dropped item as hostile. A bad file may fail to open; it must never crash or hang 4D.

| Limit | Default *(proposed)* |
| --- | --- |
| Total size after decompression | 1 GB |
| Compression ratio of one entry | 200:1, checked once it passes 10 MB |
| Entries in a package | 10,000 |
| XML, HTML and RTF nesting depth | 256 |
| Picture size | 32,767 pixels a side and 200 megapixels |
| Table grid | 1,000 columns, 100,000 rows |
| Import time without progress | 60 seconds |

- `LIM-1` Crossing a limit stops the import with error 1117 and leaves the area as it was. The error text names the limit.
- `LIM-2` XML parsing must ignore document type declarations and external entities.
- `LIM-3` Package paths must stay inside the package. Refuse absolute paths and `..`.
- `LIM-4` HTML import removes scripts, event handlers, frames, forms and `javascript:` links.
- `LIM-5` Fetch nothing from the network unless area property 103 is 1. A blocked resource is reported as 1115. When it is on, allow `https` only and refuse private network addresses.
- `LIM-6` SVG pictures must not run scripts or load external files.
- `LIM-7` Run a fuzzer on every importer: native, DOCX, RTF, HTML, SVG, PDF page, `wrDC` chunk, styled fragment and print settings.

## 19. WriteKit component

WriteKit gives new 4D code readable names instead of property numbers. It calls the public `WR` commands only and has no private route into the engine.

```4d
var $doc : cs.Write.Document
$doc:=cs.Write.Document.new()
$doc.section.writingMode("vertical-rl")
$doc.paragraph("請求書").style("Title")
$doc.paragraph("合計: ").field(->[Invoices]Total; "###,##0")
$doc.table(3; 2).cell(1; 1).text("品目")
$doc.save(File("/DATA/invoice.docx"))
$doc.exportPDF(File("/DATA/invoice.pdf"))
```

- `KIT-1` Classes are `Document`, `Section`, `Paragraph`, `Run`, `Table`, `Cell`, `Style` and `Area` in `cs.Write`.
- `KIT-2` `$doc.merge($collection; $options)` fills references from object properties. It is safe in preemptive processes and never touches the current selection.
- `KIT-3` A `Document` must free its offscreen area when closed, and offer `close()` for loops that create many.
- `KIT-4` Failures throw a 4D error with the same code the `WR` command would set.
- `KIT-5` The component checks the plug-in version when it loads and reports a mismatch clearly.

## 20. Repository, build and dependencies

### 20.1 Layout

```text
Write/                 plug-in and engine, CMake
  src/core/            model and transactions, no outside dependencies
  src/typography/      shaping, bidi, line breaking, fonts
  src/layout/          paragraphs, tables, pages
  src/render/          Skia output
  src/formats/         native, docx, rtf, html, text
  src/references/      references and merge
  src/editor/          canvas, widgets, panels, input, accessibility
  src/plugin/          SDK adapter, commands, events, host bridge
  src/platform/        mac and win
  tests/               unit, golden, fuzz, performance
Component/WriteKit/    4D classes
contracts/             commands, constants, properties, events,
                       errors, menu-commands (JSON)
docs/                  manuals, migration guide, generated matrix
Samples/WriteTutorial/ one lesson per feature
tools/                 generator, test runners
third_party/           pinned versions and licences
```

Follow the build and release pipeline already used by 4D Chart and 4D Draw where it fits.

### 20.2 Build rules

- `BLD-1` Build with CMake. macOS produces one universal binary. Windows uses the Visual Studio ClangCL toolset.
- `BLD-2` Pin every dependency by version and check its SHA-256. A clean machine must build without installing libraries by hand.
- `BLD-3` The engine must build and pass its tests on its own, without the SDK.
- `BLD-4` Every pull request runs contract checks, both builds, unit tests and a short fuzz run.
- `BLD-5` Releases are signed on both platforms and notarised on macOS.
- `BLD-6` Hide the symbols of bundled libraries. 4D and other plug-ins may load their own ICU or Skia.

### 20.3 Dependencies

| Library | Used for | Note |
| --- | --- | --- |
| 4D Plug-in SDK | Host integration |  |
| Skia | Screen, print, PDF, SVG and image output | Same version as Chart and Draw if possible |
| HarfBuzz | Shaping | Same version on both platforms |
| ICU | Bidi, line and word breaks, locale data | Trim data to the shipped languages |
| FreeType | Font loading where Skia needs it |  |
| miniz or zlib | ZIP packages |  |
| pugixml | DOCX XML |  |
| lexbor | HTML5 and CSS parsing |  |
| PDFium | Drawing PDF pages as pictures | Missing from all three proposals |
| resvg or Skia SVG | SVG pictures | Choose in WP-0 |
| libpng, libjpeg-turbo, libwebp | Picture decoding |  |
| Hunspell | Spelling | Use it under its MPL option |
| tex-hyphen patterns | Hyphenation | Data only, eight languages: MIT, BSD-3-Clause and FSFAP. Converted by `tools/gen_hyphenation.py` |
| AccessKit | Accessibility for the chrome | Evaluate in WP-0 |

- `LIC-1` Our code is released under the MIT licence.
- `LIC-2` No GPL code may be linked into the plug-in.
- `LIC-3` Dictionaries have their own licences, and some are GPL. Review each one. GPL ones may only be shipped as separate data files. The hyphenation patterns are not GPL, so they are inside the plug-in.
- `LIC-4` CI must fail if a linked library is missing from `THIRD-PARTY-NOTICES`.

## 21. Testing and performance

Testing starts with the first work package. A feature is done when its tests pass and its row in the compatibility matrix is no longer `planned`.

### 21.1 Test layers

| Layer | What it proves |
| --- | --- |
| Contract | Generated files match. Every command is tested with a valid call, an invalid area, invalid parameters, an empty document, an offscreen area and a form area. |
| Manual examples | Sample code from the original manual runs, apart from documented type changes and the faulty samples listed in 7.8. |
| Unit | Positions, grapheme clusters, units, margins, styles, transactions, kinsoku, bidi and pagination. |
| Golden pages | Each page of a fixed corpus, compared with our own approved earlier output, never with the original 4D Write. Line and page breaks must match and positions must be within 0.5 pt. Use images only to help a person review a failure. Use bundled fonts. |
| Layout stability | Line and page breaks are identical at display scales 1.0, 1.25, 1.5, 2.0 and 3.0, and at every zoom. |
| Round trip | Import, export and re-import, then compare the model. Every difference must be in the report. |
| Validation | Open XML SDK for DOCX, the Nu HTML checker for HTML, a PDF/UA checker for PDF. |
| Real host | Scripted 4D forms on both platforms: editing, IME, dark mode, monitor changes, printing, clipboard. |
| Robustness | Fuzzing with AddressSanitizer, and the full suite under ThreadSanitizer. |
| Accessibility | A scripted pass with VoiceOver and Narrator. |

The corpus must include real files from Word, LibreOffice, Google Docs and Pages, Japanese business documents in both directions, and mail merge templates rebuilt in the new format.

### 21.2 Manual checks before each release

- Japanese IME script, horizontal and vertical, on both platforms.
- Generated DOCX opens without repair in Word on Windows and macOS.
- Generated RTF opens in Word and TextEdit.
- Paper output from one real printer on each platform.

### 21.3 Performance budgets

Measure on an Apple M1 with 8 GB and a four-core Windows 11 laptop with 16 GB *(proposed)*. CI tracks each figure and fails on a 15% regression *(proposed)*.

| Operation | Budget |
| --- | --- |
| Open and paginate a 100-page DOCX | Under 2 s |
| Key press to repaint in a 200-page document | Under 16 ms median, under 50 ms at the 99th percentile *(proposed)* |
| Build 10,000 paragraphs offscreen, then export DOCX | Under 5 s |
| Create an empty offscreen area | Under 50 ms |
| Insert 10,000 characters | Under 100 ms |
| Draw a typical page | Under 100 ms, without blocking scrolling |
| Memory for model and layout of a text document | At most 4 times the uncompressed `document.json` |
| Memory after creating and deleting 10,000 offscreen areas | Back to within 5% of the start *(proposed)* |

## 22. Delivery

*Diagram: The engine works headless before the editor is built (Delivery plan: 11 work packages, 3 milestones)*

+ WP-0 Contracts and risk · All 109 commands checked against the manual, seven prototypes built
+ ◇ Gates G1 to G7 pass
+ M1 Headless engine
  + WP-1 Core · Model, undo, native format, offscreen
  + WP-2 Layout · Text, tables, pages, lists, footnotes
  + WP-3 Formats · DOCX, RTF, HTML, text, PDF, images
  + WP-4 References · Fields, expressions, merge, trust
+ M2 Feature-complete beta
  + WP-5 Editor · Canvas, toolbar, ruler, panels, clipboard, find
  + WP-6 Input and access · IME, gestures, screen · readers, five languages
  + WP-7 Japanese vertical · Editing, ruby, kinsoku, grid, format mapping
  + WP-8 Printing and spelling · Printer output, form printing, print merge to paper, spelling panel. · Can run beside WP-5 to WP-7.
+ M3 Release
  + WP-9 Developer experience · WriteKit, manuals, tutorial, compatibility matrix
  + WP-10 Production · DOC converter stub, hardening, signing, notarisation, acceptance
+ WP-0 Contracts and risk → ◇ Gates G1 to G7 pass
+ ◇ Gates G1 to G7 pass → M1 Headless engine
+ WP-1 Core → WP-2 Layout
+ WP-2 Layout → WP-3 Formats
+ WP-3 Formats → WP-4 References
+ M1 Headless engine → M2 Feature-complete beta
+ WP-5 Editor → WP-6 Input and access
+ WP-6 Input and access → WP-7 Japanese vertical
+ M2 Feature-complete beta → M3 Release
+ WP-9 Developer experience → WP-10 Production

M1 is useful on its own: it can generate DOCX and PDF from 4D code with no editor. Table, list and footnote layout comes in WP-2, because DOCX tests in WP-3 depend on it.

WP-1 may start while the gates are still open. WP-2 and later may not.

### 22.1 Gates

Each gate is a small prototype. If one fails, review the architecture; do not work around it in the model.

| Gate | Must be shown working, on both platforms |
| --- | --- |
| G1 Area in 4D | A native child view in a real form: create, resize, clip, focus, redraw, close, several at once, printing the form, and loading and saving the matching field |
| G2 Japanese input | Compose, convert and commit in that view, with the candidate window in the right place |
| G3 Rendering | One page drawn on screen, in preview and in PDF with the same line breaks, at two display scales |
| G4 Vertical text | Editable vertical text with punctuation, ruby, mixed Latin and correct caret movement |
| G5 DOCX | A Word document opened, edited, saved and reopened in Word with its structure intact |
| G6 Offscreen and pictures | Create, edit, save and export with no interface, and a `wrDC` picture surviving a 4D field and client/server |
| G7 Accessible chrome | A toolbar and one panel from our widget set, read correctly by VoiceOver and Narrator |

### 22.2 Work packages

| WP | Finished when |
| --- | --- |
| 0 | Contracts hold all 109 commands with checked signatures, `WR O` aliases are listed, section 24 is answered, all gates pass, and the developer has supplied an estimate for WP-1 to WP-10 |
| 1 | A document built by commands saves and reloads as an identical model. Undo and errors work. No 4D needed. |
| 2 | Golden pages pass, including tables across pages. Caret positions round-trip. |
| 3 | Validators pass and the round-trip corpus has no unreported difference |
| 4 | The manual’s merge sample runs offscreen to PDF. Trust rules are tested. |
| 5 | Scripted form tests pass on both platforms in light and dark, at two scales |
| 6 | The Japanese IME script and the screen reader script pass in horizontal text |
| 7 | The Japanese corpus passes. Word opens our vertical DOCX as vertical. The IME script passes in vertical text. |
| 8 | Form printing, `WR PRINT` and print merge produce correct paper and PDF on both platforms |
| 9 | Tutorial lessons run. The matrix has no `planned` rows. |
| 10 | A signed release candidate passes section 23 |

### 22.3 First sprint

Build a thin slice through the whole system rather than a large part of one layer.

1. Set up the repository, CMake project, CI and a separate engine target.
2. Write the contract generator and enter the Area and Text Manipulation themes.
3. Implement paragraphs, text and the area registry.
4. Implement `WR New offscreen area`, `WR INSERT TEXT`, `WR Get text`, `WR Error number` and `WR DELETE OFFSCREEN AREA`.
5. Start the G1 and G2 prototypes in parallel.

**Done when** a 4D method creates an offscreen area, inserts `請求書 👨‍👩‍👧 café`, reads back exactly the same text, deletes the area, and gets error 1022 when it uses the area again.

## 23. Release acceptance

All of these must be true before release.

- [ ] All 109 commands are implemented and tested. Any `unsupported` entry has written approval.
- [ ] Original numbers for commands, properties, events, menus and errors are unchanged.
- [ ] Sample code from the original manual runs, apart from documented type changes and the faulty samples in 7.8.
- [ ] The engine builds and passes its tests without 4D or an interface.
- [ ] DOCX, RTF and HTML pass validation and the round-trip corpus, with no unreported loss.
- [ ] Screen, print and PDF break lines and pages in the same places.
- [ ] Japanese input and vertical editing pass the manual script on both platforms.
- [ ] Bidirectional text and font fallback pass their tests.
- [ ] VoiceOver and Narrator can read and edit a document and use every panel.
- [ ] Light, dark and high-contrast appearances pass at every tested scale.
- [ ] Hostile files cause no crash, hang or network request.
- [ ] A failed save never damages the previous file.
- [ ] Performance budgets are met on the reference machines.
- [ ] Manuals, tutorial, migration guide and compatibility matrix ship with the release.
- [ ] Packages are signed, and notarised on macOS.

* [ ] An existing form with an area and its matching field loads, edits and saves without code changes.
* [ ] Opening and accepting a record that holds an original 4D Write document leaves the field byte for byte unchanged.

## 24. Open items

Close these in WP-0 and record each answer in the contracts. Both 2004 manuals are silent or contradictory on items 2 to 7. A running copy of 4D Write settles them. Without one, use the reading given in this spec and mark the entry adapted.

### 24.1 For the developer to verify

| # | Question | How to settle it | Affects |
| --- | --- | --- | --- |
| 1 | Enter all 109 signatures and 49 aliases in the contracts, page by page | Language Reference | Everything |
| 2 | Which menu numbers are right for underline and inside borders | Running copy | 7.8 |
| 3 | What `WR Get text` returns for references, pictures and breaks | Running copy | `TXT-6` |
| 4 | `$6` and `$0` for the close, drag, drop and timer events | Running copy | 7.7 |
| 5 | Names and numbers of the built-in stylesheets | Running copy | `STY-6` |
| 6 | Which error an invalid area property returns: 1048 or 1089 | Running copy | `PRP-2` |
| 7 | Value text returned by `WR GET COMMAND INFO` for each command | Running copy | 7.3 |
| 8 | Version 6.0 command numbers used by four `WR O` commands | 6.0 manual | `OBS-5` |
| 9 | Whether 4D 21 accepts a plug-in area type called `4D Write`, and what plug-in ID existing databases expect | SDK test | D-20 |
| 10 | Load and save of the matching field, including client/server | SDK test | 11.6 |
| 11 | How 4D assigns form-area references on 64-bit builds | SDK test | `ARE-4` |
| 12 | Whether a private PNG chunk survives a 4D picture field and client/server | SDK test | `BLB-6` |
| 13 | Whether a plug-in can read 4D’s method filter, and store tokenised expressions | SDK test | `SEC-3`, `REF-2` |
| 14 | Whether form printing on Windows needs the legacy printing layer | SDK test | 16.1 |
| 15 | Whether 4D 21 still supports Intel Macs | Ask 4D | 3.3 |
| 16 | Whether a PDF page can be embedded as vector through PDFium | Prototype | `PIC-8` |
| 17 | How Word writes vertical text, ruby and bouten in RTF | Word output | 10.3 |

### 24.2 For the product owner to confirm

| # | Question | Assumed here |
| --- | --- | --- |
| 1 | Is a new widget set acceptable in place of Dear ImGui? It costs more at first but meets the accessibility requirement. | Yes |
| 2 | Is `.4ww` / `.4wwt` acceptable? | Yes |
| 3 | Is the MIT licence correct for this product? | Yes |
| 4 | Should documents opened by code compute expressions without asking? | Yes |
| 5 | Is a machine available that still runs 4D Write 2004 or later? | No. Use this spec’s readings. |

## Appendix A. Command inventory (109)

Use this as a checklist. Signatures live in `contracts/commands.json`.

| Theme | Count | Commands |
| --- | --- | --- |
| Area Control | 10 | WR EXECUTE COMMAND, WR GET COMMAND INFO, WR Get doc property, WR Get on command method, WR LOCK COMMAND, WR ON COMMAND, WR REDRAW, WR SCROLL TO SELECTION, WR SET DOC PROPERTY, WR UPDATE MODE |
| Area Options | 9 | WR Build preview, WR GET AREA PROPERTY, WR GET CURSOR COORDINATES, WR GET CURSOR POSITION, WR Get frame, WR SET AREA PROPERTY, WR SET CURSOR POSITION, WR SET FRAME, WR TEXT ACCESS |
| Areas | 6 | WR Area to blob, WR Area to picture, WR BLOB TO AREA, WR DELETE OFFSCREEN AREA, WR New offscreen area, WR PICTURE TO AREA |
| Database Objects | 14 | WR GET DATE AND TIME FORMAT, WR Get HTML expression, WR GET HYPERLINK, WR GET PAGE NUMBER FORMAT, WR GET REFERENCE, WR Get RTF expression, WR INSERT DATE AND TIME, WR INSERT EXPRESSION, WR INSERT FIELD, WR INSERT HTML EXPRESSION, WR INSERT HYPERLINK, WR INSERT PAGE NUMBER, WR Insert picture area, WR INSERT RTF EXPRESSION |
| Documents | 5 | WR GET DOCUMENT INFO, WR LOCK DOCUMENT, WR OPEN DOCUMENT, WR SAVE DOCUMENT, WR SET DOCUMENT INFO |
| Drag and Drop | 3 | WR GET DRAG SOURCE, WR GET DROP INFO, WR GET DROP TARGET |
| Picture Control | 8 | WR DELETE PICTURE IN PAGE, WR GET PICTURE IN PAGE INFO, WR GET PICTURE SIZE, WR Get selected picture, WR INSERT PICTURE, WR SELECT PICTURE IN PAGE, WR SET PICTURE IN PAGE INFO, WR SET PICTURE SIZE |
| Printing | 6 | WR BLOB TO PRINT SETTINGS, WR GET PRINT OPTION, WR PRINT, WR PRINT MERGE, WR Print settings to BLOB, WR SET PRINT OPTION |
| Tabs | 4 | WR ADD TAB, WR DELETE TAB, WR GET TAB, WR SET TAB |
| Style Sheet | 14 | WR ADD STYLESHEET TAB, WR APPLY STYLESHEET, WR Create stylesheet, WR DELETE STYLESHEET, WR DELETE STYLESHEET TAB, WR Get stylesheet font, WR GET STYLESHEET INFO, WR GET STYLESHEET TAB, WR Get stylesheet text prop, WR SET STYLESHEET FONT, WR SET STYLESHEET INFO, WR SET STYLESHEET TAB, WR SET STYLESHEET TEXT PROP, WR UPDATE STYLESHEET |
| Text Manipulation | 20 | WR BACKSPACE, WR DELETE SELECTION, WR Direct find, WR Find, WR Get font, WR GET PARAGRAPHS, WR Get selected text, WR GET SELECTION, WR Get styled text, WR Get text, WR Get text property, WR GET WORDS, WR INSERT STYLED TEXT, WR INSERT TEXT, WR Mouse to selection, WR Replace, WR SELECT, WR SET FONT, WR SET SELECTION, WR SET TEXT PROPERTY |
| Utilities | 10 | WR COLOR TO RGB, WR Count, WR Error number, WR Error text, WR FONTS TO ARRAY, WR Get on error method, WR Get on event method, WR ON ERROR, WR ON EVENT, WR RGB to color |

`WR Count` keeps object types 0–16 and adds 100 tables, 101 sections, 102 footnotes and 103 bookmarks.

## Appendix B. Property, event and error numbers

Original values come from the [2004 constants page](https://4d.developpez.com/documentation/4DDoc2004/CMU/CMU89155.HTM), the [area property page](https://documentation.help/4D-Write/CMU89479.HTM) and the [text property page](https://documentation.help/4D-Write/CMU89480.HTM).

### B.1 Area properties

| Original | Meaning |
| --- | --- |
| 0, 1, 2 | Confirm dialog, save preview, allow undo |
| 3, 4 | Modified, fixed print size (not for area 0) |
| 5 | Convert dialog. Accepted, does nothing. |
| 6, 7 | Minimized button title, window title (use the text parameter) |
| 8, 9 | Minimum width and height before the area becomes a button |
| 10, 11 | Save and load templates on the server |
| 12 | Convert field references by name (0) or number (1) |
| 13 | Zoom, 25 to 800 (was 25 to 500) |
| 14, 15 | Allow drag, allow drop |
| 16 | Spelling as you type |
| 17 | Timer interval in ticks |
| 18 | Open with the zoom used last (1) or at 100% (0, default) |

| Extension | Values |
| --- | --- |
| 100 Interface language | 0 automatic, 1 English, 2 Japanese, 3 French, 4 German, 5 Spanish |
| 101 Appearance | 0 system, 1 light, 2 dark |
| 102 Default save format | 0 DOCX, 1 native, 2 RTF, 3 HTML |
| 103 Fetch external resources | 0 no (default), 1 yes |
| 104 Trust | 0 never, 1 always, 2 by origin (default) |
| 105 Gesture zoom | 0 off, 1 on (default) |
| 106 Dim page in dark mode | 0 no (default), 1 yes |
| 107 Autosave interval | Seconds, 0 off (default) |
| 108 | Not used. See property 16. |
| 109 Preview format | 0 PNG, 1 JPEG, 2 SVG, 3 PDF |

### B.2 Document properties

| Original | Meaning |
| --- | --- |
| 0, 1 | First page number, view mode (0 page, 1 normal, new 2 outline) |
| 2–9 | View rulers, frames, headers, footers, pictures, horizontal scrollbar, vertical scrollbar, status bar |
| 10–14 | View menu bar, standard, format, style and borders palettes |
| 15–17 | View invisible characters, references, column separators |
| 18–23 | Different first page, different left and right, widow and orphan, unit, default tab, language |
| 24–28 | Column count, column spacing, binding, opposite pages, right first page |
| 29, 30 | Text margins: left or inside, right or outside |
| 31, 32 | Text margins: top, bottom |
| 33, 34 | Header: top edge and bottom edge, both from the top of the paper |
| 35, 36 | Footer: top edge and bottom edge, both from the bottom of the paper |
| 37, 38 | Paper width, paper height |
| 39–42 | Dead left margin, dead top margin, printable width, printable height (read only) |
| 43, 44 | Document size and undo buffer size in bytes (read only) |
| 45, 46 | Horizontal splitter, vertical splitter |
| 47, 48 | Link colour, visited link colour |
| 49 | Frame around the area in the form |
| 50, 51 | View first-page header, first-page footer |
| 52, 53 | First-page top margin, bottom margin |
| 54–57 | First-page header top and bottom, footer top and bottom |
| 58, 59 | Draft mode, column width (read only) |

Properties 31–36 apply to every page except the first when property 18 is on. The first page then uses 50–57.

The manual lists 21 language codes for property 23, and Japanese is not among them. Add Japanese (1041) and any other LCID with a dictionary.

| Extension | Values |
| --- | --- |
| 100 Writing mode | 0 horizontal, 1 vertical-rl, 2 vertical-lr |
| 101 | Not used. See area property 13. |
| 102 Fit | 0 none, 1 page, 2 width |
| 103 Strict kinsoku | 0 off, 1 on |
| 104 Line grid | 0 off, otherwise the pitch |
| 105 | Not used. See view mode 2. |
| 106 Page order | 0 left to right, 1 right to left. Follows writing mode unless set. |
| 107 Hyphenation | 0 off, 1 on |
| 108 Hanging punctuation | 0 off, 1 on |

### B.3 Text properties

| Original | Meaning |
| --- | --- |
| 0–3 | Bold, italic, shadow, strikethrough |
| 4 | Underline: 0 none, 1 single, 2 word, 3 double, 4 hatched |
| 5, 6 | 0 none, 1 superscript, 2 subscript. Case: 0 lower case, 1 capitals, 2 small capitals |
| 7, 8 | Font number, font size |
| 9–13 | Colours: text, background, strikethrough, underline, shadow |
| 14–16 | Link appearance, stylesheet number, user property |
| 32 | Alignment: 0 left, 1 centre, 2 right, 3 full |
| 33–37 | Line spacing, bullet, left margin, first indent, right margin |
| 38–40 | Border background colour, line colour, line style (0–11) |
| 41–47 | Borders: left, right, inside top, inside bottom, spacing, top, bottom |
| 64 | Tab count (read only) |

| Extension | Meaning |
| --- | --- |
| 100–102 | Highlight colour, space before, space after |
| 103–106 | Outline level, keep with next, keep lines, widow control |
| 107–109 | Character spacing, kerning, ligatures |
| 110 | Emphasis mark: 0 none, 1 sesame, 2 dot, 3 circle |
| 111 | Orientation: 0 automatic, 1 upright, 2 rotated |
| 112 | Tate-chu-yoko: 0 off, 1 on, 2 automatic |
| 113–115 | Language (LCID), list level, list restart |

### B.4 Extension events

100 selection changed, 101 content changed, 102 scroll, 103 zoom, 104 pinch, 105 tap, 106 long press, 107 link hover, 108 files dropped, 109 composition started or ended.

### B.5 Extension menu commands

9001 vertical or horizontal for the whole document, 9002 insert table, 9003 section break, 9004 ruby, 9005 footnote, 9006 bookmark, 9007 table of contents, 9008 outline view, 9009 convert tabbed text to a table, 9010 freeze all references, 9011 export PDF, 9012 word count.

### B.6 New error codes

| Code | Meaning |
| --- | --- |
| 1101 | Original 4D Write document, which is not supported |
| 1102 | The native file needs a newer version |
| 1107 | Command unavailable in the current state |
| 1108 | Panel command on an offscreen area |
| 1109 | Valid only inside an event method |
| 1110 | DOC converter not installed |
| 1113 | Picture format cannot be converted |
| 1114 | References need a cooperative process |
| 1115 | External resource blocked |
| 1116 | File type mismatch, or an original 4D Write file would be overwritten |
| 1117 | Import limit exceeded |
| 1118 | Reference skipped because the document is not trusted |
| 1119 | The selection is not in a table |

Codes 1103 to 1106, 1111 and 1112 are left unused. The proposals gave them to cases that already have an original code:

| Case | Original code |
| --- | --- |
| Invalid blob, including a styled fragment or an old print settings blob | 1074 |
| Picture holds no document | 1017 |
| Invalid area | 1022 |
| Unknown menu command | 1092 |
| Reserved stylesheet | 1094 |
| No printer selected | 1014 |
| Selection out of order | 1013 |
| Font not installed | 1077 |
| Unknown stylesheet | 1078 |

## Appendix C. Migration notes for existing 4D code

The migration guide must cover each of these.

1. Declare variables passed to `WR` commands as Longint and Text, including `$2` to `$6` in event methods.
2. In key events, `$6` is a Unicode code point.
3. Text committed by an IME does not fire key events. Code that filters typing must also check event 101 or 109.
4. Saving without a type writes DOCX. Set area property 102 to 1 for the old behaviour.
5. Old blobs, files, area pictures and print settings are not supported and there is no conversion tool. A form area whose field holds an old document opens read only and leaves the field alone.
6. Previews and area pictures are PNG, not PICT or EMF.
7. `HTM3` writes HTML5.
8. The table wizard creates real tables. Older tabbed tables stay as paragraphs until converted with command 9009.
9. Documents a user opens from disk do not run expressions until allowed. See area property 104.
10. Form printing on Windows may need the legacy printing layer, depending on the result of gate G1.
11. Commands removed in V6.0.x are still absent.
12. Documents may look different and break lines and pages in other places. Check layouts that depend on exact fit, such as pre-printed forms.

Forms, area names and matching fields need no change. Neither do `WR ON ERROR` methods or `WR EXECUTE COMMAND` calls on locked commands.

## Appendix D. Origins and sources

### D.1 What came from each proposal

| Proposal | Used here | Not used, and why |
| --- | --- | --- |
| `meta-DESIGN.md` | The base: command inventory, contracts, number ranges, position rules, DOCX mapping, WriteKit, threading table, work packages | Error codes that duplicate originals, extension properties that duplicate originals, `.4wt` for new templates, the `4dWr` chunk name, tables scheduled after DOCX |
| `gpt-DESIGN.md` | Proof-of-concept gates, first sprint, layer rules, undo rules, test layers, acceptance list, source authority | Dear ImGui for the chrome; the same numbering problems as above |
| `gemini-DESIGN.md` | Content-hashed pictures, dry-run reference check, fixed evaluation order, rich event details, colour tokens, logical size for the button fallback, multi-scale layout tests, ThreadSanitizer | C++/Rust ambiguity, `.4wz` extensions, reading of legacy files, which is out of scope, mapping of old print settings |

New in this spec: everything in 2.3, 7.8 and 11.6, which comes from the 2004 manuals, plus the trust-by-origin rule, protection against overwriting legacy files, numeric security limits, values for section and table properties, a C interface for the DOC converter, gate G7 and the reordered work packages.

### D.2 Sources

**Original manuals**

- 4D Write Language Reference, version 2004.6 (PDF text supplied by the product owner)
- 4D Write User Reference, version 2004 (PDF text supplied by the product owner)

**Online**

- [4D Write language reference, v11 mirror](https://documentation.help/4D-Write/)
- [4D Write 2004 constants](https://4d.developpez.com/documentation/4DDoc2004/CMU/CMU89155.HTM)
- [4D Write error codes](https://documentation.help/4D-Write/CMU89156.HTM)
- [4D Write obsolete commands](https://documentation.help/4D-Write/CMU89417.HTM)
- [`WR ON EVENT`](https://documentation.help/4D-Write/CMU89174.HTM)
- [`WR SET AREA PROPERTY`](https://documentation.help/4D-Write/CMU89479.HTM)
- [`WR SET TEXT PROPERTY`](https://documentation.help/4D-Write/CMU89480.HTM)
- [4D Plug-in SDK](https://github.com/4d/4D-Plugin-SDK)
- [4D 21.1 system requirements](https://us.4d.com/211-lts)

The PDF text has no figures, so tables that were images are missing, such as the style and colour lists for the obsolete commands. The online language reference pages are third-party copies of 4D’s manuals. Use the original PDFs for the WP-0 check.
