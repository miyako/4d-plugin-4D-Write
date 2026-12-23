//%attributes = {"invisible":true}
// The steps of gui_window, on the timer of write_form. While the question is open, gui_window_helper answers it.
var $process : Integer
var $file : 4D.File
If (Storage.guiWindow#Null) && (Storage.guiWindow.busy)  // the timer goes on while the question is open
	Form.step-=1
	return 
End if 
Case of 
	: (Form.step=1) | (Form.step=8)
		Form.window:=cs.Write.Window.new({title: "Letter"; left: 200; top: 160; width: 640; height: 420})
		Form.window.area.insert("Dear ")
	: (Form.step=3) | (Form.step=6) | (Form.step=10)
		If (Form.step=6)
			$file:=Folder(fk logs folder).file("letter.docx")
			Form.window.area.save($file)
			Form.window.area.insert("reader")
		End if 
		Use (Storage)
			Storage.guiWindow:=New shared object("busy"; True)
		End use 
		$process:=New process("gui_window_helper"; 0; "helper"; Current process; Form.window.window; Form.step=3 ? "" : (Form.step=6 ? "s" : "d"))
		CALL FORM(Form.window.window; Formula(Form._closeBox()))  // a posted click does not reach the title bar
	: (Form.step=5) | (Form.step=7) | (Form.step=12)
		Form.open.push(Window kind(Form.window.window)#0)
	: (Form.step=13)
		Form.saved:=cs.Write.Document.new(Folder(fk logs folder).file("letter.docx")).text
		CANCEL
End case 
