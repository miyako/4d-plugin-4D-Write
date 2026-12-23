//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Only the document, and nobody can change it.
var $p : Integer
lesson2_styles($doc)
For each ($p; [wr view menubar; wr view rulers; wr view standard palette; wr view format palette; wr view style palette; wr view borders palette; wr view statusbar])
	WR SET DOC PROPERTY($doc.ref; $p; 0)
End for each 
WR LOCK DOCUMENT($doc.ref; 1)
return "Scroll and copy work, typing does not."
