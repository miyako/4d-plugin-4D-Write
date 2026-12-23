//%attributes = {}
// The code of a method, without its attributes line, to show beside the document.
#DECLARE($method : Text) : Text
var $code : Text
var $lines : Collection
METHOD GET CODE($method; $code)
$code:=Replace string(Replace string($code; Char(Carriage return)+Char(Line feed); Char(Line feed)); Char(Carriage return); Char(Line feed))
$lines:=Split string($code; Char(Line feed))
If ($lines.length>0) && ($lines[0]="//%attributes@")
	$lines.remove(0)
End if 
return $lines.join(Char(Line feed))
