//%attributes = {}
// A Japanese book font that this computer has: macOS and Windows come with different ones, and
// WR SET FONT refuses a font that is not installed. Yu Gothic is in every Windows.
#DECLARE() : Text
var $doc : cs.Write.Document
var $name; $found : Text
$doc:=cs.Write.Document.new()
For each ($name; ["Hiragino Mincho ProN"; "Yu Mincho"; "MS Mincho"; "Yu Gothic"]) While ($found="")
	If (Try($doc.paragraph("").font($name; 14))#Null)
		$found:=$name
	End if 
End for each 
$doc.close()
return $found
