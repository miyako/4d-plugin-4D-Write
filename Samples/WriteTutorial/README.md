# Tutorial project

Ten lessons for 4D Write. Each step shows its code beside the document it makes. The document is live: type in it, format it, use its menus.

| Lesson | Steps |
|:--|:--|
| 1. A first document | with WriteKit, with commands, find and replace |
| 2. The look of text | characters, paragraphs, tabs, style sheets |
| 3. Pages | headers and footers, columns, sections, table of contents |
| 4. Tables and pictures | from data, the look of a table, pictures |
| 5. Letters to people | fields, a letter each, from a collection, values to text |
| 6. Japanese and vertical writing | readings, vertical |
| 7. The area on a form | everything on, a viewer, fewer commands |
| 8. Events and commands | while typing, your own Save |
| 9. Files and printing | save and export, open a Word file, in a field, print |
| 10. Errors, trust and speed | two ways, files from others, many documents |

## Open it

You need 4D 21 LTS and a copy of the whole repository, because the project uses WriteKit from its source.

1. Create the folder `Samples/WriteTutorial/Plugins` and copy `Write.bundle` there (on Windows, the folder `Write` from `Write/Write-test/Plugins`).
2. Open `Project/WriteTutorial.4DProject` in 4D.

The window opens by itself. To open it again, run the method `tutorial_open`.

Each step is a project method, `lesson<number>_<name>`. It receives the document as `$doc`. Copy one into your own project to start from it: create the document with `cs.Write.Document.new()`, or with `cs.Write.Area` for an area on a form. Files that lessons write go to `Output`. The names and addresses are invented.

## 1. A first document

Build a document from top to bottom with the WriteKit classes (cs.Write), or with the WR commands. Both work on the same area, and you can mix them.

### With WriteKit

`paragraph` starts a paragraph, `run` adds text to it, and each call returns the object, so calls chain. Method: [`lesson1_text`](Project/Sources/Methods/lesson1_text.4dm).

```4d
$doc.clear()
$doc.paragraph("Harbor Books").font("Georgia"; 22).bold().color("#1F6FB4")
$doc.paragraph("Reading group, first evening").italic().space(0; 12)
$doc.paragraph("We meet on Thursday at ").run("7:30 pm").bold()
$doc.paragraph("Bring a book that you want to talk about. Tea and biscuits are on us.")
```

![With WriteKit](../../docs/manual/images/lesson1_text.png)

### With commands

The same with `WR` commands: insert, select, set a property. `$doc.ref` is the area number that the commands take. Method: [`lesson1_commands`](Project/Sources/Methods/lesson1_commands.4dm).

```4d
$doc.clear()
$area:=$doc.ref
WR INSERT TEXT($area; "Harbor Books"+Char(Carriage return)+"We meet on Thursday at 7:30 pm.")
WR SET SELECTION($area; 0; 12)
WR SET FONT($area; "Georgia")
WR SET TEXT PROPERTY($area; wr font size; 22)
WR SET TEXT PROPERTY($area; wr bold; 1)
WR SET TEXT PROPERTY($area; wr text color; 0x001F6FB4)
```

### Find and replace

Read text back and replace it. The look of the replaced words stays. Method: [`lesson1_read`](Project/Sources/Methods/lesson1_read.4dm).

```4d
lesson1_text($doc)
$area:=$doc.ref
WR SET SELECTION($area; 0; 0)
$found:=WR Find($area; "Thursday"; 1; 0; 1)  // whole word, any case, from the start again
WR INSERT TEXT($area; "Friday")  // the found text is selected: this replaces it
$found:=$found+WR Replace($area; "biscuits"; "cake"; 1; 0; 1; 1)
```

![Find and replace](../../docs/manual/images/lesson1_read.png)

## 2. The look of text

Characters have a font, a size, colors and effects. Paragraphs have an alignment, margins, spacing, borders and tabs. Style sheets give both a name.

### Characters

A look set on a run stays in that run. Method: [`lesson2_characters`](Project/Sources/Methods/lesson2_characters.4dm).

