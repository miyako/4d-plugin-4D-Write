//%attributes = {}
// Runs every step on a document without a window and prints PASS, or FAIL and what failed. Each
// document is saved as Output/check/<method>.4ww, or in the folder given with --user-param. For tool4d.
var $lesson; $step; $entry : Object
var $doc : cs.Write.Document
var $message; $param : Text
var $failures : Collection
var $count; $before : Integer
var $value : Real
var $folder : 4D.Folder
If (Data file="")
	LOG EVENT(Into system standard outputs; "FAIL: tutorial_check needs a data file (--create-data --data=…)\n"; Error message)
	return 
End if 
tutorial_seed(True)
$value:=Get database parameter(User param value; $param)
$folder:=$param="" ? tutorial_output().folder("check") : Folder($param; fk posix path)
$folder.create()
$failures:=[]
$doc:=cs.Write.Document.new()  // one for all, as in the window
For each ($lesson; tutorial_lessons())
	For each ($step; $lesson.steps)
		$message:=""
		$before:=$failures.length
		Try
			tutorial_reset($doc)
			EXECUTE METHOD($step.method; $message; $doc)
			If (WR Error number($doc.ref)#0)
				$failures.push({method: $step.method; message: "error "+String(WR Error number($doc.ref))+" "+WR Error text(WR Error number($doc.ref))})
			End if 
			WR LOCK DOCUMENT($doc.ref; 0)
			$doc.save($folder.file($step.method+".4ww"))
		Catch
			$failures.push({method: $step.method; errors: Last errors})
		End try
		If ($message="")
			$failures.push({method: $step.method; message: "said nothing"})
		End if 
		If ($step.expect#Null) && (Position($step.expect; $message)=0)
			$failures.push({method: $step.method; message: $message; expected: $step.expect})
		End if 
		LOG EVENT(Into system standard outputs; ($failures.length=$before ? "ok   " : "FAIL ")+$step.method+": "+Replace string($message; Char(Carriage return); " / ")+"\n"; Information message)
		$count+=1
	End for each 
End for each 
$doc.close()
If (Not(Is compiled mode))
	For each ($entry; Compile project().errors)
		If (Bool($entry.isError))
			$failures.push({method: String($entry.code.path)+":"+String($entry.lineInFile); message: $entry.message})
		End if 
	End for each 
End if 
For each ($message; ["library.4ww"; "library.docx"; "library.html"; "library.rtf"; "library.txt"; "library.pdf"; "printed.pdf"; "letters.pdf"; "members/ada.docx"])
	If (Not(File(tutorial_output().path+$message).exists))
		$failures.push({method: "Output"; message: $message+" was not written"})
	End if 
End for each 
LOG EVENT(Into system standard outputs; ($failures.length=0 ? "PASS: " : "FAIL: "+JSON Stringify($failures; *)+"\n")+String($count)+" steps run\n"; Information message)
