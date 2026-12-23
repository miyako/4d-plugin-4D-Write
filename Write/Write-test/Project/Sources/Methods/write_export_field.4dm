//%attributes = {"invisible":true}
// write_export_field (pointer to the BLOB field; path of the new file)   For the old 4D: uses only what 4D 2004 has.
#DECLARE($field : Pointer; $to : Text)->$error : Integer  // manual:hide
var $area : Integer  // manual:hide
var $type : Text  // manual:hide
// 2004: C_POINTER($1; $field)
// 2004: C_TEXT($2; $to; $type)
// 2004: C_LONGINT($0; $area; $error)
// 2004: $field:=$1
// 2004: $to:=$2
$error:=0
If (BLOB size($field->)>0)
	$area:=WR New offscreen area
	WR BLOB TO AREA($area; $field->)
	$error:=WR Error number($area)
	If ($error=0)
		$type:="RTF "
		WR SAVE DOCUMENT($area; $to; $type)
		$error:=WR Error number($area)
	End if 
	WR DELETE OFFSCREEN AREA($area)
End if 
// 2004: $0:=$error
