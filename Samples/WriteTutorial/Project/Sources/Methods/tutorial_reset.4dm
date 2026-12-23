//%attributes = {}
// The area as it is when a form opens: lessons 7 and 8 change it.
#DECLARE($doc : cs.Write.Document)
var $p : Integer
WR LOCK DOCUMENT($doc.ref; 0)
WR LOCK COMMAND($doc.ref; wr cmd open; 0)
WR LOCK COMMAND($doc.ref; wr cmd new; 0)
WR ON COMMAND($doc.ref; "")
WR ON EVENT($doc.ref; -1; "")
WR SET AREA PROPERTY($doc.ref; wr trust; 2)
$doc.clear()
For each ($p; [wr view menubar; wr view rulers; wr view standard palette; wr view format palette; wr view statusbar])
	WR SET DOC PROPERTY($doc.ref; $p; 1)
End for each 
