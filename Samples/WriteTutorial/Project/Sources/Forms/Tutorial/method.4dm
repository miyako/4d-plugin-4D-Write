// The tutorial window: the lessons, the selected lesson's text, a button per step, the
// document, and the code of the step that ran last.
var $event : Object
$event:=FORM Event
Case of 
	: ($event.code=On Load)
		Form.lessons:=tutorial_lessons()
		Form.code:=""
		Form.status:=""
		If (Is Windows)  // the form names Menlo, which only macOS has
			OBJECT SET FONT(*; "code"; "Consolas")
		End if 
		SET TIMER(1)  // the plugin area is ready once the form is shown
		
	: ($event.code=On Timer)
		SET TIMER(0)
		// writeArea is the plugin area's variable: its value is the area reference.
		Form.area:=cs.Write.Area.new(OBJECT Get pointer(Object named; "writeArea")->)
		LISTBOX SELECT ROW(*; "lessons"; 1; lk replace selection)
		Form.lesson:=Form.lessons[0]
		tutorial_show(Form)
		
	: ($event.code=On Selection Change) && ($event.objectName="lessons")
		tutorial_show(Form)
		
	: ($event.code=On Clicked) && ($event.objectName="step@")
		tutorial_run(Form; Num(Substring($event.objectName; 5)))
		
	: ($event.code=On Clicked) && ($event.objectName="output")
		SHOW ON DISK(tutorial_output().platformPath)
End case 