```4d
$doc.clear()
$p:=$doc.paragraph("Text can be ").size(14)
$p.run("bold").bold()  // a run has its own look; text() goes on with that of the paragraph
$p.text(", ").run("underlined").underline()
$p.text(" or ").run("struck out").strikethrough()
$p:=$doc.paragraph("It can have a ").size(14)
$p.run("color").color("#C2410C")
$p.text(", ").run("a marker").highlight("#FDE68A")
$p:=$doc.paragraph("Water is H").size(14)
$p.run("2").set(wr superscript or subscript; wr subscript)
$p.text("O. ").run("Small capitals").set(wr capital case; wr small capitals)
$p:=$doc.paragraph("More about it: ").size(14)
$p.run("4d.com").link("https://www.4d.com")
```

![Characters](../../docs/manual/images/lesson2_characters.png)

### Paragraphs

WriteKit takes lengths in points. Commands take them in the unit of the document, centimeters at first. Method: [`lesson2_paragraphs`](Project/Sources/Methods/lesson2_paragraphs.4dm).

```4d
$text:="The harbor library lends books, maps and sea charts. Members keep them for three weeks. Reserve by telephone, or at the desk near the door."
$doc.clear()
For each ($k; [wr left justified; wr centered; wr full justified])
	$doc.paragraph($text).set(wr justification; $k).space(0; 10)
End for each 
$p:=$doc.paragraph("Note: closed on Mondays.").space(6; 10)  // a frame with a colored background
For each ($k; [wr left border; wr right border; wr top border; wr bottom border])
	$p.set($k; 1)
End for each 
$p.set(wr border back color; 0x00FEF3C7).set(wr border line color; 0x00D97706).set(wr border spacing; 0.2)
For each ($text; ["Novels"; "Maps"; "Sea charts"])
	$doc.paragraph($text).bullet()
End for each
```

![Paragraphs](../../docs/manual/images/lesson2_paragraphs.png)

### Tabs

A right tab with a dot leader makes a price list. Method: [`lesson2_tabs`](Project/Sources/Methods/lesson2_tabs.4dm).

```4d
$doc.clear()
WR SET DOC PROPERTY($doc.ref; wr unit; 2)
$doc.paragraph("Menu").font("Georgia"; 18).space(0; 8)
For each ($row; [["Soup of the day"; "4.80"]; ["Fish pie"; "12.50"]; ["Apple tart"; "5.20"]])
	$doc.paragraph($row[0]+Char(Tab)+$row[1])
	WR ADD TAB($doc.ref; 300; wr right tab; ".")
End for each
```

![Tabs](../../docs/manual/images/lesson2_tabs.png)

### Style sheets

Change the style sheet, update it, and every paragraph that follows it changes. Method: [`lesson2_styles`](Project/Sources/Methods/lesson2_styles.4dm).

```4d
$doc.clear()
$doc.addStyle("Heading"; {font: "Georgia"; size: 18; bold: True; color: "#0F766E"; before: 12; after: 4; level: 1})
$doc.addStyle("Body"; {size: 11; align: "justify"; after: 6})
$doc.paragraph("Opening hours").style("Heading")
$doc.paragraph("We are open from Tuesday to Sunday, from ten to six.").style("Body")
$doc.paragraph("Membership").style("Heading")
$doc.paragraph("Membership is free for people who live in the town.").style("Body")
$area:=$doc.ref
$doc.addStyle("Heading"; {color: "#7C3AED"})
For ($number; 1; WR Count($area; wr nb stylesheets))
	WR UPDATE STYLESHEET($area; $number)  // now the paragraphs change
End for 
WR SET SELECTION($area; 0; 1)
```

![Style sheets](../../docs/manual/images/lesson2_styles.png)

## 3. Pages

Headers and footers repeat on every page. Sections have their own paper, margins and columns.

### Headers and footers

*Keep with next* holds a heading and its text on one page. Method: [`lesson3_headers`](Project/Sources/Methods/lesson3_headers.4dm).

```4d
$doc.clear()
$doc.section.paper(420; 595).margins(60)  // A5, in points
$doc.header("Harbor Library").footer("Page {page}")
For ($i; 1; 10)
	$doc.paragraph("Shelf "+String($i)).bold().size(14).space(10; 4).set(wr keep with next; 1)
	$doc.paragraph(tutorial_words($i)).align("justify")
End for
```

![Headers and footers](../../docs/manual/images/lesson3_headers.png)

### Columns

