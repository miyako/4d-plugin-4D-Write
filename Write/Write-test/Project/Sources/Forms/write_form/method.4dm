var writeArea; second : Integer
var $e; $x; $y; $h; $l; $t; $r; $b; $same : Integer
Case of 
	: (Form event code=On Load)
		SET TIMER(Bool(Form.ime) ? 40 : 15)
	: (Form event code=On Timer)
		Form.step+=1
		Case of 
			: (Form.mode="full")
				EXECUTE METHOD("gui_full_step")
			: (Form.mode="vertical")
				EXECUTE METHOD("gui_vertical_step")
			: (Form.mode="window")
				EXECUTE METHOD("gui_window_step")
			: (Form.mode="template")
				Case of 
					: (Form.step=2) & (Form.round=1)
						WR INSERT TEXT(writeArea; "From the template")
						WR EXECUTE COMMAND(writeArea; wr cmd save as template)
						Form.error:=WR Error number(writeArea)
						WR SET AREA PROPERTY(writeArea; wr confirm dialog; 0)
					: (Form.step=2)
						Form.text:=WR Get text(writeArea; 0; 100)
						Form.other:=WR Get text(second; 0; 100)
					: (Form.step=4)
						CANCEL
				End case 
			: (Form.mode="tooltip")
				Case of 
					: (Form.step=2)
						OBJECT GET COORDINATES(*; "writeArea"; $l; $t; $r; $b)
						Form.at:=[$l+73; $t+42]
						gui_pointer($l+73; $t+42)
					: (Form.step=8)
						gui_shot("gui_tooltip_on")
						gui_pointer(5; 2)
					: (Form.step=11)
						gui_shot("gui_tooltip_off")
						CANCEL
				End case 
			: (Form.mode="system")  // the plug-in types
				If (Form.step>=4) & (Form.step<=10)
					gui_shot("gui_ime_system_"+String(Form.step))
				End if 
				If (Form.step=12)
					WR GET SELECTION(writeArea; $l; $r)
					Form.selected:=[$l; $r]
					Form.typed:=WR Get text(writeArea; 0; 100)
					Form.writing:=WR Get section property(writeArea; 1; wr section writing mode)
					CANCEL
				End if 
			: (Form.step=1)
				Form.areas:=[writeArea; second]
				For each ($e; [-1; 101; 102])
					WR ON EVENT(writeArea; $e; "write_on_event")
					WR ON EVENT(second; $e; "write_on_event")
				End for each 
				Form.error1:=WR Error number(writeArea)
				WR SET DOC PROPERTY(second; wr view mode; 1)
			: (Form.step=2)
				If (Not(Bool(Form.ime)))
					gui_type("Hello 4D")
				End if 
			: (Form.step=6)
				gui_shot("gui_form_1")
				Form.typed:=WR Get text(writeArea; 0; 100)
				WR GET CURSOR COORDINATES(second; $x; $y; $h)
				OBJECT GET COORDINATES(*; "second"; $l; $t; $r; $b)
				Form.caret:=[$x; $y; $h; $l; $t]
				POST CLICK($l+250; $t+140; Current process)  // into the second area, high enough to stay above the taskbar at 200%
			: (Form.step=8)
				If (Not(Bool(Form.ime)))
					gui_type("Two")
					POST KEY(Carriage return; 0; Current process)
					gui_type("lines")
				End if 
			: (Form.step=11)
				gui_shot("gui_form_2")
				Form.second:=WR Get text(second; 0; 100)
				Form.first:=WR Get text(writeArea; 0; 100)  // the first is left alone
				POST KEY(Backspace; 0; Current process)
			: (Form.step=13)
				Form.deleted:=WR Get text(second; 0; 100)
				WR EXECUTE COMMAND(second; 1)
				Form.undone:=WR Get text(second; 0; 100)
				WR SET SELECTION(second; 0; 3)
				POST KEY(Character code("b"); Command key mask; Current process)
			: (Form.step=15)
				Form.bold:=WR Get text property(second; wr bold; $same)
				Form.error2:=WR Error number(second)
				CANCEL
		End case 
End case 
