//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Outline levels make headings. The table of contents collects them, with page numbers.
var $title : Text
$doc.clear()
$doc.section.paper(420; 595).margins(50)
$doc.addStyle("Heading"; {size: 16; bold: True; before: 10; after: 4; level: 1})
$doc.paragraph("Contents").size(20).space(0; 8)
$doc.paragraph("")
WR INSERT TOC($doc.ref)
WR SET DOC PROPERTY($doc.ref; wr unit; 2)  // points
WR ADD TAB($doc.ref; 320; wr right tab; ".")
For each ($title; ["Arrival"; "The reading room"; "Leaving"])
	$doc.pageBreak()
	$doc.paragraph($title).style("Heading")
	$doc.paragraph(tutorial_words(2)).footnote("Opening hours differ in winter.")
End for each 
$doc.compute()
return String($doc.pages)+" pages, "+String(WR Count($doc.ref; wr nb footnotes))+" footnotes"