The title has a section of its own, above the columns. Method: [`lesson3_columns`](Project/Sources/Methods/lesson3_columns.4dm).

```4d
$doc.clear()
$doc.section.paper(595; 842).margins(56)
$doc.paragraph("The Harbor Gazette").font("Georgia"; 28).align("center").space(0; 12)
$doc.newSection("continuous").columns(2; 18).set(wr section column separator; 1)
$doc.paragraph("Low tide").bold().size(14)
$doc.paragraph(tutorial_words(1)).align("justify").space(0; 8)
For each ($title; ["New books"; "On paper"; "In the kitchen"])
	$i+=1
	$doc.paragraph($title).bold().size(14)
	$doc.paragraph(tutorial_words($i+1)+" "+tutorial_words($i+2)).align("justify").space(0; 8)
End for each 
$doc.columnBreak()
$doc.paragraph("The next evening").bold().size(14)
$doc.paragraph(tutorial_words(5)+" "+tutorial_words(6)).align("justify")
```

![Columns](../../docs/manual/images/lesson3_columns.png)

### Sections

A section can start a page with another paper direction. Method: [`lesson3_sections`](Project/Sources/Methods/lesson3_sections.4dm).

```4d
$doc.clear()
$doc.section.paper(420; 595).margins(50)
$doc.paragraph("A portrait page").size(18)
$doc.paragraph(tutorial_words(1))
$doc.newSection("page").paper(595; 420)
$doc.paragraph("A landscape page").size(18)
$doc.paragraph("Good for wide tables.")
```

### Table of contents

The table of contents takes the paragraphs that have an outline level. Page numbers stay right when text moves. Method: [`lesson3_contents`](Project/Sources/Methods/lesson3_contents.4dm).

```4d
$doc.clear()
$doc.section.paper(420; 595).margins(50)
$doc.addStyle("Heading"; {size: 16; bold: True; before: 10; after: 4; level: 1})
$doc.paragraph("Contents").size(20).space(0; 8)
$doc.paragraph("")
WR INSERT TOC($doc.ref)
WR SET DOC PROPERTY($doc.ref; wr unit; 2)  // points
WR ADD TAB($doc.ref; 320; wr right tab; ".")
For each ($title; ["Arrival"; "The reading room"; "Leaving"])
	$doc.pageBreak()
	$doc.paragraph($title).style("Heading")
	$doc.paragraph(tutorial_words(2)).footnote("Opening hours differ in winter.")
End for each 
$doc.compute()
```

![Table of contents](../../docs/manual/images/lesson3_contents.png)

## 4. Tables and pictures

A table takes its rows from a collection. Pictures sit in a line of text, or anywhere on the page.

### From data

One row for each element of the collection, one column for each attribute that you name. Method: [`lesson4_table`](Project/Sources/Methods/lesson4_table.4dm).

```4d
$items:=[{name: "Atlas of tides"; copies: 2; price: 34.5}; {name: "Knots and ropes"; copies: 5; price: 12}; {name: "Birds of the bay"; copies: 3; price: 18.9}]
$doc.clear()
$doc.paragraph("New books").bold().size(16).space(0; 6)
$table:=$doc.table($items.length+1; 3)
$table.cell(1; 1).text("Title")
$table.cell(1; 2).text("Copies")
$table.cell(1; 3).text("Price")
$table.fill($items; ["name"; {path: "copies"; align: "right"}; {path: "price"; format: "###,##0.00"; align: "right"}]; 2)
```

![From data](../../docs/manual/images/lesson4_table.png)

### The look of a table

Set the look of cells, rows and columns after the table is there. Method: [`lesson4_look`](Project/Sources/Methods/lesson4_look.4dm).

```4d
$doc.clear()
$table:=$doc.table(5; 3)
$table.headerRows(1).width(1; 220).width(2; 90).width(3; 90)
For ($c; 1; 3)
	$table.cell(1; $c).text(["Boat"; "Berth"; "Paid"][$c-1]).bold().color("#FFFFFF").fill("#1F6FB4").align("center"; "middle")
End for 
For ($r; 2; 5)
	$table.cell($r; 1).text(["Marlin"; "Petrel"; "Sandpiper"; "Tern"][$r-2])
	$table.cell($r; 2).text("B"+String($r*3)).align("center")
	$table.cell($r; 3).text(["yes"; "no"; "yes"; "yes"][$r-2]).align("center")
	If ($r%2=1)
		For ($c; 1; 3)
			$table.cell($r; $c).fill("#EEF4FB")
		End for 
	End if 
End for
```

