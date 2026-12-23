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

The keys are those of the system.

| | macOS | Windows |
|:--|:--|:--|
| By character or line | Arrows | Arrows |
| By word | Option + ← → | Ctrl + ← → |
| Start or end of the line | Command + ← → | Home, End |
| By paragraph | Option + ↑ ↓ | Ctrl + ↑ ↓ |
| Start or end of the text | Command + ↑ ↓ | Ctrl + Home, End |
| Scroll to the start or end | Home, End. The caret stays | |
| By screen | Option + Page Up, Page Down | Page Up, Page Down |
| Scroll by screen | Page Up, Page Down. The caret stays | |
| Delete a word | Option + Delete ⌫ or ⌦ | Ctrl + Backspace or Delete |
| Delete to the start or end of the line | Command + Delete ⌫ or ⌦ | |
| Copy, cut, paste | Command + C, X, V | Ctrl + C, X, V, or Ctrl + Insert, Shift + Delete, Shift + Insert |

Shift with a key that moves the caret extends the selection. In vertical text the arrows follow the text: ↑ and ↓ move along the line.

| On both | |
|:--|:--|
| Command or Ctrl + Enter | Page break |
| Command or Ctrl + Shift + Enter | Column break in a text with columns |
| Tab in a table | The next cell. After the last one, a new row |
| Option or Alt + Tab in a table | A tab |
| Escape in a header, footer or footnote | Back to the text |

| Command | macOS | Windows |
|:--|:--|:--|
| Undo | ⌘Z | Ctrl+Z |
| Redo | ⇧⌘Z | Ctrl+Y |
| Select all | ⌘A | Ctrl+A |
| New, open, save, save as, print | ⌘N, ⌘O, ⌘S, ⇧⌘S, ⌘P | Ctrl+N, O, S, Shift+S, P |
| Find, find next | ⌘F, ⌘G | Ctrl+F, Ctrl+G or F3 |
| Replace | ⌥⌘F | Ctrl+H |
| Bold, italic, underline | ⌘B, ⌘I, ⌘U | Ctrl+B, I, U |
| Left, center, right | ⌘{, ⌘\|, ⌘} | Ctrl+L, E, R |
| Justify | ⇧⌘J | Ctrl+J |
| Link | ⌘K | Ctrl+K |
| Show invisible characters | ⇧⌘8 | Ctrl+Shift+8 |
| Full window | ⇧⌘M | Ctrl+Shift+M |
| Apply a style sheet | ⇧⌘ and its key | Ctrl+Shift and its key |

The shortcuts of the original for alignment (Shift with L, E, R or J) and Replace (Shift with H) work too.

Shortcuts of your own 4D menus may use the same keys. Check them in your application.

## The mouse

- Double-click selects a word and the space after it. Triple-click selects a paragraph.
- Click in the left margin to select a line, double-click there for a paragraph.
- Drag a selection to move it. Option on macOS, or Ctrl on Windows, copies it. In a table, drag the edge of a column to resize it.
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
