//%attributes = {"invisible":true}
var $file : 4D.File  // manual:hide
$file:=Folder(Temporary folder; fk platform path).file(Generate UUID+".docx")  // manual:hide
var $doc : cs.Write.Document
$doc:=cs.Write.Document.new()
$doc.addStyle("Title"; {font: "Georgia"; size: 20; bold: True; color: "#1F6FB4"; after: 12; level: 1})
$doc.paragraph("Offer").style("Title")
$doc.paragraph("Dear Ms Tanaka,").space(0; 6)
$doc.paragraph("Thank you for your request. The price is ").run("1,200.00").bold()
$doc.footer("Page {page}")
$doc.save($file)
check($file.exists; "written")  // manual:hide
check(Position("1,200.00"; $doc.text)>0; $doc.text)  // manual:hide
$file.delete()  // manual:hide
$doc.close()
