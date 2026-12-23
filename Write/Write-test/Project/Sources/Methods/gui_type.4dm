//%attributes = {"invisible":true}
#DECLARE($text : Text)
var $i : Integer
For ($i; 1; Length($text))
	POST KEY(Character code($text[[$i]]); 0; Current process)
End for 
