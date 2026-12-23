//%attributes = {"invisible":true}
// The examples of the manual and the migration guide. tools/gen_manual.py shows them.
var $blob : Blob
var $old; $new; $type : Text
var $a; $error : Integer
sample_classes
sample_commands
sample_styles
sample_table
sample_vertical
sample_merge
sample_references
sample_events
sample_pdf
sample_untrusted
$old:=Temporary folder+Generate UUID+".4ww"
$new:=Temporary folder+Generate UUID+".rtf"
$a:=WR New offscreen area
WR INSERT TEXT($a; "Kept")
$type:="4WWD"
WR SAVE DOCUMENT($a; $old; $type)
WR DELETE OFFSCREEN AREA($a)
$error:=write_export($old; $new)
check($error=0; "export "+WR Error text($error))
$error:=write_import_field($new; ->$blob)
check($error=0; "import "+WR Error text($error))
check(BLOB size($blob)>0; "document in the field")
DELETE DOCUMENT($new)
$error:=write_export_field(->$blob; $new)
check($error=0; "export of a field "+WR Error text($error))
check(Test path name($new)=Is a document; "written "+$new)
DELETE DOCUMENT($old)
DELETE DOCUMENT($new)
