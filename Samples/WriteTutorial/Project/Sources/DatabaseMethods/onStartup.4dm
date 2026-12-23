// Creates the sample data on first run, then opens the tutorial window (not in tool4d, which
// has no windows: run tutorial_check there).
var $param : Text
var $value : Real
If (Data file#"")  // not when opened without data (--dataless)
	tutorial_seed
End if 
$value:=Get database parameter(User param value; $param)
Case of 
	: (Application info.headless)
	: ($param="tutorial_form_check")  // see tutorial_form_check
		tutorial_form_check
	Else 
		tutorial_open
End case 
