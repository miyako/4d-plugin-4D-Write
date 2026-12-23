# The WriteKit classes

WriteKit is a component with the classes of `cs.Write`. They use the `WR` commands and add nothing to the file, so you can change one method at a time and mix both.

```4d
$doc:=cs.Write.Document.new()          // an empty document
$doc:=cs.Write.Document.new($file)     // a file
$area:=cs.Write.Area.new(letter)       // the area on a form
```

Lengths are in points. Colors are `"#1F6FB4"`, a number or `{red; green; blue}`. `.ref` is the area reference for `WR` commands. The source is in `Component/WriteKit`.

## Write from top to bottom

A document grows at its end. `paragraph()`, `table()` and `newSection()` add to it, and what they return changes only that piece:

<!-- BEGIN sample sample_classes -->
```4d
var $doc : cs.Write.Document
$doc:=cs.Write.Document.new()
$doc.addStyle("Title"; {font: "Georgia"; size: 20; bold: True; color: "#1F6FB4"; after: 12; level: 1})
$doc.paragraph("Offer").style("Title")
$doc.paragraph("Dear Ms Tanaka,").space(0; 6)
$doc.paragraph("Thank you for your request. The price is ").run("1,200.00").bold()
$doc.footer("Page {page}")
$doc.save($file)
$doc.close()
```
<!-- END sample -->

Functions that change something return their object, so calls can follow each other. `run()` returns the new characters, not the paragraph: what follows it changes only those.

A new paragraph starts with the look of the style sheet Normal, not of the paragraph above.

## Tables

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

## Errors

A call that fails throws a 4D error with the [code](reference/errors.md) of the command.

```4d
Try
	$doc.open($file)
Catch
	ALERT(Last errors[0].message)
End try
```

Without `Try`, 4D shows the error or calls the method of `ON ERR CALL`.

## cs.Write.Document

A document without a window. `cs.Write.Document.new($file)` opens a file; without one it is empty.

<!-- BEGIN writekit Document -->
| Function | |
|:--|:--|
| `.close()` | Frees the document. An area on a form belongs to its form. |
| `.open($file; $options)` → cs.Write.Document | Opens .4ww, .docx, .html, .rtf or .txt. A file that code opens may run its 4D expressions; `{trust: False}` forbids it, for files from others. |
| `.save($file)` → cs.Write.Document | Saves in the format of the file's extension: .4ww, .docx, .html, .rtf, .txt or .pdf. |
| `.exportPDF($file)` → cs.Write.Document | Writes a PDF file. |
| `.toBlob()` → 4D.Blob | The document in the native format, to keep in a field or an attribute. |
| `.fromBlob($blob)` → cs.Write.Document | Replaces the document by one from `.toBlob()`. |
| `.report` → Object | What the last import could not keep. |
| `.clear()` → cs.Write.Document | An empty document in place of this one. Asks nothing, also on a form. |
| `.paragraph($text)` → cs.Write.Paragraph | Adds a paragraph at the end. It starts with the look of the style sheet Normal, if there is one, not of the paragraph above. |
| `.table($rows; $columns)` → cs.Write.Table | Adds a table at the end. |
| `.pageBreak()` → cs.Write.Document | Starts a new page. |
| `.columnBreak()` → cs.Write.Document | What follows goes to the next column of the section. |
| `.section` → cs.Write.Section | The last section, the one that is being written. |
| `.newSection($kind)` → cs.Write.Section | Starts a section: `"page", "continuous", "even"` or `"odd"`. |
| `.header($text)` → cs.Write.Document | Writes the header or footer of every page. `"{page}"` stands for the page number. |
| `.footer($text)` → cs.Write.Document | The same for the footer. |
| `.addStyle($name; $look)` → cs.Write.Document | Creates a style sheet, or changes the one with that name. `$look`: see Style.apply(). |
| `.compute()` → cs.Write.Document | Computes fields, expressions and dates. |
| `.merge($items; $options)` → Collection | One new document for each object. A field [Table]name takes the attribute `"name"`, an expression the attribute with its text (a path such as `"customer.name"` works too). Other references stay as they are. `$options`: `{folder: 4D.Folder; name: Text; extension: ".pdf"}` saves each one there and returns no documents: name is the attribute that names the files. |
| `.text` → Text | All the text, without its look. |
| `.pages` → Integer | The number of pages. |
<!-- END writekit -->

## cs.Write.Section

What `$doc.section` and `$doc.newSection()` return.

<!-- BEGIN writekit Section -->
| Function | |
|:--|:--|
| `.writingMode($mode)` → cs.Write.Section | `"horizontal", "vertical-rl"` (Japanese) or `"vertical-lr"`. |
| `.paper($width; $height)` → cs.Write.Section | The size of the paper, in points. |
| `.margins($top; $right; $bottom; $left)` → cs.Write.Section | One value for all sides, or top, right, bottom and left. |
| `.columns($count; $spacing)` → cs.Write.Section | The number of columns, and the points between them. |
| `.set($property; $value)` → cs.Write.Section | Any section property, by its wr section constant. |
| `.get($property)` → Real | Gives the value of a property, by its wr constant. |
<!-- END writekit -->

## cs.Write.Paragraph

