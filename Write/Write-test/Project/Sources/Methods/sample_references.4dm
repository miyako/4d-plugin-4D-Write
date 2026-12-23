//%attributes = {"invisible":true}
var $area : Integer
var $check : Object
$area:=WR New offscreen area
WR INSERT TEXT($area; "Printed on ")
WR INSERT DATE AND TIME($area; Internal date short; 0)
WR INSERT TEXT($area; ", page ")
WR INSERT PAGE NUMBER($area; 0; 0)
WR INSERT TEXT($area; " of ")
WR INSERT PAGE NUMBER($area; 0; 1)
$check:=WR Validate references($area)
If ($check.ok)
	WR EXECUTE COMMAND($area; wr cmd compute references)
	WR EXECUTE COMMAND($area; wr cmd freeze all references)  // the date becomes text; page numbers stay live
End if 
check($check.ok; JSON Stringify($check))  // manual:hide
check(WR Error number($area)=0; WR Error text(WR Error number($area)))  // manual:hide
check(WR Get text($area; 0; 1000)="Printed on @, page @ of @"; WR Get text($area; 0; 1000))  // manual:hide
WR DELETE OFFSCREEN AREA($area)
