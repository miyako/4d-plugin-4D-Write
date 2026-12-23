//%attributes = {"invisible":true}
// Waits for the question, takes its picture and answers: "" is Escape, "s" Return, "d" the shortcut of Don't Save.
#DECLARE($process : Integer; $known : Integer; $key : Text)
var $i; $tries : Integer
ARRAY LONGINT($windows; 0)
Repeat 
	DELAY PROCESS(Current process; 30)
	$tries+=1
	WINDOW LIST($windows)
	For ($i; 1; Size of array($windows))
		If (Get window title($windows{$i})="Letter") & ($windows{$i}#$known)
			$tries:=99
			CALL FORM($windows{$i}; "gui_shot"; "gui_window_"+($key="" ? "cancel" : $key))
			DELAY PROCESS(Current process; 30)
			Case of 
				: ($key="")
					POST KEY(Escape; 0; $process)
				: ($key="s")
					POST KEY(Carriage return; 0; $process)
				Else 
					POST KEY(Character code("d"); Command key mask; $process)
			End case 
		End if 
	End for 
Until ($tries>10)
DELAY PROCESS(Current process; 40)
Use (Storage.guiWindow)
	Storage.guiWindow.busy:=False
End use 
