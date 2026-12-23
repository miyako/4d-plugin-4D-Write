//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $p : cs.Write.Paragraph
var $text : Text
var $k : Integer
// Lengths of commands are in the unit of the document, here centimeters. WriteKit takes points.
$text:="The harbor library lends books, maps and sea charts. Members keep them for three weeks. Reserve by telephone, or at the desk near the door."
$doc.clear()
For each ($k; [wr left justified; wr centered; wr full justified])
	$doc.paragraph($text).set(wr justification; $k).space(0; 10)
End for each 
$p:=$doc.paragraph("Note: closed on Mondays.").space(6; 10)  // a frame with a colored background
For each ($k; [wr left border; wr right border; wr top border; wr bottom border])
	$p.set($k; 1)
End for each 
$p.set(wr border back color; 0x00FEF3C7).set(wr border line color; 0x00D97706).set(wr border spacing; 0.2)
For each ($text; ["Novels"; "Maps"; "Sea charts"])
	$doc.paragraph($text).bullet()
End for each 
return String(WR Count($doc.ref; wr nb paragraphs))+" paragraphs"
