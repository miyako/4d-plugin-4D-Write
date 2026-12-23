//%attributes = {"invisible":true}
var $path : Text  // manual:hide
$path:=Temporary folder+Generate UUID+".docx"  // manual:hide
var $area; $first; $last : Integer
var $type : Text
$area:=WR New offscreen area
WR INSERT TEXT($area; "Offer"+Char(Carriage return))
WR INSERT TEXT($area; "Dear Ms Tanaka,"+Char(Carriage return))
WR INSERT TEXT($area; "The price is 1,200.00")
WR SET SELECTION($area; 0; 5)  // the characters 1 to 5: Offer
WR SET FONT($area; "Georgia")
WR SET TEXT PROPERTY($area; wr font size; 20)
WR SET TEXT PROPERTY($area; wr bold; 1)
If (WR Find($area; "1,200.00"; 0; 0; 0)=1)  // selects what it finds
	WR SET TEXT PROPERTY($area; wr text color; 0x00C00000)
	WR GET SELECTION($area; $first; $last)
End if 
$type:="DOCX"
WR SAVE DOCUMENT($area; $path; $type)
check(WR Error number($area)=0; WR Error text(WR Error number($area)))  // manual:hide
check(($last-$first)=8; "found "+String($first)+" "+String($last))  // manual:hide
DELETE DOCUMENT($path)  // manual:hide
WR DELETE OFFSCREEN AREA($area)
