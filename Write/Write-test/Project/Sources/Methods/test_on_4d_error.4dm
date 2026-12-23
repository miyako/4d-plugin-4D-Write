//%attributes = {"invisible":true,"preemptive":"capable"}
// Any 4D error ends the run with its place.
var $e : Object
var $s : Text
For each ($e; Last errors)
	$s+=String($e.errCode)+" "+$e.message+"; "
End for each 
LOG EVENT(Into system standard outputs; "FAIL "+ERROR METHOD+" line "+String(ERROR LINE)+": "+$s+"\n"; Error message)
If (Application info.headless)
	QUIT 4D
End if 
ABORT
