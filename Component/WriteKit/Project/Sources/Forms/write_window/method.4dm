Case of 
	: (Form event code=On Load)
		Form._ref:=OBJECT Get value("wr_window")
	: (Form event code=On Close Box)
		Form._closeBox()
End case 
