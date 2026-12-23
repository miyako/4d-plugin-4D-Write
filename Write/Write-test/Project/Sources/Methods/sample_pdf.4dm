//%attributes = {"invisible":true}
var $path : Text  // manual:hide
$path:=Temporary folder+Generate UUID+".pdf"  // manual:hide
var $area : Integer
$area:=WR New offscreen area
WR INSERT TEXT($area; "A page for the archive")
WR SET PRINT OPTION($area; wr orientation option; 2)  // landscape
WR SET PRINT OPTION($area; wr destination option; 3; 0; $path)  // a PDF file
WR PRINT($area; 0; 1)
check(WR Error number($area)=0; WR Error text(WR Error number($area)))  // manual:hide
check(Test path name($path)=Is a document; "PDF")  // manual:hide
DELETE DOCUMENT($path)  // manual:hide
WR DELETE OFFSCREEN AREA($area)
