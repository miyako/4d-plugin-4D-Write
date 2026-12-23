//%attributes = {"invisible":true}
// The full page: a modal window on the same document.
var writeArea; second : Integer
var $form : Object
var $window : Integer
$form:=New object("step"; 0; "mode"; "full")
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
gui_result("gui_full"; $form)
