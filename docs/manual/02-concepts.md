# Concepts

## Areas

| Area | Made by | Ends |
|:--|:--|:--|
| On a form | The form | With the form |
| Offscreen | `WR New offscreen area` or `cs.Write.Document.new()` | When you delete it |
| In a window | `cs.Write.Window.new()` | When the window closes |

An offscreen area belongs to the application, not to the process. Delete each one with `WR DELETE OFFSCREEN AREA`, always in loops.

Offscreen areas can be used in preemptive processes. Fields and expressions cannot: computing them there gives error 1114.

## Positions

A position is a place between two characters. 0 is before the first one. In `Offer`, the positions 0 and 5 select the whole word.

- A paragraph mark counts as one character. So does a picture or a reference, which `WR Get text` gives as the character U+FFFC.
- Each header and footer has positions of its own. `WR SET FRAME` changes between them and the text.
- `WR SET SELECTION($area; 0; 1000000)` selects everything: a position after the end counts as the end.
- Characters outside the basic plane, such as emoji, count as two, as in 4D.

Most commands work on the selection. Select first, then change.

## Looks

A look is a set of numbered [text properties](reference/codes.md#wr-text-properties). Some belong to characters (bold, size, color), others to whole paragraphs (alignment, margins, line spacing). `WR SET TEXT PROPERTY` changes both kinds.

`WR Get text property` gives the value for the selection. Its last parameter is 1 when all of the selection has that value.

A **style sheet** is a look with a name:

<!-- BEGIN sample sample_styles -->
```4d
var $area; $style; $same : Integer
$area:=WR New offscreen area
WR INSERT TEXT($area; "Chapter one")
$style:=WR Create stylesheet($area; "Chapter"; 1; "C")  // 1: for paragraphs. Ctrl or Command, Shift and C
WR SET STYLESHEET TEXT PROP($area; $style; wr font size; 18; 1)
WR SET STYLESHEET TEXT PROP($area; $style; wr justification; wr centered; 1)
WR SET STYLESHEET TEXT PROP($area; $style; wr outline level; 1; 1)  // for the table of contents
WR SET SELECTION($area; 0; 0)
WR APPLY STYLESHEET($area; $style)
WR DELETE OFFSCREEN AREA($area)
```
<!-- END sample -->

Applying a style sheet copies its look to the text. You can still change the text afterwards.

## Units

Lengths are in the unit of the document. A new document takes centimeters unless you change `wr unit`:

| `wr unit` | |
|--:|:--|
| 0 | centimeters |
| 1 | inches |
| 2 | pixels, 72 to the inch |
| 3 | millimeters |
| 4 | points |

Font sizes are always in points. The classes of WriteKit take points everywhere, whatever the unit.

## Colors

A color is `0x00RRGGBB`: `0x00FF0000` is red. -1 is automatic. `WR RGB to color` makes one from three values of 0 to 65535, and the theme [WR Standard colors](reference/codes.md#wr-standard-colors) has the usual ones.

## Pages and sections

The [document properties](reference/codes.md#wr-document-properties) hold the paper, the margins, the columns, the headers and the view.

A **section** is a part of the document with its own paper, margins, columns and direction of text. `WR INSERT SECTION BREAK` starts one, and `WR SET SECTION PROPERTY` changes it.

Japanese vertical text is a property of the section:

<!-- BEGIN sample sample_vertical -->
```4d
var $doc : cs.Write.Document
$doc:=cs.Write.Document.new()
$doc.section.paper(419.5; 595.3).margins(48).writingMode("vertical-rl")
$doc.paragraph("吾輩は猫である。名前はまだ無い。")
$doc.paragraph("東京").ruby("とうきょう")
$doc.close()
```
<!-- END sample -->

In vertical text, a number of two to four half-width digits, such as the 12 of “12月”, stands upright across the line (縦中横). Numbers such as “12.5” or “10:30” lie sideways with the Latin text. To change this for some text, set `wr tate chu yoko` to 0 (off), 1 (on, for any half-width characters) or 2 (automatic, the default), or choose it in the Character panel.

## Tables

A table has rows and cells. Each cell holds paragraphs. `WR INSERT TABLE` makes one at the caret; `WR SET TABLE PROPERTY` changes the cells that are selected. The classes are easier:

<!-- BEGIN sample sample_table -->
```4d
var $doc : cs.Write.Document
var $table : cs.Write.Table
$doc:=cs.Write.Document.new()
$table:=$doc.table(3; 2).headerRows(1)
$table.cell(1; 1).text("Item").bold().fill("#EEF4FB")
$table.cell(1; 2).text("Price").bold().fill("#EEF4FB").align("right"; "middle")
$table.fill([{name: "Pen"; price: 1.5}; {name: "Paper"; price: 12}]; ["name"; {path: "price"; format: "###,##0.00"; align: "right"}]; 2)
$doc.close()
```
<!-- END sample -->

4D Write 2004 had no such tables: its table wizard made tabbed text. That text opens as it is, and `wr cmd convert to table` makes a table of it.

## Errors

A command that fails does nothing and sets the error of its area.

```4d
WR SET FONT(letter; "No such font")
If (WR Error number(letter)#0)
	ALERT(WR Error text(WR Error number(letter)))
End if
```

- Every command sets the error, so look at it before the next one. 0 means that it worked.
- `WR Error number(0)` is for commands without an area.
- An area that does not exist gives error 1022.

A method can watch all of them:

```4d
WR ON ERROR("write_error")
```

```4d
// write_error
#DECLARE($area : Integer; $error : Integer; $message : Text)
LOG EVENT(Into 4D debug message; "4D Write "+String($error)+": "+$message)
```

The classes of WriteKit throw a 4D error instead. See [Errors in WriteKit](07-writekit.md#errors). All codes are in [Error codes](reference/errors.md).
