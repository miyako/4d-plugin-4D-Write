//%attributes = {"invisible":true}
var $a; $style; $apply; $protected; $i : Integer
var $name; $key : Text
$a:=WR New offscreen area
$style:=WR Create stylesheet($a; "Notice"; 0; "N")
check($style>0; "created "+String(WR Error number($a)))
WR SET STYLESHEET TEXT PROP($a; $style; wr italic; 1; 1)
WR SET STYLESHEET FONT($a; $style; "Georgia")
WR GET STYLESHEET INFO($a; $style; $name; $apply; $protected; $key)
check(($name="Notice") & ($key="N"); $name+" "+$key)
WR INSERT TEXT($a; "Styled")
WR SET SELECTION($a; 0; 32000)
WR APPLY STYLESHEET($a; $style)
check(WR Get text property($a; wr italic; $i)=1; "italic")
check(WR Get font($a; $i)="Georgia"; WR Get font($a; $i))
$i:=WR Count($a; 12)
WR DELETE STYLESHEET($a; $style)
check(WR Count($a; 12)=($i-1); "deleted")
WR DELETE OFFSCREEN AREA($a)
