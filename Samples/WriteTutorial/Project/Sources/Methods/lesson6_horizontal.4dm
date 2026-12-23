//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $p : cs.Write.Paragraph
$doc.clear()
$doc.paragraph("港の図書館").font("Hiragino Mincho ProN"; 24).align("center").space(0; 16)
$p:=$doc.paragraph("").font("Hiragino Mincho ProN"; 14)
$p.run("港").ruby("みなと")
$p.text("の").run("図書館").ruby("としょかん")
$p.text("は、").run("火曜日").set(wr emphasis mark; 1)
$p.text("から開いています。")
return $doc.text
