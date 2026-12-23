//%attributes = {"invisible":true}
#DECLARE($known : Integer; $area : Integer)
var $i; $tries : Integer
ARRAY LONGINT($windows; 0)
Repeat 
	DELAY PROCESS(Current process; 60)
	$tries+=1
	WINDOW LIST($windows)
	For ($i; 1; Size of array($windows))
		If ($windows{$i}#$known) & (Window process($windows{$i})=Window process($known))
			CALL FORM($windows{$i}; "gui_full_close"; $area)
			$tries:=99
		End if 
	End for 
Until ($tries>10)
