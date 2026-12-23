//%attributes = {}
// Called in the Tutorial form by tutorial_form_check: runs lesson $l's step $s as a click
// would, takes a screenshot, or writes the results and closes the window.
#DECLARE($action : Text; $l : Integer; $s : Integer)
var $picture : Picture
var $result : Object
If (Form.probe=Null)
	Form.probe:=[]
End if 
Case of 
	: ($action="ready")
		If (Form.area#Null)
			Use (Storage)
				Storage.tutorial:=New shared object("ready"; True)
			End use 
		End if 
		
	: ($action="step")
		If (Form.lesson#Form.lessons[$l-1])
			LISTBOX SELECT ROW(*; "lessons"; $l; lk replace selection)
			Form.lesson:=Form.lessons[$l-1]
			tutorial_show(Form)
		End if 
		tutorial_run(Form; $s)
		Form.probe.push({method: Form.lesson.steps[$s-1].method; area: Form.area.ref; status: Form.status; code: Length(Form.code); \
			failed: (Position(Char(Line feed)+"Error "; Form.status)>0) | (Form.status="Error @")})
		
	: ($action="screenshot")
		FORM SCREENSHOT($picture)
		WRITE PICTURE FILE(Folder(fk logs folder).file("form_lesson"+String($l)+".png").platformPath; $picture; ".png")
		
	: ($action="finish")
		$result:={steps: Form.probe; failed: Form.probe.query("failed = true or area = 0 or code = 0")}
		$result.pass:=($result.failed.length=0) & (Form.probe.length>0)
		TEXT TO DOCUMENT(Folder(fk logs folder).file("form_check.json").platformPath; JSON Stringify($result; *))
		CANCEL
End case 
