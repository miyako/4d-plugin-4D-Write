//%attributes = {"invisible":true}
// What the close box of cs.Write.Window does with unsaved changes: Cancel, Save and Don't Save.
var writeArea; second : Integer
var $form : Object
var $window : Integer
$form:=New object("step"; 0; "mode"; "window"; "open"; New collection)
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
gui_result("gui_window"; {open: $form.open; saved: String($form.saved)})
