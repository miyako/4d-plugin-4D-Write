//%attributes = {"invisible":true}
// A failed check stops the run and says which one.
#DECLARE($ok : Boolean; $what : Text)
If (Not($ok))
	var $error : Integer
	$error:=WR Error number(0)
	LOG EVENT(Into system standard outputs; "FAIL "+Call chain[1].name+" line "+String(Call chain[1].line)+": "+$what+" (error "+String($error)+" "+WR Error text($error)+")\n"; Error message)
	ASSERT(False; $what)
	ABORT
End if 
