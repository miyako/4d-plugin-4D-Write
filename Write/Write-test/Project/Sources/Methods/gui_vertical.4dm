//%attributes = {"invisible":true}
// Vertical text in a form: the caret, Shift and the arrows, a click into a column, and typing there.
var writeArea; second : Integer
var writeEvents : Collection
var $form : Object
var $window : Integer
writeEvents:=New collection
$form:=New object("step"; 0; "note"; ""; "mode"; "vertical")
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
gui_result("gui_vertical"; $form)
