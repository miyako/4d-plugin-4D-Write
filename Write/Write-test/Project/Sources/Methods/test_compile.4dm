//%attributes = {"invisible":true}
// Compiles the project; then run test_all with --compiled.
var $status; $e : Object
$status:=Compile project
For each ($e; $status.errors)
	If (Bool($e.isError))
		LOG EVENT(Into system standard outputs; "FAIL "+JSON Stringify($e)+"\n")
	End if 
End for each 
LOG EVENT(Into system standard outputs; ($status.success ? "PASS\n" : "FAIL\n"))
