var printArea : Integer
var $i : Integer
If (Form event code=On Printing Detail) | (Form event code=On Load)
	Form.events:=(Form.events=Null ? "" : Form.events)+String(Form event code)+" "
	If (printArea#0) & (Form.done=Null)
		WR INSERT TEXT(printArea; "Printed 日本語 text")
		WR INSERT TABLE(printArea; 2; 3)
		Form.error:=WR Error number(printArea)
		Form.done:=True
	End if 
End if 
