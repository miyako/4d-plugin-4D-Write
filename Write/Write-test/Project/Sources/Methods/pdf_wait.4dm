//%attributes = {"invisible":true}
// Waits (up to about 10 s) until the PDF printed to $pdf exists and its size is stable: on
// Windows the print spooler writes the file after the print job ends. Returns its size, 0 when
// there is no file.
#DECLARE($pdf : Text) : Integer
var $size; $last; $tries : Integer
$last:=-1
For ($tries; 1; 50)
	$size:=(Test path name($pdf)=Is a document) ? Get document size($pdf) : 0
	If (($size>0) & ($size=$last))
		break
	End if
	$last:=$size
	DELAY PROCESS(Current process; 12)
End for
return $size
