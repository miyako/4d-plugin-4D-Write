//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $p : cs.Write.Paragraph
$doc.clear()
$p:=$doc.paragraph("Text can be ").size(14)
$p.run("bold").bold()  // a run has its own look; text() goes on with that of the paragraph
$p.text(", ").run("underlined").underline()
$p.text(" or ").run("struck out").strikethrough()
$p:=$doc.paragraph("It can have a ").size(14)
$p.run("color").color("#C2410C")
$p.text(", ").run("a marker").highlight("#FDE68A")
$p:=$doc.paragraph("Water is H").size(14)
$p.run("2").set(wr superscript or subscript; wr subscript)
$p.text("O. ").run("Small capitals").set(wr capital case; wr small capitals)
$p:=$doc.paragraph("More about it: ").size(14)
$p.run("4d.com").link("https://www.4d.com")
return String(WR Count($doc.ref; wr nb hyperlinks))+" link"
