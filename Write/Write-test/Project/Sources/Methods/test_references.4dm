//%attributes = {"invisible":true}
// Expressions run in 4D; trust; page numbers and links.
var $a; $t1; $t2; $kind : Integer
var $name; $text : Text
var $o : Object
var writeValue : Text
writeValue:="from a variable"
$a:=WR New offscreen area
WR INSERT EXPRESSION($a; "1+2")
check(WR Error number($a)=0; "expression")
WR INSERT TEXT($a; "|")
WR INSERT EXPRESSION($a; "writeValue")
WR INSERT TEXT($a; "|")
WR INSERT EXPRESSION($a; "write_value(4)")
WR EXECUTE COMMAND($a; 803)
check(WR Error number($a)=0; "compute "+WR Error text(WR Error number($a)))
WR SET SELECTION($a; 0; 1)
WR GET REFERENCE($a; $t1; $t2; $name; $kind)
check($name="1+2"; "reference "+$name)
WR EXECUTE COMMAND($a; 9010)  // values become text
$text:=WR Get text($a; 0; 1000)
check($text="3|from a variable|Value 4"; $text)
WR SET SELECTION($a; 0; 32000)
WR DELETE SELECTION($a)
WR INSERT EXPRESSION($a; "nothing_like_this(1)")
$o:=WR Validate references($a)
check($o#Null; "validate")
WR SET AREA PROPERTY($a; 104; 0)
WR EXECUTE COMMAND($a; 803)
check(WR Error number($a)#0; "not trusted")
WR DELETE OFFSCREEN AREA($a)
