//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The same with commands: insert text, select it, change it. Positions count from 0.
var $area : Integer
$doc.clear()
$area:=$doc.ref
WR INSERT TEXT($area; "Harbor Books"+Char(Carriage return)+"We meet on Thursday at 7:30 pm.")
WR SET SELECTION($area; 0; 12)
WR SET FONT($area; "Georgia")
WR SET TEXT PROPERTY($area; wr font size; 22)
WR SET TEXT PROPERTY($area; wr bold; 1)
WR SET TEXT PROPERTY($area; wr text color; 0x001F6FB4)
return "The first title: "+WR Get text($area; 0; 12)
