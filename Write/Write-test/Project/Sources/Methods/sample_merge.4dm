//%attributes = {"invisible":true}
var $folder : 4D.Folder  // manual:hide
$folder:=Folder(Temporary folder; fk platform path).folder(Generate UUID)  // manual:hide
$folder.create()  // manual:hide
var $doc : cs.Write.Document
var $people : Collection
$people:=[{id: "a1"; customer: {name: "Ada"}; total: 1234.5}; {id: "b2"; customer: {name: "Bob"}; total: 7}]
$doc:=cs.Write.Document.new()
$doc.paragraph("Dear ").expression("customer.name").text(",")
$doc.paragraph("You owe ").expression("total"; "###,##0.00").text(".")
$doc.merge($people; {folder: $folder; name: "id"; extension: ".pdf"})  // a1.pdf and b2.pdf
$doc.close()
check($folder.file("a1.pdf").exists & $folder.file("b2.pdf").exists; "two files")  // manual:hide
$folder.delete(Delete with contents)  // manual:hide