![The look of a table](../../docs/manual/images/lesson4_look.png)

### Pictures

A picture in the text moves with the words. A picture on the page stays in its place. Method: [`lesson4_picture`](Project/Sources/Methods/lesson4_picture.4dm).

```4d
$doc.clear()
READ PICTURE FILE(File("/RESOURCES/boat.png").platformPath; $picture)
$doc.paragraph("A picture in the text ").picture($picture; 60).text(" moves with the words.")
$doc.paragraph("A picture on the page stays where you put it.").space(20; 0)
WR SET DOC PROPERTY($doc.ref; wr unit; 2)
WR INSERT PICTURE($doc.ref; $picture; 1; 320; 200; 0; 0)  // on this page, 320 and 200 points from its corner
WR SET SELECTION($doc.ref; 0; 0)
```

![Pictures](../../docs/manual/images/lesson4_picture.png)

## 5. Letters to people

A document can hold fields and expressions instead of text. Computing puts in the values, and a merge makes one letter for each record.

### Fields

References take their values from the current record. Method: [`lesson5_fields`](Project/Sources/Methods/lesson5_fields.4dm).

```4d
$doc.clear()
READ ONLY([Clients])  // so that nobody waits for this record
ALL RECORDS([Clients])
ORDER BY([Clients]; [Clients]name; >)
$doc.paragraph("").field(->[Clients]contact)
$doc.paragraph("").field(->[Clients]name)
$doc.paragraph("").field(->[Clients]city).space(0; 24)
$doc.paragraph("Dear ").field(->[Clients]contact).text(",").space(0; 8)
$doc.paragraph("Our books show a balance of ").field(->[Clients]balance; "###,##0.00").text(". Please pay by ").field(->[Clients]due).text(".")
$doc.compute()
WR EXECUTE COMMAND($doc.ref; wr cmd view references)  // shows names or values
WR EXECUTE COMMAND($doc.ref; wr cmd view references)
```

![Fields](../../docs/manual/images/lesson5_fields.png)

### A letter each

One PDF with a letter for each record of the selection. Method: [`lesson5_letters`](Project/Sources/Methods/lesson5_letters.4dm).

```4d
lesson5_fields($doc)
WR SET PRINT OPTION($doc.ref; wr destination option; 3; 0; tutorial_output().file("letters.pdf").platformPath)
WR PRINT MERGE($doc.ref; Table(->[Clients]); 0)
```

### From a collection

No table is needed: a collection of objects works too. Method: [`lesson5_merge`](Project/Sources/Methods/lesson5_merge.4dm).

```4d
$doc.clear()
$doc.paragraph("Dear ").expression("member.name").text(",").space(0; 8)
$doc.paragraph("You borrowed ").expression("books").text(" books. They are due back on ").expression("due"; "yyyy-MM-dd").text(".")
$letters:=$doc.merge([{id: "ada"; member: {name: "Ada"}; books: 3; due: !2027-03-15!}; {id: "ben"; member: {name: "Ben"}; books: 2; due: !2027-03-22!}])
$folder:=tutorial_output().folder("members")
$folder.create()
$doc.merge([{id: "ada"; member: {name: "Ada"}; books: 3; due: !2027-03-15!}]; {folder: $folder; name: "id"; extension: ".docx"})
$doc.fromBlob($letters[1].toBlob())
For each ($letter; $letters)
	$letter.close()
End for each
```

![From a collection](../../docs/manual/images/lesson5_merge.png)

### Values to text

Turn references into plain text before you send a document to someone else. Method: [`lesson5_freeze`](Project/Sources/Methods/lesson5_freeze.4dm).

```4d
lesson5_fields($doc)
WR EXECUTE COMMAND($doc.ref; wr cmd freeze all references)
```

## 6. Japanese and vertical writing

Lines can run from top to bottom and from right to left. Readings, emphasis marks and a grid of lines work in both directions.

### Readings

