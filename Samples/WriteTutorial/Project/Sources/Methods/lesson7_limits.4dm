//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Grey out what people should not use here. Your code can still do it.
var $status; $applied : Integer
var $value; $name : Text
lesson2_styles($doc)
WR LOCK COMMAND($doc.ref; wr cmd open; 1)
WR LOCK COMMAND($doc.ref; wr cmd new; 1)
WR GET COMMAND INFO($doc.ref; wr cmd open; $applied; $value; $name; $status)
return $name+" is grey in the File menu"
