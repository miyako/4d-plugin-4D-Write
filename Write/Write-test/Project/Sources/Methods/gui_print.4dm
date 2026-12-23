//%attributes = {"invisible":true}
// The area on a printed form, to PDF files.
var printArea : Integer
var $form; $print : Object
var $file : 4D.File
$file:=Folder(fk logs folder).file("gui_print.pdf")
$form:=New object("step"; 0)
$print:=pdf_destination_set(File($file.path).platformPath)
// Windows: 4D's default printing layer never asks plug-in areas to print; the older one does.
If (Is Windows)
	SET PRINT OPTION(Legacy printing layer option; 1)
End if 
OPEN PRINTING JOB
$form.height:=Print form("print_form"; $form)
CLOSE PRINTING JOB
$form.size:=pdf_wait(File($file.path).platformPath)
pdf_destination_restore($print)
$form.exists:=$file.exists
gui_result("gui_print"; $form)