Readings (ruby) above the characters, and marks for emphasis. Method: [`lesson6_horizontal`](Project/Sources/Methods/lesson6_horizontal.4dm). [`tutorial_mincho`](Project/Sources/Methods/tutorial_mincho.4dm) gives the name of a Japanese book font that this computer has.

```4d
$doc.clear()
$doc.paragraph("港の図書館").font(tutorial_mincho; 24).align("center").space(0; 16)
$p:=$doc.paragraph("").font(tutorial_mincho; 14)
$p.run("港").ruby("みなと")
$p.text("の").run("図書館").ruby("としょかん")
$p.text("は、").run("火曜日").set(wr emphasis mark; 1)
$p.text("から開いています。")
```

![Readings](../../docs/manual/images/lesson6_horizontal.png)

### Vertical

Lines run from right to left. Short numbers stand upright. Method: [`lesson6_vertical`](Project/Sources/Methods/lesson6_vertical.4dm).

```4d
$doc.clear()
$doc.section.paper(420; 595).margins(60).writingMode("vertical-rl")
$doc.paragraph("ご案内").font(tutorial_mincho; 22).space(0; 16)
$p:=$doc.paragraph("読書会を").font(tutorial_mincho; 14)
$p.run("12").set(wr tate chu yoko; 1)
$p.text("月")
$p.run("15").set(wr tate chu yoko; 1)
$p.text("日に開きます。「海」の本を一冊お持ちください。")
$doc.paragraph("港の図書館").font(tutorial_mincho; 14).align("right").space(20; 0)
```

![Vertical](../../docs/manual/images/lesson6_vertical.png)

## 7. The area on a form

Draw a plug-in area of the type 4D Write on a form. You decide what people see and may do.

### Everything on

Menus, toolbars, rulers and the status bar are there when you want them. Method: [`lesson7_editor`](Project/Sources/Methods/lesson7_editor.4dm).

```4d
lesson2_styles($doc)
For each ($p; [wr view menubar; wr view rulers; wr view standard palette; wr view format palette; wr view style palette; wr view borders palette; wr view statusbar; wr view frames])
	WR SET DOC PROPERTY($doc.ref; $p; 1)
End for each 
WR SET DOC PROPERTY($doc.ref; wr view mode; 1)
```

### A viewer

The same area without tools, for reading. Method: [`lesson7_viewer`](Project/Sources/Methods/lesson7_viewer.4dm).

```4d
lesson2_styles($doc)
For each ($p; [wr view menubar; wr view rulers; wr view standard palette; wr view format palette; wr view style palette; wr view borders palette; wr view statusbar])
	WR SET DOC PROPERTY($doc.ref; $p; 0)
End for each 
WR LOCK DOCUMENT($doc.ref; 1)
```

### Fewer commands

Lock a command and it turns grey in the menus and the toolbar. Your code can still run it. Method: [`lesson7_limits`](Project/Sources/Methods/lesson7_limits.4dm).

```4d
lesson2_styles($doc)
WR LOCK COMMAND($doc.ref; wr cmd open; 1)
WR LOCK COMMAND($doc.ref; wr cmd new; 1)
WR GET COMMAND INFO($doc.ref; wr cmd open; $applied; $value; $name; $status)
```

## 8. Events and commands

A method of yours can run when people type, click or drop, and instead of a menu command.

### While typing

The method gets the area and the event. Type a digit in the area: the method refuses it. Method: [`lesson8_events`](Project/Sources/Methods/lesson8_events.4dm).

```4d
$doc.clear()
$doc.paragraph("Type here. Digits are refused, and the window title counts the words.")
WR ON EVENT($doc.ref; wr on key; "tutorial_event")
WR ON EVENT($doc.ref; wr on content change; "tutorial_event")
```

### Your own Save

Choose File > Save in the area: your method runs instead. Method: [`lesson8_commands`](Project/Sources/Methods/lesson8_commands.4dm).

```4d
lesson2_styles($doc)
WR ON COMMAND($doc.ref; "tutorial_command")
```

## 9. Files and printing

The native format keeps everything. Word files, HTML, RTF and text go in and out. PDF goes out.

### Save and export

The extension of the file chooses the format. Method: [`lesson9_save`](Project/Sources/Methods/lesson9_save.4dm).

