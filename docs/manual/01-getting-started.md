# Getting started

## Install

1. Quit 4D.
2. Copy `Write.bundle` to the `Plugins` folder of your project, beside the `Project` folder. Make the folder if there is none.
3. Copy `WriteKit.4dbase` to the `Components` folder, if you want the [classes](07-writekit.md).
4. Open the project.

The commands that start with `WR` are now in the method editor. The plug-in asks for no licence key.

## Put a document on a form

1. Open a form and draw a **plug-in area**.
2. In the property list, choose the type **4D Write**.
3. Name the variable, for example `letter`, and declare it: `var letter : Integer`.
4. Run the form. You can type at once.

The variable holds the **area reference**. Almost every command takes it first.

```4d
WR INSERT TEXT(letter; "Hello")
```

To keep the document in a record, name a BLOB field after the area: `letter_` for the area `letter`. See [Record fields](05-database.md#record-fields).

## A first document

An offscreen area needs no form. It also works in tool4d. With the classes of WriteKit (`$file` is a `4D.File`):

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

Close the document when you are done: it stays in memory until then.

## The same kind of thing with commands

Code written for the 2004 plug-in looks like this (`$path` is a text):

<!-- BEGIN sample sample_commands -->
```4d
var $area; $first; $last : Integer
var $type : Text
$area:=WR New offscreen area
WR INSERT TEXT($area; "Offer"+Char(Carriage return))
WR INSERT TEXT($area; "Dear Ms Tanaka,"+Char(Carriage return))
WR INSERT TEXT($area; "The price is 1,200.00")
WR SET SELECTION($area; 0; 5)  // the characters 1 to 5: Offer
WR SET FONT($area; "Georgia")
WR SET TEXT PROPERTY($area; wr font size; 20)
WR SET TEXT PROPERTY($area; wr bold; 1)
If (WR Find($area; "1,200.00"; 0; 0; 0)=1)  // selects what it finds
	WR SET TEXT PROPERTY($area; wr text color; 0x00C00000)
	WR GET SELECTION($area; $first; $last)
End if
$type:="DOCX"
WR SAVE DOCUMENT($area; $path; $type)
WR DELETE OFFSCREEN AREA($area)
```
<!-- END sample -->

Positions count characters, and 0 is the start of the text. Classes and commands work on the same area, so you can mix them: `$doc.ref` is the area reference.

## Next

- [Concepts](02-concepts.md) explains positions, looks and sections.
- Coming from 4D Write 2004? Read the [migration guide](../migration/README.md).
