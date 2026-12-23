var letter : Integer
var record : Object
Case of 
	: (Form event code=On Load)
		record.step:=0
		SET TIMER(20)
	: (Form event code=On Timer)
		record.step+=1
		Case of 
			: (record.step=1)
				record.values.push(WR Get text(letter; 0; 100))
				If (record.adding)
					[Letters]name:="Letter"
					WR INSERT TEXT(letter; "Letter "+String(record.values.length))
				End if 
			: (record.step=2)
				gui_shot("gui_record_"+String(record.values.length))
				ACCEPT
		End case 
End case 
