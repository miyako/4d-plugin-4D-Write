//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Each call adds a paragraph at the end and returns it, so that you can go on with it.
$doc.clear()
$doc.paragraph("Harbor Books").font("Georgia"; 22).bold().color("#1F6FB4")
$doc.paragraph("Reading group, first evening").italic().space(0; 12)
$doc.paragraph("We meet on Thursday at ").run("7:30 pm").bold()
$doc.paragraph("Bring a book that you want to talk about. Tea and biscuits are on us.")
return String(WR Count($doc.ref; wr nb words))+" words in "+String(WR Count($doc.ref; wr nb paragraphs))+" paragraphs"
