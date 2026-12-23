//%attributes = {"invisible":true}
// Vertical text and a picture on the page, on a printed form.
var printArea : Integer
var $form; $print : Object
var $file : 4D.File
$file:=Folder(fk logs folder).file("gui_print_vertical.pdf")
$form:=New object("step"; 0; "vertical"; True)
$print:=pdf_destination_set(File($file.path).platformPath)
If (Is Windows)
	SET PRINT OPTION(Legacy printing layer option; 1)
End if 
OPEN PRINTING JOB
$form.height:=Print form("print_form"; $form)
CLOSE PRINTING JOB
$form.size:=pdf_wait(File($file.path).platformPath)
pdf_destination_restore($print)
$form.exists:=$file.exists
gui_result("gui_print_vertical"; $form)
