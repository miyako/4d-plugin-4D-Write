//%attributes = {"invisible":true}
// The pointer rests on a toolbar button: a picture of the form shows the tooltip. Then it leaves the area.
var writeArea; second : Integer
var $form : Object
var $window : Integer
$form:=New object("step"; 0; "mode"; "tooltip")
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
gui_result("gui_tooltip"; $form)
