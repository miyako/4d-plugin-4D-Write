//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Close what you create, and turn drawing off for long changes in a form.
var $small : cs.Write.Document
var $i; $start; $last : Integer
$start:=Milliseconds
WR UPDATE MODE($doc.ref; 0)
$doc.clear()
For ($i; 1; 300)
	$doc.paragraph("Line "+String($i))
End for 
WR UPDATE MODE($doc.ref; 1)
$last:=Milliseconds
For ($i; 1; 50)
	$small:=cs.Write.Document.new()
	$small.paragraph("Ticket "+String($i))
	$small.close()
End for 
return "300 paragraphs in "+String($last-$start)+" ms, 50 documents in "+String(Milliseconds-$last)+" ms"
