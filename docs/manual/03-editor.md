# The editor

## What people see

From top to bottom: the menu bar, the toolbars (standard, format, style, borders), the ruler, the document and the status bar. When the area is narrow, buttons that do not fit move into a menu at the end of the toolbar.

The menus are File, Edit, View, Insert, Format, Style, Tools and Find. Panels, such as Find or Paragraph, open inside the area. Escape closes them.

The interface follows the language of the database: English, Japanese, French, German or Spanish. `wr interface language` sets another one. It also follows the light or dark appearance of the system, unless `wr appearance` says otherwise. The page stays white.

## Views

| `wr view mode` | |
|--:|:--|
| 0 | Page: real pages. Headers and footers can be edited |
| 1 | Normal: one long text, without pages |
| 2 | Outline: the headings. Drag one to move it with its text |

Zoom goes from 25 to 800 percent, with the slider, a pinch, or Ctrl or Command and the wheel. `wr fit` fits the page or its width.

## The keyboard

> **Waiting for approval.** Some keys below follow the original 4D Write, not the habits of macOS. They may still change.

| Keys | |
|:--|:--|
| Arrows | By character or line |
| Ctrl or Command + ← → | By word |
| Ctrl or Command + ↑ ↓ | By paragraph |
| Home, End | Start or end of the line |
| Ctrl or Command + Home, End | Start or end of the document |
| Page up, Page down | Scroll. The caret stays |
| Shift with any of these but the page keys | Extends the selection |
| Ctrl or Command + Backspace, Delete | Delete a word |
| Tab in a table | The next cell. After the last one, a new row |
| Alt or Option + Tab in a table | A tab |
| Enter of the numeric keypad | Page break, or column break in a text with columns |
| Escape in a header, footer or footnote | Back to the text |

On macOS these differ from other applications:

| Keys | Here | Usual on macOS |
|:--|:--|:--|
| Command + ← → | By word | Start or end of the line |
| Command + ↑ ↓ | By paragraph | Start or end of the document |
| Command + Backspace | Deletes a word | Deletes to the start of the line |
| Home, End | Start or end of the line | Scroll to the start or end |

Option + ← → also moves by word, as usual on macOS.

| Ctrl or Command and | |
|:--|:--|
| Z, Shift Z or Y | Undo, redo |
| X, C, V, A | Cut, copy, paste, select all |
| N, O, S, Shift S, P | New, open, save, save as, print |
| F, G, Shift H | Find, find next, replace |
| B, I, U | Bold, italic, underline |
| Shift L, E, R, J | Left, center, right, justify |
| K | Link |
| Shift 8 | Show invisible characters |
| Shift M | Full window |
| Shift and the key of a style sheet | Apply it |

Shortcuts of your own 4D menus may use the same keys. Check them in your application.

## The mouse

- Double-click selects a word and the space after it. Triple-click selects a paragraph.
- Click in the left margin to select a line, double-click there for a paragraph.
- Drag a selection to move it. In a table, drag the edge of a column to resize it.
- Double-click a picture to open its panel. Ctrl or Command and a click reaches a picture behind the text.
- Right-click opens a menu.

## Change what people can do

| To | Use |
|:--|:--|
| Hide the menu bar, a toolbar or the ruler | `WR SET DOC PROPERTY` with `wr view menubar`, `wr view rulers`, … and 0 |
| Make the document read-only | `WR TEXT ACCESS` with 1 |
| Lock the document itself | `WR LOCK DOCUMENT` with 1 |
| Switch off one command | `WR LOCK COMMAND` |
| Replace a command by your method | [`WR ON COMMAND`](04-events.md#change-what-a-menu-does) |
| Refuse dragging or dropping | `WR SET AREA PROPERTY` with `wr allow drag`, `wr allow drop` |
| Refuse undo | `WR SET AREA PROPERTY` with `wr allow undo` |

Area 0 sets the default of areas made later:

```4d
WR SET AREA PROPERTY(0; wr allow drag; 0)
```

## Known limits

- No automatic hyphenation. Soft hyphens work.
- Find has no regular expressions.
- Text cannot be dragged out of the area to other objects of the form.
- The ruler does not move the page margins. Use Page setup.
- There are no selection handles for touch screens.
- Screen readers get the text only while the area has the keyboard, and not its formatting. VoiceOver itself was not tried.
- Typing Japanese was tested with a script in a form, not by hand with an input method.
