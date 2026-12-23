//%attributes = {"invisible":true}
// Every format out and in again, with 4D's paths and blobs.
var $a; $b; $same : Integer
var $c; $kind : Collection
var $f : 4D.File
var $blob : Blob
var $path; $type; $text : Text
$a:=WR New offscreen area
WR INSERT TEXT($a; "Report 報告 é")
WR SET SELECTION($a; 0; 32000)
WR SET TEXT PROPERTY($a; wr bold; 1)
For each ($kind; [[".4ww"; "4WWD"]; [".docx"; "DOCX"]; [".htm"; "HTML"]; [".rtf"; "RTF "]; [".txt"; "TEXT"]; [".pdf"; "PDF "]])
	$f:=Folder(Temporary folder; fk platform path).file(Generate UUID+" 文"+$kind[0])
	$path:=$f.platformPath
	$type:=$kind[1]
	WR SAVE DOCUMENT($a; $path; $type)
	check(WR Error number($a)=0; $kind[1]+" "+WR Error text(WR Error number($a)))
	check($f.exists & (OK=1); "written "+$path)
	check($path=$f.platformPath; "the path for 4D's commands "+$path)
	$path:=Is macOS ? $f.path : $path
	WR SAVE DOCUMENT($a; $path; $type)
	check($path=(Is macOS ? $f.path : $f.platformPath); "a POSIX path stays one "+$path)
	If ($kind[0]#".pdf")
		$b:=WR New offscreen area
		$type:=""
		WR OPEN DOCUMENT($b; $path; $type)
		check($path=(Is macOS ? $f.path : $f.platformPath); "opened "+$path)
		check(WR Error number($b)=0; "open "+$kind[1]+" "+WR Error text(WR Error number($b)))
		$text:=WR Get text($b; 0; 100)
		check($text="Report 報告 é@"; $kind[1]+": "+$text)
		If ($kind[0]#".txt")
			WR SET SELECTION($b; 0; 3)
			check(WR Get text property($b; wr bold; $same)=1; "bold in "+$kind[1])
		End if 
		WR DELETE OFFSCREEN AREA($b)
	End if 
	$f.delete()
End for each 
$f:=Folder(Temporary folder; fk platform path).file(Generate UUID+".html")
$path:=Replace string($f.platformPath; ".html"; ".txt")
$type:="HTML"
WR SAVE DOCUMENT($a; $path; $type)  // the extension follows the type
check(Test path name($path)=Is a document; "the changed path is one for 4D's commands "+$path)
check($path="@.htm@"; "changed "+$path)
DELETE DOCUMENT($path)
$blob:=WR Area to blob($a; 1)
$b:=WR New offscreen area
WR BLOB TO AREA($b; $blob)
check(WR Get text($b; 0; 100)=WR Get text($a; 0; 100); "blob")
var $picture : Picture
$picture:=WR Area to picture($a; 1; 1)
WR SET SELECTION($b; 0; 32000)
WR DELETE SELECTION($b)
WR PICTURE TO AREA($b; $picture)
check(WR Get text($b; 0; 100)=WR Get text($a; 0; 100); "picture "+String(WR Error number($b)))
check(WR Get import report($b)#Null; "report")
WR DELETE OFFSCREEN AREA($b)
WR DELETE OFFSCREEN AREA($a)
