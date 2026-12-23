//%attributes = {"invisible":true}
// PRINT RECORD: the form method fills the area after 4D asked for its size. Without the text the PDF has about 6 KB.
var printArea : Integer
var $form; $print : Object
var $file : 4D.File
$file:=Folder(fk logs folder).file("gui_print_record.pdf")
$form:=New object
$print:=pdf_destination_set(File($file.path).platformPath)
If (Is Windows)
	SET PRINT OPTION(Legacy printing layer option; 1)
End if 
CREATE RECORD([Letters])
SAVE RECORD([Letters])
FORM SET OUTPUT([Letters]; "print_record")
PRINT RECORD([Letters]; >)
$form.size:=pdf_wait(File($file.path).platformPath)
pdf_destination_restore($print)
$form.exists:=$file.exists
gui_result("gui_print_record"; $form)
