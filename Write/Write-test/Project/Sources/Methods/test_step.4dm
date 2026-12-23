//%attributes = {"invisible":true}
#DECLARE($method : Text)
var $start : Integer
$start:=Milliseconds
EXECUTE METHOD($method)
LOG EVENT(Into system standard outputs; "ok "+$method+" "+String(Milliseconds-$start)+" ms\n"; Information message)
