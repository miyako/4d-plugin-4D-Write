//%attributes = {"invisible":true}
// The steps of gui_vertical, on the timer of write_form.
var writeArea : Integer
var $i; $l; $t; $r; $b; $first; $last : Integer
var $x; $y : Real
Case of 
	: (Form.step=1)
		WR INSERT TEXT(writeArea; "吾輩は猫である。")
		WR EXECUTE COMMAND(writeArea; 9001)  // vertical
		WR SET DOC PROPERTY(writeArea; wr unit; 2)  // points
		Form.writing:=WR Get section property(writeArea; 1; wr section writing mode)
	: (Form.step=3)
		gui_shot("gui_vertical_1")  // the caret is under the last character
		For ($i; 1; 3)
			POST KEY(Up arrow key; Shift key mask; Current process)
		End for 
	: (Form.step=5)
		WR GET SELECTION(writeArea; $first; $last)
		Form.arrows:=[$first; $last]
		gui_shot("gui_vertical_2")
		OBJECT GET COORDINATES(*; "writeArea"; $l; $t; $r; $b)
		// The page is in the middle, between the left edge and the scroll bar. The text begins 176 points down, 12 for each character.
		$x:=$l+(($r-$l-38)/2)+(WR Get section property(writeArea; 1; wr section page width)/2)-WR Get section property(writeArea; 1; wr section right margin)-6
		$y:=$t+176
		Form.at:=[$x; $y]
		POST CLICK($x; $y+(6*12); Current process)
	: (Form.step=7)
		WR GET SELECTION(writeArea; $first; $last)
		Form.click:=[$first; $last]
		$x:=Form.at[0]
		$y:=Form.at[1]+(2*12)
		If (Is Windows)  // POST EVENT counts from the corner of the screen, GET WINDOW RECT from that of 4D's main window
			CONVERT COORDINATES($x; $y; XY Current form; XY Screen)
		Else 
			GET WINDOW RECT($l; $t; $r; $b)
			$x+=$l
			$y+=$t
		End if 
		POST EVENT(Mouse down event; 0; Tickcount; $x; $y; Shift key mask; Current process)
		POST EVENT(Mouse up event; 0; Tickcount; $x; $y; Shift key mask; Current process)
	: (Form.step=9)
		WR GET SELECTION(writeArea; $first; $last)
		Form.shiftClick:=[$first; $last]
		gui_shot("gui_vertical_3")
		gui_type("ab")
	: (Form.step=11)
		Form.typed:=WR Get text(writeArea; 0; 100)
	: (Form.step>=12) & (Form.step<=15)  // the caret blinks: it is in some of these
		gui_shot("gui_vertical_"+String(Form.step-8))
	: (Form.step=16)
		WR EXECUTE COMMAND(writeArea; 9001)  // horizontal again
	: (Form.step>=17) & (Form.step<=20)
		gui_shot("gui_vertical_"+String(Form.step-9))
	: (Form.step=21)
		Form.error1:=WR Error number(writeArea)
		CANCEL
End case 
