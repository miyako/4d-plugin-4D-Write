//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $title : Text
var $i : Integer
$doc.clear()
$doc.section.paper(595; 842).margins(56)
$doc.paragraph("The Harbor Gazette").font("Georgia"; 28).align("center").space(0; 12)
$doc.newSection("continuous").columns(2; 18).set(wr section column separator; 1)
$doc.paragraph("Low tide").bold().size(14)
$doc.paragraph(tutorial_words(1)).align("justify").space(0; 8)
For each ($title; ["New books"; "On paper"; "In the kitchen"])
	$i+=1
	$doc.paragraph($title).bold().size(14)
	$doc.paragraph(tutorial_words($i+1)+" "+tutorial_words($i+2)).align("justify").space(0; 8)
End for each 
$doc.columnBreak()
$doc.paragraph("The next evening").bold().size(14)
$doc.paragraph(tutorial_words(5)+" "+tutorial_words(6)).align("justify")
return String(WR Count($doc.ref; wr nb sections))+" sections"
