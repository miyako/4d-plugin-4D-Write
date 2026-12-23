// Save, Don't Save or Cancel. The answer goes to Form.answer.
Case of 
	: (Form event code=On Load)
		OBJECT SET TITLE(*; "save"; Form.save)
		OBJECT SET TITLE(*; "dont"; Form.dont)
		OBJECT SET TITLE(*; "cancel"; Form.cancel)
		If (Is Windows)  // the order of Windows: Save, Don't Save, Cancel
			OBJECT SET COORDINATES(*; "save"; 44; 84; 164; 108)
			OBJECT SET COORDINATES(*; "dont"; 172; 84; 292; 108)
			OBJECT SET COORDINATES(*; "cancel"; 300; 84; 420; 108)
		End if 
	: (Form event code=On Clicked)
		Form.answer:=FORM Event.objectName
		ACCEPT
End case 
