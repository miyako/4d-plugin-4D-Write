//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $i : Integer
$doc.clear()
$doc.section.paper(420; 595).margins(60)  // A5, in points
$doc.header("Harbor Library").footer("Page {page}")
For ($i; 1; 10)
	$doc.paragraph("Shelf "+String($i)).bold().size(14).space(10; 4).set(wr keep with next; 1)
	$doc.paragraph(tutorial_words($i)).align("justify")
End for 
return String($doc.pages)+" pages"
