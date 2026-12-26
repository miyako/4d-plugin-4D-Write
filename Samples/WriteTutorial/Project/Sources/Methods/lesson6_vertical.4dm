//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The whole section is vertical. Short numbers stand upright in their line by themselves.
$doc.clear()
$doc.section.paper(420; 595).margins(60).writingMode("vertical-rl")
$doc.paragraph("ご案内").font(tutorial_mincho; 22).space(0; 16)
$doc.paragraph("読書会を12月15日に開きます。「海」の本を一冊お持ちください。").font(tutorial_mincho; 14)
$doc.paragraph("港の図書館").font(tutorial_mincho; 14).align("right").space(20; 0)
return $doc.section.get(wr section writing mode)=1 ? "Vertical, from right to left" : "Horizontal"
