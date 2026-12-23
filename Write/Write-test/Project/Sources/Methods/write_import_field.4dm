//%attributes = {"invisible":true}
// write_import_field (path of the RTF file; pointer to the BLOB field)   For 4D 21. Save the record afterwards.
#DECLARE($from : Text; $field : Pointer) : Integer
var $area; $error : Integer
var $type : Text
$area:=WR New offscreen area
WR SET AREA PROPERTY($area; wr trust; 0)
WR OPEN DOCUMENT($area; $from; $type)
$error:=WR Error number($area)
If ($error=0)
	$field->:=WR Area to blob($area; 1)
	$error:=WR Error number($area)
End if 
WR DELETE OFFSCREEN AREA($area)
return $error
