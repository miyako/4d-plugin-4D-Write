var printArea : Integer
var $i : Integer
If (Form event code=On Printing Detail)
	For ($i; 1; 60)
		WR INSERT TEXT(printArea; "Line "+String($i)+Char(Carriage return))
	End for 
End if 
