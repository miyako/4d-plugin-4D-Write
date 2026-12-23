# Working with data

## Record fields

An area on an input form can load and save with the record. Name a field after the area with an underscore at the end:

| Area | Field |
|:--|:--|
| `letter` | `letter_` |

The field is a BLOB or a picture, in the table of the form. A picture field shows the first page elsewhere in your application.

- The document loads when the record loads, and is saved when the record is saved.
- An area without such a field does not save itself. When its form closes, it can ask about unsaved changes (`wr confirm dialog`).
- `wr autosave interval` writes the document to the field in memory every so many seconds. Accepting the record stores it.
- A field with a document of the original 4D Write opens **empty and read-only**, with error 1101. The field is left as it is. See [Old documents](../migration/README.md#old-documents).

To load and save in code, use a BLOB:

```4d
[Letters]body:=WR Area to blob($area; 1)
WR BLOB TO AREA($area; [Letters]body)
```

## Templates

A new record of the area `letter` starts with the template `letter_.4wwt`, when that file is beside the structure file. Make one with File > Save as template, or:

```4d
$type:="4WWT"
WR SAVE DOCUMENT(letter; $path; $type)
```

With `wr save template on server`, File > Save as template keeps the document as the template of its area, without asking for a file. With `wr load template on server`, new records look for it there:

```4d
WR SET AREA PROPERTY(0; wr save template on server; 1)
WR SET AREA PROPERTY(0; wr load template on server; 1)
```

A client of 4D Server then uses the template on the server. In single user it is the file beside the structure file. `WR SAVE DOCUMENT` with a bare name such as `letter_` and the type `4WWT` does the same.

The way to a real 4D Server was not tried yet.

## References

A reference is a place in the text that shows a value.

| Kind | Command | Changes |
|:--|:--|:--|
| Field | `WR INSERT FIELD` | When references are computed |
| 4D expression | `WR INSERT EXPRESSION` | When references are computed |
| Date and time | `WR INSERT DATE AND TIME` | When references are computed |
| Page number | `WR INSERT PAGE NUMBER` | Always up to date |

<!-- BEGIN sample sample_references -->
```4d
var $area : Integer
var $check : Object
$area:=WR New offscreen area
WR INSERT TEXT($area; "Printed on ")
WR INSERT DATE AND TIME($area; Internal date short; 0)
WR INSERT TEXT($area; ", page ")
WR INSERT PAGE NUMBER($area; 0; 0)
WR INSERT TEXT($area; " of ")
WR INSERT PAGE NUMBER($area; 0; 1)
$check:=WR Validate references($area)
If ($check.ok)
	WR EXECUTE COMMAND($area; wr cmd compute references)
	WR EXECUTE COMMAND($area; wr cmd freeze all references)  // the date becomes text; page numbers stay live
End if
WR DELETE OFFSCREEN AREA($area)
```
<!-- END sample -->

References are computed when a document opens, when your code asks with `wr cmd compute references`, and for each record of a merge. Printing and saving do **not** compute them again: they show the last values.

- Fields take the current record of the current process. Without one they are blank.
- `wr view references` shows the names in place of the values.
- An expression must exist where it runs: a project method, a process variable, a field. Local variables cannot be used.
- Expressions run only in a document that is trusted. See [Trust](06-files-and-printing.md#trust).

`WR Validate references` checks all of them before a long merge.

## Print merge

`WR PRINT MERGE` prints the document once for each record of the current selection:

```4d
QUERY([People]; [People]city="Tokyo")
WR INSERT TEXT($area; "Dear ")
WR INSERT FIELD($area; Table(->[People]); Field(->[People]firstname))
WR PRINT MERGE($area; Table(->[People]); 0)  // 1 shows the print dialog
```

All records make one print job. The selection and the current record stay as they were. The method for `wr on printing` can leave out a record.

Merging does not work in a preemptive process.

## Merge without records

WriteKit merges a document with a collection of objects. Each object gives one document or one file:

<!-- BEGIN sample sample_merge -->
```4d
var $doc : cs.Write.Document
var $people : Collection
$people:=[{id: "a1"; customer: {name: "Ada"}; total: 1234.5}; {id: "b2"; customer: {name: "Bob"}; total: 7}]
$doc:=cs.Write.Document.new()
$doc.paragraph("Dear ").expression("customer.name").text(",")
$doc.paragraph("You owe ").expression("total"; "###,##0.00").text(".")
$doc.merge($people; {folder: $folder; name: "id"; extension: ".pdf"})  // a1.pdf and b2.pdf
$doc.close()
```
<!-- END sample -->

An expression takes the attribute with its name; a path such as `customer.name` works. A field `[People]firstname` takes the attribute `firstname`.

## Dates and numbers

`numFormat` is a 4D format such as `###,##0.00`. Dates take a number from 1 to 7, times from 1 to 5: see `WR INSERT FIELD` in the [reference](reference/database-objects.md#wr-insert-field).
