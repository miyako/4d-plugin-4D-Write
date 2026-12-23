//%attributes = {"invisible":true}
var writeArea; second : Integer
var $p : Integer
Case of 
	: (Form.step=1)
		WR INSERT TEXT(writeArea; "Before ")
		$p:=New process("gui_full_helper"; 0; "helper"; Current form window; writeArea)
	: (Form.step=2)
		WR EXECUTE COMMAND(writeArea; wr cmd goto full window)  // returns when the window is closed
		Form.error:=WR Error number(writeArea)
		Form.after:=WR Get text(writeArea; 0; 100)
	: (Form.step=3)
		CANCEL
End case 
