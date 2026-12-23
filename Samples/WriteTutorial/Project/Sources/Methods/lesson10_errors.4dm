//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $said : Text
$doc.clear()
WR SET FRAME($doc.ref; 99)  // there is no such frame
$said:="Command: "+String(WR Error number($doc.ref))+" "+WR Error text(WR Error number($doc.ref))
Try
	$doc.paragraph("x").style("No such style")
Catch
	$said+=" Class: "+String(Last errors[0].errCode)+" "+Last errors[0].message
End try
$doc.clear()
return $said