```4d
lesson2_styles($doc)
For each ($extension; [".4ww"; ".docx"; ".html"; ".rtf"; ".txt"; ".pdf"])
	$doc.save(tutorial_output().file("library"+$extension))
End for each
```

### Open a Word file

The report names what the format could not keep. Method: [`lesson9_open`](Project/Sources/Methods/lesson9_open.4dm).

```4d
lesson9_save($doc)
$doc.open(tutorial_output().file("library.docx"))
$report:=$doc.report
```

### In a field

A BLOB field can hold a document. Method: [`lesson9_field`](Project/Sources/Methods/lesson9_field.4dm).

```4d
lesson2_styles($doc)
$client:=ds.Clients.all().first()
$client.letter_:=$doc.toBlob()
If (Not($client.save().success))
	return "The record is in use"
End if 
$doc.clear()
$doc.fromBlob($client.letter_)
```

### Print

Print without a dialog, here to a PDF file. Method: [`lesson9_print`](Project/Sources/Methods/lesson9_print.4dm).

```4d
lesson3_headers($doc)
WR SET PRINT OPTION($doc.ref; wr destination option; 3; 0; tutorial_output().file("printed.pdf").platformPath)
WR PRINT($doc.ref; 0; 1)
```

## 10. Errors, trust and speed

Commands leave an error number, classes throw. A document can hold expressions: forbid them in files that come from others.

### Two ways

After a command, read `WR Error number`. Around classes, use `Try`. Method: [`lesson10_errors`](Project/Sources/Methods/lesson10_errors.4dm).

```4d
$doc.clear()
WR SET FRAME($doc.ref; 99)  // there is no such frame
$said:="Command: "+String(WR Error number($doc.ref))+" "+WR Error text(WR Error number($doc.ref))
Try
	$doc.paragraph("x").style("No such style")
Catch
	$said+=" Class: "+String(Last errors[0].errCode)+" "+Last errors[0].message
End try
$doc.clear()
```

### Files from others

`{trust: False}` stops the expressions of a file. Files that your code opens are trusted unless you say no. In files that a person opens, expressions do not run by themselves. Method: [`lesson10_trust`](Project/Sources/Methods/lesson10_trust.4dm).

```4d
$file:=tutorial_output().file("expression.4ww")
$doc.clear()
$doc.paragraph("Shelf 1 holds: ").expression("tutorial_words(1)")
$doc.save($file)
$doc.open($file; {trust: False})
WR EXECUTE COMMAND($doc.ref; wr cmd compute references)
$error:=WR Error number($doc.ref)
$doc.open($file; {trust: True}).compute()
```

### Many documents

A document without a window opens fast enough to use in a loop. Method: [`lesson10_speed`](Project/Sources/Methods/lesson10_speed.4dm).

```4d
$start:=Milliseconds
WR UPDATE MODE($doc.ref; 0)
$doc.clear()
For ($i; 1; 300)
	$doc.paragraph("Line "+String($i))
End for 
WR UPDATE MODE($doc.ref; 1)
$last:=Milliseconds
For ($i; 1; 50)
	$small:=cs.Write.Document.new()
	$small.paragraph("Ticket "+String($i))
	$small.close()
End for
```

## Check it

`tutorial_check` runs every step without a window, compares what it says with `Resources/lessons.json`, compiles the project and prints `PASS` or `FAIL`. It writes each document to `Output/check`, or to the folder given with `--user-param`. In this folder:

```bash
"/Applications/4D 21.3 LTS (100719)/tool4d.app/Contents/MacOS/tool4d" --opening-mode interpreted --startup-method=tutorial_check --create-data "--data=$PWD/Data/check.4DD" "--project=$PWD/Project/WriteTutorial.4DProject"
```

After that run you can use `--opening-mode compiled` too. A picture of a page:

```bash
../../Write/build/writectl convert Output/check/lesson2_tabs.4ww lesson2_tabs.png --page 1 --scale 2
```

`tutorial_form_check` runs the steps in the window, in 4D. It writes `form_check.json` and a picture of each lesson to the `Logs` folder beside the data file:

```bash
open -n -a "/Applications/4D 21.3 LTS (100719)/4D.app" --args --project "$PWD/Project/WriteTutorial.4DProject" --opening-mode interpreted --create-data --data "$PWD/Data/tutorial.4DD" --user-param tutorial_form_check
```
