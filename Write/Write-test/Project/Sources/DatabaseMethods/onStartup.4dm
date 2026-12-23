// 4D --project <Write.4DProject> --user-param gui_<name>: runs one test that needs forms, then quits.
var $param : Text
var $value : Real
$value:=Get database parameter(User param value; $param)
If ($param="gui_@")
	ON ERR CALL("test_on_4d_error"; ek global)
	EXECUTE METHOD($param)
	QUIT 4D
End if 
