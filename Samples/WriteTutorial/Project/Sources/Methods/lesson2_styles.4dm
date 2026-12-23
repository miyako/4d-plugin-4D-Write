//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Change a style sheet once, and every paragraph that has it follows.
var $area; $number : Integer
$doc.clear()
$doc.addStyle("Heading"; {font: "Georgia"; size: 18; bold: True; color: "#0F766E"; before: 12; after: 4; level: 1})
$doc.addStyle("Body"; {size: 11; align: "justify"; after: 6})
$doc.paragraph("Opening hours").style("Heading")
$doc.paragraph("We are open from Tuesday to Sunday, from ten to six.").style("Body")
$doc.paragraph("Membership").style("Heading")
$doc.paragraph("Membership is free for people who live in the town.").style("Body")
$area:=$doc.ref
$doc.addStyle("Heading"; {color: "#7C3AED"})
For ($number; 1; WR Count($area; wr nb stylesheets))
	WR UPDATE STYLESHEET($area; $number)  // now the paragraphs change
End for 
WR SET SELECTION($area; 0; 1)
return String(WR Get text property($area; wr text color; $number)=0x007C3AED ? "Both headings are violet" : "The headings did not change")
