//%attributes = {"invisible":true}
// Typing in a form with two areas: focus, a click, Return, undo, a shortcut, events. With WR_IME_TEST=1
// the text comes from real key events and an input method composition instead.
var writeArea; second : Integer
var imeTest : Boolean
var writeEvents : Collection
var $form : Object
var $window : Integer
writeEvents:=New collection
$form:=New object("step"; 0; "note"; ""; "ime"; Bool(imeTest))
$window:=Open form window("write_form"; Plain form window; 60; 60)
DIALOG("write_form"; $form)
CLOSE WINDOW($window)
$form.events:=writeEvents
gui_result(imeTest ? "gui_ime" : "gui_form"; $form)
