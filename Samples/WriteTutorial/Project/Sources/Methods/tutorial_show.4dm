//%attributes = {}
// Shows the form's selected lesson: one button per step, then runs its first step.
#DECLARE($form : Object)
var $i; $p : Integer
var $step : Object
If ($form.lesson=Null) || ($form.area=Null)
	return 
End if 
For ($i; 1; 9)
	$step:=($i<=$form.lesson.steps.length) ? $form.lesson.steps[$i-1] : Null
	OBJECT SET VISIBLE(*; "step"+String($i); $step#Null)
	If ($step#Null)
		OBJECT SET TITLE(*; "step"+String($i); $step.label)
	End if 
End for 
tutorial_run($form; 1)
