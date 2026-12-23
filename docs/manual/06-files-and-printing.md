# Files and printing

## Formats

| Extension | Type | Open | Save |
|:--|:--|:--|:--|
| `.4ww` | `4WWD` | yes | yes. Keeps everything |
| `.4wwt` | `4WWT` | yes, as a new document | yes, a template |
| `.docx` | `DOCX` | yes | yes |
| `.rtf` | `RTF` | yes | yes |
| `.html`, `.htm` | `HTML`, `HTM3` | yes | yes, as HTML5 |
| `.txt` | `TEXT`, `ASC8`, `ASCU`, `ASCW`, `ASCM` | yes | yes, without looks |
| `.pdf` | `PDF` | no | yes |
| `.doc` | `DOC8`, `DOC6` | no: error 1110 | no |
| `.4w7`, `.4wt` of 4D Write 2004 | | no: error 1101 | no |

`WR OPEN DOCUMENT` looks at the content, not the extension. `WR SAVE DOCUMENT` takes the type, then the extension, then `wr default save format`, which is DOCX unless you change it.

The type `4WR7` writes the new native format. The original 4D Write cannot open it.

Keep your own documents in the native format, and use the others to exchange them.

## What a file can lose

Opening or saving another format can lose something. `WR Get import report` tells what the last opened file lost:

```json
{"source": "DOCX",
 "stripped": [{"kind": "chart", "count": 1}],
 "preserved": [], "degraded": [], "unresolvedFields": [], "warnings": [],
 "substitutedFonts": [{"requested": "Aptos", "used": "Helvetica"}],
 "convertedResources": []}
```

`stripped` was left out, `preserved` is kept but not shown, `degraded` looks different.

| Format | Not kept |
|:--|:--|
| DOCX | Charts, SmartArt, embedded objects and macros are left out. Text boxes and equations become text, endnotes become footnotes. WebP and PDF pictures become PNG. The place of footers is approximate |
| RTF | References become text. The title and description of a table are lost. SVG becomes PNG |
| HTML | Tab stops, line grid and page number format are lost. Page pictures go into the text. References become text. Tables nested more than 8 deep become text |
| Text | Everything but the text |

The files were read back by this plug-in and its tests. They were **not** opened in Word or LibreOffice yet: try your own documents before you rely on it.

## Trust

A document can hold 4D expressions and links to methods, so opening one can run code. `wr trust` decides:

| `wr trust` | |
|--:|:--|
| 0 | Never run them |
| 1 | Always run them |
| 2 | Default. Run them in documents made here, loaded from a field or opened by code. Ask first for a file that the user opens |

Fields are always computed: they read only what the application shows anyway. DOCX, RTF and HTML files from other programs never get live expressions.

For files that come from others, say no before you open them (`$file` is a `4D.File`):

<!-- BEGIN sample sample_untrusted -->
```4d
var $area : Integer
var $path; $type : Text
var $report : Object
$area:=WR New offscreen area
WR SET AREA PROPERTY($area; wr trust; 0)  // expressions and method links never run
$path:=$file.platformPath
$type:=""
WR OPEN DOCUMENT($area; $path; $type)
If (WR Error number($area)=0)
	$report:=WR Get import report($area)  // what the file held and the document does not
End if
WR DELETE OFFSCREEN AREA($area)
```
<!-- END sample -->

Pictures on the internet are not loaded unless `wr fetch external resources` is 1.

## Print

`WR PRINT` prints without a dialog. The command `wr cmd print` shows one. Options belong to the area:

| `WR SET PRINT OPTION` | |
|:--|:--|
| `wr paper option` | Height and width in points, or 0, 0 and the name of the paper |
| `wr orientation option` | 1 portrait, 2 landscape |
| `wr scale option` | 10 to 1000 percent |
| `wr number of copies option` | Copies |
| `wr paper source option` | The tray, on Windows only |
| `wr pages from option`, `wr pages to option` | First and last page. -1 is the end |
| `wr color option` | 1 black and white, 2 color |
| `wr destination option` | 1 printer, 2 file, 3 PDF file. The path is the third value |
| `wr double sided option` | 1 on, 0 off. Second value: 0 binds on the left, 1 at the top |
| `wr spooler document name option` | Name of the print job, the third value |

A PDF without a dialog:

<!-- BEGIN sample sample_pdf -->
```4d
var $area : Integer
$area:=WR New offscreen area
WR INSERT TEXT($area; "A page for the archive")
WR SET PRINT OPTION($area; wr orientation option; 2)  // landscape
WR SET PRINT OPTION($area; wr destination option; 3; 0; $path)  // a PDF file
WR PRINT($area; 0; 1)
WR DELETE OFFSCREEN AREA($area)
```
<!-- END sample -->

Or save it: `WR SAVE DOCUMENT` with the type `PDF`, or `$doc.save()` with a `.pdf` file.

Printing was tested to PDF, not on paper.

## Print a form

The area is drawn at the size that it has in the form.

**`Print form` does not let it grow.** The area tells 4D the height that its text needs, but 4D 21 prints it at its size in the form, and cuts what does not fit. Make the object high enough, or use `WR PRINT`. Whether the area grows with `PRINT RECORD` and `PRINT SELECTION` was not tried. `wr fixed print size` with 1 stops the area from asking for more height.

- Headers, footers and page breaks are not printed there. Use `WR PRINT` for the document as it is.
- A picture on a page keeps its distance from the text that its page starts with. One that is on every page is printed once, at the top.
- Vertical text has columns as high as the area. Columns that do not fit in the width go on in another block below, which is seen only when 4D lets the area grow.
- On Windows, a plug-in area can come out blank. Call `SET PRINT OPTION(Legacy printing layer option; 1)` before printing. This advice comes from 4D; it was not tried with this plug-in.
