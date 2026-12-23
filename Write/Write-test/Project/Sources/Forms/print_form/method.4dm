var printArea : Integer
var $i : Integer
If (Form event code=On Printing Detail) | (Form event code=On Load)
	Form.events:=(Form.events=Null ? "" : Form.events)+String(Form event code)+" "
	If (printArea#0) & (Form.done=Null)
		If (Bool(Form.vertical))
			var $picture : Picture
			var $blob : Blob
			TEXT TO BLOB("<svg xmlns='http://www.w3.org/2000/svg' width='60' height='60'><circle cx='30' cy='30' r='28' fill='#c03020'/></svg>"; $blob; UTF8 text without length)
			BLOB TO PICTURE($blob; $picture; ".svg")
			WR SET DOC PROPERTY(printArea; wr writing mode; 1)
			WR INSERT TEXT(printArea; "吾輩は猫である。名前はまだ無い。"*220)
			WR INSERT PICTURE(printArea; $picture; 1; 5; 5)
		Else 
			WR INSERT TEXT(printArea; "Printed 日本語 text")
			WR INSERT TABLE(printArea; 2; 3)
		End if 
		Form.error:=WR Error number(printArea)
		Form.done:=True
	End if 
End if 
