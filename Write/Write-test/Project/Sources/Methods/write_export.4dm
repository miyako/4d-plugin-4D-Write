//%attributes = {"invisible":true}
// write_export (path of the old document; path of the new file)   For the old 4D: uses only what 4D 2004 has.
#DECLARE($from : Text; $to : Text)->$error : Integer  // manual:hide
var $area : Integer  // manual:hide
var $type : Text  // manual:hide
// 2004: C_TEXT($1; $2; $from; $to; $type)
// 2004: C_LONGINT($0; $area; $error)
// 2004: $from:=$1
// 2004: $to:=$2
$area:=WR New offscreen area
$type:=""
WR OPEN DOCUMENT($area; $from; $type)
$error:=WR Error number($area)
If ($error=0)
	$type:="RTF "
	WR SAVE DOCUMENT($area; $to; $type)
	$error:=WR Error number($area)
End if 
WR DELETE OFFSCREEN AREA($area)
// 2004: $0:=$error
