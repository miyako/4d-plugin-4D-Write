//%attributes = {}
// Checks the Tutorial window in 4D (tool4d has no forms): opens it, runs every step in it
// except those that open a modal window, takes a FORM SCREENSHOT after each lesson, and
// writes Logs/form_check.json. Run: 4D --project … --user-param tutorial_form_check
#DECLARE($inProcess : Boolean)
var $process; $window; $w; $l; $s : Integer
var $lessons : Collection
var $result : 4D.File
var $logs : 4D.Folder
If (Not($inProcess))  // the main process shows the window: drive it from another one
	$process:=New process(Current method name; 0; "Form check"; True)
	return 
End if 
$logs:=Folder(fk logs folder)
$result:=$logs.file("form_check.json")
If ($result.exists)
	$result.delete()
End if 
tutorial_open
DELAY PROCESS(Current process; 120)
$process:=1  // the window runs in the main process
ARRAY LONGINT($windows; 0)
WINDOW LIST($windows)
For ($w; 1; Size of array($windows))
	If (Window process($windows{$w})=$process)
		$window:=$windows{$w}
	End if 
End for 
If ($window=0)
	TEXT TO DOCUMENT($result.platformPath; JSON Stringify({pass: False; error: "no tutorial window"}))
	return 
End if 
$s:=0
Repeat   // the form makes Form.area a moment after it opens: later on a slow computer
	CALL FORM($window; "tutorial_form_probe"; "ready"; 0; 0)
	DELAY PROCESS(Current process; 15)
	$s+=1
Until (Bool(Storage.tutorial.ready)) | ($s=240)
$lessons:=tutorial_lessons()
For ($l; 1; $lessons.length)
	For ($s; 1; $lessons[$l-1].steps.length)
		If (Not(Bool($lessons[$l-1].steps[$s-1].modal)))
			CALL FORM($window; "tutorial_form_probe"; "step"; $l; $s)
			DELAY PROCESS(Current process; 15)
		End if 
	End for 
	CALL FORM($window; "tutorial_form_probe"; "screenshot"; $l; 0)
	DELAY PROCESS(Current process; 20)
End for 
CALL FORM($window; "tutorial_form_probe"; "finish"; 0; 0)
DELAY PROCESS(Current process; 60)
QUIT 4D
