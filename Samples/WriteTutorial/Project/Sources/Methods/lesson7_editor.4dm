//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $p : Integer
lesson2_styles($doc)
For each ($p; [wr view menubar; wr view rulers; wr view standard palette; wr view format palette; wr view style palette; wr view borders palette; wr view statusbar; wr view frames])
	WR SET DOC PROPERTY($doc.ref; $p; 1)
End for each 
WR SET DOC PROPERTY($doc.ref; wr view mode; 1)
return "Menus, tools, rulers: people can do everything that code can."
