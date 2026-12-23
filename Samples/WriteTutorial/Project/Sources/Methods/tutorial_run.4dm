//%attributes = {}
// Runs step $index (from 1) of the form's lesson on its area, and shows the step's
// code and what it returned, or its errors.
#DECLARE($form : Object; $index : Integer)
var $step; $error : Object
var $message : Text
var $i : Integer
$step:=$form.lesson.steps[$index-1]
Try
	tutorial_reset($form.area)
	EXECUTE METHOD($step.method; $message; $form.area)
Catch
	For each ($error; Last errors)
		$message+="Error "+String($error.errCode)+": "+String($error.message)+Char(Line feed)
	End for each 
End try
$form.status:=$message
$form.code:=tutorial_code($step.method)
For ($i; 1; 9)  // the step that ran is in bold
	OBJECT SET FONT STYLE(*; "step"+String($i); ($i=$index) ? Bold : Plain)
End for 
