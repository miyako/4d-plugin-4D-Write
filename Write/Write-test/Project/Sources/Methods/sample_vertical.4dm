//%attributes = {"invisible":true}
var $doc : cs.Write.Document
$doc:=cs.Write.Document.new()
$doc.section.paper(419.5; 595.3).margins(48).writingMode("vertical-rl")
$doc.paragraph("吾輩は猫である。名前はまだ無い。")
$doc.paragraph("東京").ruby("とうきょう")
check($doc.section.get(wr section writing mode)=1; "vertical")  // manual:hide
$doc.close()
