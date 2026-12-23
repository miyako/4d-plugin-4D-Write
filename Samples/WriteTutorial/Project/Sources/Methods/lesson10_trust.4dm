//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// A document can hold expressions, so it is code. Forbid them in files from others.
var $file : 4D.File
var $error : Integer
$file:=tutorial_output().file("expression.4ww")
$doc.clear()
$doc.paragraph("Shelf 1 holds: ").expression("tutorial_words(1)")
$doc.save($file)
$doc.open($file; {trust: False})
WR EXECUTE COMMAND($doc.ref; wr cmd compute references)
$error:=WR Error number($doc.ref)
$doc.open($file; {trust: True}).compute()
return "Forbidden: error "+String($error)+", "+WR Error text($error)+" Then allowed."
