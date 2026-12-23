//%attributes = {"invisible":true}
// Japanese typed with the input method of the system, before and after a switch to vertical text (WR_IME_TEST=system). macOS only.
var writeArea; second : Integer
var writeEvents : Collection
var $form : Object
var $window : Integer
writeEvents:=New collection
$form:=New object("step"; 0; "note"; ""; "mode"; "system"; "ime"; True)
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
gui_result("gui_ime_system"; $form)
