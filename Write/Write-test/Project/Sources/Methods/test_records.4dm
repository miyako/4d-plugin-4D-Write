//%attributes = {"invisible":true}
// Fields in a document, and one document for each record of the selection.
var $a; $i : Integer
var $text; $path : Text
For ($i; 1; 3)
	CREATE RECORD([Companies])
	[Companies]name:=["Acme"; "Bolt"; "Core"][$i-1]
	[Companies]city:=["Tokyo"; "Osaka"; "Paris"][$i-1]
	SAVE RECORD([Companies])
End for 
For ($i; 1; 3)
	CREATE RECORD([People])
	[People]firstname:=["花子"; "Bob"; "Chloé"][$i-1]
	[People]salary:=1000.5*$i
	[People]born:=!2000-01-01!+$i
	[People]company_id:=$i
	SAVE RECORD([People])
End for 
ALL RECORDS([People])
ORDER BY([People]; [People]ID; >)
FIRST RECORD([People])
$a:=WR New offscreen area
WR INSERT TEXT($a; "Dear ")
WR INSERT FIELD($a; Table(->[People]); Field(->[People]firstname))
check(WR Error number($a)=0; "field "+WR Error text(WR Error number($a)))
WR INSERT TEXT($a; ", ")
WR INSERT FIELD($a; Table(->[People]); Field(->[People]salary); "###,##0.00")
WR INSERT TEXT($a; ", ")
WR INSERT FIELD($a; Table(->[Companies]); Field(->[Companies]name))
WR SET PRINT OPTION($a; 9; 3; 0; Temporary folder+"write merge.pdf")
WR PRINT MERGE($a; Table(->[People]); 0)
check(WR Error number($a)=0; "merge "+WR Error text(WR Error number($a)))
$path:=Temporary folder+"write merge.pdf"
check(Test path name($path)=Is a document; "merged PDF")
DELETE DOCUMENT($path)
check(Selected record number([People])=1; "the selection stays where it was: "+String(Selected record number([People])))
WR EXECUTE COMMAND($a; 803)
WR EXECUTE COMMAND($a; 9010)
$text:=WR Get text($a; 0; 1000)
check($text=("Dear 花子, "+String(1000.5; "###,##0.00")+", Acme"); $text)
WR DELETE OFFSCREEN AREA($a)
