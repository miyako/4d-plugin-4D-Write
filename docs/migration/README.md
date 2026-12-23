# Migrating from 4D Write 2004

This guide is for projects that used the 4D Write plug-in of 4D 2004 and now run, or will run, in 4D 21 LTS or later. The last part is about [4D Write Pro](#if-you-use-4d-write-pro).

**In short:** your `WR` code runs as it is. Documents saved by the old plug-in do **not** open, so convert them first. A few things behave differently, and this page lists them all.

1. [What stays the same](#what-stays-the-same)
2. [Before you leave the old 4D](#before-you-leave-the-old-4d)
3. [Install](#install)
4. [Old documents](#old-documents)
5. [What works differently](#what-works-differently)
6. [External windows](#external-windows)
7. [Commands that no longer work](#commands-that-no-longer-work)
8. [Moving to the classes](#moving-to-the-classes)
9. [If you use 4D Write Pro](#if-you-use-4d-write-pro)
10. [Checklist](#checklist)

## What stays the same

- All 158 commands, with their names, parameters and numbers. [Compatibility](../compatibility.md) lists each one.
- The constants, such as `wr bold`, and the numbers of menu commands, events and errors.
- The area type **4D Write**. Form areas keep working, with their object and variable names.
- Fields that load and save by themselves: the area `letter` still uses the field `letter_`.
- Methods for `WR ON EVENT`, `WR ON COMMAND` and `WR ON ERROR`, with the same parameters.
- `WR PRINT MERGE`, print options, fields and expressions in the text.

The original plug-in was not available to compare with. We followed its manuals.

## Before you leave the old 4D

The old plug-in reads old documents. This one does not, so do the work while the old 4D still runs. If it is already gone, see [Without the old 4D](#without-the-old-4d).

1. Find where documents are kept: `.4w7` and `.4wt` files, BLOB fields, picture fields, and fields whose names end in `_`.
2. Convert them with [the methods below](#old-documents).
3. Keep a printed or PDF copy of a few important documents, to compare.
4. Keep the old data file.

## Install

1. Convert the project to 4D 21 as usual.
2. Remove the old 4D Write from `Plugins` and copy `Write.bundle` there. Copy `WriteKit.4dbase` to `Components` if you want the classes.
3. Open the project and compile it. Declare every variable that you pass to a `WR` command, as Longint (Integer) or Text.

## Old documents

### What happens when one is opened

| Where the old document is | What happens |
|:--|:--|
| A file, with `WR OPEN DOCUMENT` or File > Open | Error 1101. The area keeps its document |
| A BLOB, with `WR BLOB TO AREA` | Error 1101. The area keeps its document |
| A picture, with `WR PICTURE TO AREA` | Error 1017: no document is found in it |
| The field of a form area | The area is empty and read-only, with error 1101. **The field is not changed** when the record is saved |
| A styled text or print settings in a BLOB | Error 1074 |

An old file is also never written over: `WR SAVE DOCUMENT` to its path gives error 1116.

The plug-in recognises old documents by the codes at their start, such as `4WR7`. This was tested with files made for the test, because we had no real ones. Try a copy of yours.

### Convert them with three methods

The first two run in the **old** 4D and write RTF, a format that both plug-ins know. The third runs in 4D 21.

RTF does not carry everything:

| Lost or changed | Instead |
|:--|:--|
| Fields and expressions become text | Insert them again in your templates, by hand or with `WR INSERT FIELD` |
| Links to methods | Insert them again |
| Style sheets, page pictures, headers | Check them. This depends on what the old plug-in writes |

So convert **finished letters** with these methods, and **rebuild templates** by hand.

**In the old 4D**, for a file:

<!-- BEGIN sample write_export -->
```4d
// write_export (path of the old document; path of the new file)   For the old 4D: uses only what 4D 2004 has.
C_TEXT($1; $2; $from; $to; $type)
C_LONGINT($0; $area; $error)
$from:=$1
$to:=$2
$area:=WR New offscreen area
$type:=""
WR OPEN DOCUMENT($area; $from; $type)
$error:=WR Error number($area)
If ($error=0)
	$type:="RTF "
	WR SAVE DOCUMENT($area; $to; $type)
	$error:=WR Error number($area)
End if
WR DELETE OFFSCREEN AREA($area)
$0:=$error
```
<!-- END sample -->

For a document in a field:

<!-- BEGIN sample write_export_field -->
```4d
// write_export_field (pointer to the BLOB field; path of the new file)   For the old 4D: uses only what 4D 2004 has.
C_POINTER($1; $field)
C_TEXT($2; $to; $type)
C_LONGINT($0; $area; $error)
$field:=$1
$to:=$2
$error:=0
If (BLOB size($field->)>0)
	$area:=WR New offscreen area
	WR BLOB TO AREA($area; $field->)
	$error:=WR Error number($area)
	If ($error=0)
		$type:="RTF "
		WR SAVE DOCUMENT($area; $to; $type)
		$error:=WR Error number($area)
	End if
	WR DELETE OFFSCREEN AREA($area)
End if
$0:=$error
```
<!-- END sample -->

Call the second for each record, with a name that finds the record again:

```4d
ALL RECORDS([Letters])
While (Not(End selection([Letters])))
	$error:=write_export_field(->[Letters]letter_;$folder+String([Letters]ID)+".rtf")
	NEXT RECORD([Letters])
End while
```

The two export methods use only commands of 4D 2004, but we could not run them there. Try them on a few records first.

**In 4D 21**, put each one back:

<!-- BEGIN sample write_import_field -->
```4d
// write_import_field (path of the RTF file; pointer to the BLOB field)   For 4D 21. Save the record afterwards.
#DECLARE($from : Text; $field : Pointer) : Integer
var $area; $error : Integer
var $type : Text
$area:=WR New offscreen area
WR SET AREA PROPERTY($area; wr trust; 0)
WR OPEN DOCUMENT($area; $from; $type)
$error:=WR Error number($area)
If ($error=0)
	$field->:=WR Area to blob($area; 1)
	$error:=WR Error number($area)
End if
WR DELETE OFFSCREEN AREA($area)
return $error
```
<!-- END sample -->

```4d
ALL RECORDS([Letters])
While (Not(End selection([Letters])))
	$path:=$folder+String([Letters]ID)+".rtf"
	If (Test path name($path)=Is a document)
		$error:=write_import_field($path; ->[Letters]letter_)
		If ($error=0)
			SAVE RECORD([Letters])
		End if
	End if
	NEXT RECORD([Letters])
End while
```

This replaces the old document in the field. Work on a copy of the data file, and keep the RTF files.

### Without the old 4D

4D Write Pro, a part of 4D, imports old documents: files (`.4w7`, `.4wt`) with [`WP Import document`](https://developer.4d.com/docs/WritePro/commands/wp-import-document), and BLOBs with [`WP New`](https://developer.4d.com/docs/WritePro/commands/wp-new). Save them from there as DOCX with `WP EXPORT DOCUMENT`, and open the DOCX here. 4D's documentation lists which features of 4D Write it keeps. It needs a licence for 4D Write Pro.

We did not try this way. Test it with a few documents before you convert them all.

## What works differently

### Saving and formats

- `WR SAVE DOCUMENT` without a type and without an extension writes **DOCX**. For the old behaviour, a native document, call `WR SET AREA PROPERTY(0; wr default save format; 1)` when the application starts.
- The type `4WR7` still works and writes the **new** native format. The old plug-in cannot read it. The usual extension is now `.4ww`, and `.4wwt` for templates.
- `HTM3` writes HTML5.
- Word 97–2003 files (`.doc`) give error 1110. Use DOCX.
- `WR Build preview`, `WR Area to picture` and picture fields hold PNG, not PICT.
- BLOBs from `WR Get styled text` and `WR Print settings to BLOB` have a new format. Make them again.
- `WR Direct find` searches only documents in the new format. It returns -2 for others.

### Typing and events

- In `wr on key`, `$6` is a Unicode code point, not a Macintosh character code. Compare with `Character code`.
- Text from an input method (Japanese, Chinese, Korean) does not cause `wr on key`. Use also `wr on composition` or `wr on content change`.
- The keys that move the caret are those of the system, not those of the original. On macOS, Option moves by word and Command goes to the ends of the line; Home and End scroll. On Windows, Page Up and Page Down move the caret. See [The keyboard](../manual/03-editor.md#the-keyboard).
- Enter on the numeric keypad starts a new paragraph. In the original it was a page break: use Command or Ctrl + Enter.

### Templates, record fields and trust

- Templates for new records are now named `letter_.4wwt`. Old template files are not read: rebuild them.
- Expressions run in documents from fields, and in files that your code opens. For a file that the user opens, 4D Write asks first. Set `wr trust` to change this. See [Trust](../manual/06-files-and-printing.md#trust).
- Expressions are not computed in preemptive processes (error 1114).

### Menus

- The menus are inside the area, at its top, and have the same command numbers. `WR EXECUTE COMMAND`, `WR LOCK COMMAND` and `WR ON COMMAND` work as before.
- Commands that open a panel return at once. They do not wait until the user closes it.
- The table wizard, `wr cmd table wizard`, inserts a real table. Tables that the old wizard made of tabs stay as text. Select one and run `wr cmd convert to table`.

### Printing

- A PDF file can be the destination on macOS and, new, on Windows (not tested there): `WR SET PRINT OPTION` with `wr destination option` 3.
- Forms with an area print at the size that the area has in the form. `Print form` in 4D 21 does not let it grow, so make it high enough for its text. On Windows it can come out blank; see [Print a form](../manual/06-files-and-printing.md#print-a-form).
- Old BLOBs with print settings give error 1074.

### Layout

Fonts, line breaking and hyphenation are new, so lines and pages can break in other places. Check everything that must fit exactly: pre-printed forms, labels, invoices with a fixed number of lines.

### Constants

The constants have the same names and values. There are new ones, most of them from 100 on. Code with numbers instead of constants runs too.

## External windows

`Open external window` with `_4D Write` no longer exists in 4D 21. Use the class:

```4d
// Before: $area:=Open external window(80;80;980;780;8;"Letter";"_4D Write")
$window:=cs.Write.Window.new({title: "Letter"; left: 80; top: 80; width: 900; height: 700})
WR INSERT TEXT($window.area.ref; "Dear ")
```

- The window lives in the process that opens it. That process must keep running: one with a form on screen, or a worker.
- It closes **without asking** about unsaved changes. Save in your own code first.

## Commands that no longer work

These used the command numbers of version 6.0, which the 2004 manuals do not list. They give error 1092:

| Command | Use |
|:--|:--|
| `WR O DO COMMAND` | `WR EXECUTE COMMAND` |
| `WR O EXPERT COMMAND` | `WR LOCK COMMAND` |
| `WR O MENU STATUS` | `WR GET COMMAND INFO` |
| `WR O ON MENU` | `WR ON COMMAND` |

The other `WR O …` commands work. They measure in points and use numbers for fonts; a font number is good only until 4D quits. Commands that 4D Write had already dropped before 2004 are still missing.

## Moving to the classes

You do not have to. If you want to, change one method at a time:

| Commands | Classes |
|:--|:--|
| `WR New offscreen area` | `cs.Write.Document.new()` |
| `WR INSERT TEXT` | `.paragraph("…")`, `.text("…")`, `.run("…")` |
| `WR SET SELECTION`, then `WR SET TEXT PROPERTY` | `.bold()`, `.size(18)`, `.color("#C00000")` on what you just wrote |
| `WR SAVE DOCUMENT` | `.save($file)` |
| `WR PRINT MERGE` for objects | `.merge($collection)` |
| `WR Error number` after each call | `Try … Catch` |

See [The WriteKit classes](../manual/07-writekit.md).

## If you use 4D Write Pro

4D Write Pro (commands `WP …`, form object of its own) and this plug-in can be in one project. Their documents are different.

- Move documents as DOCX, in both directions. `.4wp` files are not read here. We did not test files made by 4D Write Pro.
- Formulas in a 4D Write Pro document do not become live expressions here. They come as text.
- The languages have nothing in common: code with `WP` commands must be written again. The classes of [WriteKit](../manual/07-writekit.md) come closest.

Choose this plug-in when you have code for 4D Write 2004 to keep, or need Japanese vertical text.

## Checklist

**In the old 4D**

- [ ] Found all documents: files, templates, BLOB fields, picture fields
- [ ] Exported finished documents to RTF
- [ ] Listed the fields and expressions of every template
- [ ] Kept reference prints and a copy of the data file

**In 4D 21**

- [ ] Installed `Write.bundle`, and `WriteKit.4dbase` if wanted
- [ ] Compiled without errors
- [ ] Decided the default save format (`wr default save format`)
- [ ] Replaced `Open external window` by `cs.Write.Window`
- [ ] Searched for `WR O DO COMMAND`, `WR O EXPERT COMMAND`, `WR O MENU STATUS` and `WR O ON MENU`
- [ ] Checked methods for `wr on key`
- [ ] Imported the RTF files in a copy of the data file
- [ ] Rebuilt the templates, and named them `letter_.4wwt`
- [ ] Compared prints with the reference prints
- [ ] Told your users about the new keys and the question for documents they open
