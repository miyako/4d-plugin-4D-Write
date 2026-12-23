//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Code can read and change what is there, too.
var $area; $found : Integer
lesson1_text($doc)
$area:=$doc.ref
WR SET SELECTION($area; 0; 0)
$found:=WR Find($area; "Thursday"; 1; 0; 1)  // whole word, any case, from the start again
WR INSERT TEXT($area; "Friday")  // the found text is selected: this replaces it
$found:=$found+WR Replace($area; "biscuits"; "cake"; 1; 0; 1; 1)
return Position("Friday at 7:30"; $doc.text)>0 ? "Moved to Friday, with cake: "+String($found) : "Not found"
