//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// A right tab with dots before it. Positions are in the unit of the document, here points.
var $row : Collection
$doc.clear()
WR SET DOC PROPERTY($doc.ref; wr unit; 2)
$doc.paragraph("Menu").font("Georgia"; 18).space(0; 8)
For each ($row; [["Soup of the day"; "4.80"]; ["Fish pie"; "12.50"]; ["Apple tart"; "5.20"]])
	$doc.paragraph($row[0]+Char(Tab)+$row[1])
	WR ADD TAB($doc.ref; 300; wr right tab; ".")
End for each 
return "Tabs line up on the right"