What `$doc.paragraph()` returns. It also has the [functions of text](#functions-of-text).

<!-- BEGIN writekit Paragraph -->
| Function | |
|:--|:--|
| `.text($text)` → cs.Write.Paragraph | Appends text with the look of the paragraph. |
| `.run($text)` → cs.Write.Run | Appends text and returns it, to give it a look of its own. |
| `.field($field; $format)` → cs.Write.Paragraph | Appends a field of the current record. `$format` is a 4D number or date format. |
| `.expression($expression; $format)` → cs.Write.Paragraph | Appends a 4D expression. merge() replaces it when an object has a property of that name. |
| `.picture($picture; $width; $height)` → cs.Write.Paragraph | Appends a picture in the line. Sizes are in points; with only a width the picture keeps its proportions. |
| `.pageNumber()` → cs.Write.Paragraph | The page number. |
| `.footnote($text)` → cs.Write.Paragraph | A footnote at the end of the paragraph. |
| `.bookmark($name)` → cs.Write.Paragraph | Gives a name to the paragraph. |
| `.style($name)` → cs.Write.Paragraph | Applies a style sheet by its name. It must exist: see Document.addStyle(). |
| `.align($align)` → cs.Write.Paragraph | `"left", "center", "right"` or `"justify"`. |
| `.space($before; $after)` → cs.Write.Paragraph | Points before and after the paragraph. |
| `.level($level)` → cs.Write.Paragraph | 1 for a chapter, 2 for a section of it, …; 0 for text. Tables of contents and outlines use it. |
| `.bullet()` → cs.Write.Paragraph | Marks the paragraph with a bullet. |
<!-- END writekit -->

## cs.Write.Run

Some characters, from `$paragraph.run()` or `$area.selection`. It also has the [functions of text](#functions-of-text).

<!-- BEGIN writekit Run -->
| Function | |
|:--|:--|
| `.link($url)` → cs.Write.Run | Makes the text a link. |
<!-- END writekit -->

## Functions of text

Paragraphs, runs and cells have these. They return the object they were called on.

<!-- BEGIN writekit _Text -->
| Function | |
|:--|:--|
| `.value` → Text | The text of the range. |
| `.bold($on)` → the same | Bold, or not with False. |
| `.italic($on)` → the same | Italic, or not with False. |
| `.underline($on)` → the same | Underlined, or not with False. |
| `.strikethrough($on)` → the same | Struck through, or not with False. |
| `.font($name; $size)` → the same | Font family, and size in points. |
| `.size($points)` → the same | Font size in points. |
| `.color($color)` → the same | Text color: `"#1F6FB4"`, a number (0x00RRGGBB) or `{red; green; blue}`. |
| `.highlight($color)` → the same | Color behind the text. |
| `.ruby($reading)` → the same | The reading of the text, above it or to its right in vertical text. |
| `.set($property; $value)` → the same | Any text property, by its wr constant. |
| `.get($property)` → Real | Gives the value of a property, by its wr constant. |
<!-- END writekit -->

## cs.Write.Table

What `$doc.table()` returns.

<!-- BEGIN writekit Table -->
| Function | |
|:--|:--|
| `.cell($row; $column)` → cs.Write.Cell | A cell. Rows and columns count from 1. |
| `.fill($items; $paths; $row)` → cs.Write.Table | Writes a value of each element, one row for each, from `$row` (1 when it is missing). `$paths`: names of attributes, or `{path; format; align}`. |
| `.width($column; $points)` → cs.Write.Table | The width of a column, in points. |
| `.headerRows($rows)` → cs.Write.Table | The first `$rows` rows are repeated on every page. |
<!-- END writekit -->

## cs.Write.Cell

What `$table.cell()` returns. It also has the [functions of text](#functions-of-text).

<!-- BEGIN writekit Cell -->
| Function | |
|:--|:--|
| `.text($text)` → cs.Write.Cell | Replaces the text of the cell. |
| `.paragraph` → cs.Write.Paragraph | The content as a paragraph, to append fields, pictures and runs. |
| `.align($horizontal; $vertical)` → cs.Write.Cell | `"left", "center", "right"` or `"justify"`; and `"top", "middle"` or `"bottom"`. |
| `.fill($color)` → cs.Write.Cell | The background. |
| `.property($property; $value)` → cs.Write.Cell | Any table property, by its wr table constant, of this cell, its row or its column. |
<!-- END writekit -->

## cs.Write.Style

One object for the whole project: `cs.Write.Style.me`.

<!-- BEGIN writekit Style -->
| Function | |
|:--|:--|
| `.color($color)` → Integer | A color for the WR commands (0x00RRGGBB) from `"#1F6FB4"`, a number or `{red; green; blue}` (0 to 255). |
| `.apply($doc; $number; $look)` | Sets the attributes of `$look` on a style sheet: `{font; size; bold; italic; underline; color; align; before; after; level}`, all optional. |
<!-- END writekit -->

## cs.Write.Area

An area on a form. It also has the functions of [cs.Write.Document](#cs-write-document).

<!-- BEGIN writekit Area -->
| Function | |
|:--|:--|
| `.insert($text)` → cs.Write.Area | Replaces the selection. |
| `.selection` → cs.Write.Run | The selected characters, as text to give a look to. |
| `.select($first; $last)` → cs.Write.Area | Selects the characters between two positions. |
| `.command($command)` → cs.Write.Area | Runs a command of the menus, by its wr cmd constant. |
| `.on($event; $method)` → cs.Write.Area | Calls `$method` for an event (`$event`: a wr on constant, or -1 for all). |
| `.modified` → Boolean | Whether the document has unsaved changes. |
<!-- END writekit -->

## cs.Write.Window

A document in a window of its own.

```4d
$window:=cs.Write.Window.new({title: "Letter"; left: 80; top: 80; width: 900; height: 700})
$window.area.insert("Dear ")
```

The window belongs to the process that opens it, which must keep running: one with a form on screen, or a worker. When the user closes it and the document has unsaved changes, it asks: Save, Don't Save or Cancel. `ask: False` in the options, or 0 for `wr confirm dialog`, closes it without asking. So does `.close()`.

<!-- BEGIN writekit Window -->
| Function | |
|:--|:--|
| `.close()` | Closes the window and its document, without asking. |
<!-- END writekit -->
