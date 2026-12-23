//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// No records here: the names in the document are attributes of the objects. Works in any process.
var $letters : Collection
var $letter : cs.Write.Document
var $folder : 4D.Folder
$doc.clear()
$doc.paragraph("Dear ").expression("member.name").text(",").space(0; 8)
$doc.paragraph("You borrowed ").expression("books").text(" books. They are due back on ").expression("due"; "yyyy-MM-dd").text(".")
$letters:=$doc.merge([{id: "ada"; member: {name: "Ada"}; books: 3; due: !2027-03-15!}; {id: "ben"; member: {name: "Ben"}; books: 2; due: !2027-03-22!}])
$folder:=tutorial_output().folder("members")
$folder.create()
$doc.merge([{id: "ada"; member: {name: "Ada"}; books: 3; due: !2027-03-15!}]; {folder: $folder; name: "id"; extension: ".docx"})
$doc.fromBlob($letters[1].toBlob())
For each ($letter; $letters)
	$letter.close()
End for each 
return $doc.text
