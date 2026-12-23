//%attributes = {"invisible":true}
// Area properties 10 and 11: Save as Template keeps it without a dialog, and the next area of that name starts with it.
var writeArea; second : Integer
var $form : Object
var $window; $i : Integer
var $file : 4D.File
$file:=Folder(fk database folder).file("writeArea_.4wwt")
$form:=New object("before"; $file.exists)
If (Not($file.exists))  // never over a file that somebody made
	WR SET AREA PROPERTY(0; wr save template on server; 1)
	WR SET AREA PROPERTY(0; wr load template on server; 1)
	For ($i; 1; 2)
		$form.step:=0
		$form.mode:="template"
		$form.round:=$i
		$window:=Open form window("write_form"; Plain form window; 60; 60)
		DIALOG("write_form"; $form)
		CLOSE WINDOW($window)
		$form["file"+String($i)]:=$file.exists
	End for 
	WR SET AREA PROPERTY(0; wr save template on server; 0)
	WR SET AREA PROPERTY(0; wr load template on server; 0)
	If ($file.exists)
		$file.delete()
	End if 
End if 
gui_result("gui_template"; $form)
