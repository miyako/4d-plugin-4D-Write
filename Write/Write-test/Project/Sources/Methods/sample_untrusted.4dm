//%attributes = {"invisible":true}
var $file : 4D.File  // manual:hide
$file:=Folder(Temporary folder; fk platform path).file(Generate UUID+".rtf")  // manual:hide
$file.setText("{\\rtf1 Hello}")  // manual:hide
var $area : Integer
var $path; $type : Text
var $report : Object
$area:=WR New offscreen area
WR SET AREA PROPERTY($area; wr trust; 0)  // expressions and method links never run
$path:=$file.platformPath
$type:=""
WR OPEN DOCUMENT($area; $path; $type)
If (WR Error number($area)=0)
	$report:=WR Get import report($area)  // what the file held and the document does not
End if 
check($report#Null; "report "+WR Error text(WR Error number($area)))  // manual:hide
check(WR Get text($area; 0; 5)="Hello"; WR Get text($area; 0; 100))  // manual:hide
$file.delete()  // manual:hide
WR DELETE OFFSCREEN AREA($area)
