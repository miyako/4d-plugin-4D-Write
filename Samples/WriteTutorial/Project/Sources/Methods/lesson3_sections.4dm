//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Portrait, then landscape for a wide page, in one document.
$doc.clear()
$doc.section.paper(420; 595).margins(50)
$doc.paragraph("A portrait page").size(18)
$doc.paragraph(tutorial_words(1))
$doc.newSection("page").paper(595; 420)
$doc.paragraph("A landscape page").size(18)
$doc.paragraph("Good for wide tables.")
return "Page 2 is "+String($doc.section.get(wr section page width)>$doc.section.get(wr section page height) ? "landscape" : "portrait")
