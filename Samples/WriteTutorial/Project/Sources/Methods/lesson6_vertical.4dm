//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The whole section is vertical. The number stands upright in its line.
var $p : cs.Write.Paragraph
$doc.clear()
$doc.section.paper(420; 595).margins(60).writingMode("vertical-rl")
$doc.paragraph("ご案内").font("Hiragino Mincho ProN"; 22).space(0; 16)
$p:=$doc.paragraph("読書会を").font("Hiragino Mincho ProN"; 14)
$p.run("12").set(wr tate chu yoko; 1)
$p.text("月")
$p.run("15").set(wr tate chu yoko; 1)
$p.text("日に開きます。「海」の本を一冊お持ちください。")
$doc.paragraph("港の図書館").font("Hiragino Mincho ProN"; 14).align("right").space(20; 0)
return $doc.section.get(wr section writing mode)=1 ? "Vertical, from right to left" : "Horizontal"
