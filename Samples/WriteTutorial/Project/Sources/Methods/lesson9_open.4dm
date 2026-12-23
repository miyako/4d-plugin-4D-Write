//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The report says what a file held and the document could not keep.
var $report : Object
lesson9_save($doc)
$doc.open(tutorial_output().file("library.docx"))
$report:=$doc.report
return "Opened: "+Substring($doc.text; 1; 13)+". Report: "+JSON Stringify($report)
