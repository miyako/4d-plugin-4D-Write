// A document in its own window. It replaces Open external window(…; "_4D Write"), which 4D 21 no longer
// has. The window belongs to the process that opens it and stays until close() or its close box; the
// process must keep running (a form on screen, or a worker).
//   $window:=cs.Write.Window.new({title: "Letter"; width: 900; height: 700})
//   $window.area.insert("Dear ")
property window : Integer
property area : cs.Area
property ask : Boolean  // asks to save changes when the user closes the window
property _ref : Integer

	// $options: {title; left; top; width; height; type; ask}, all optional. type is a 4D window type.
	// ask: False closes the window without asking to save.
Class constructor($options : Object)
	var $o : Object
	var $w; $h; $l; $t : Integer
	$o:=$options=Null ? {} : $options
	$w:=Num($o.width)=0 ? 900 : Num($o.width)
	$h:=Num($o.height)=0 ? 640 : Num($o.height)
	$l:=$o.left=Null ? 80 : Num($o.left)
	$t:=$o.top=Null ? 80 : Num($o.top)
	This.ask:=$o.ask=Null ? True : Bool($o.ask)
	This.window:=Open form window("write_window"; $o.type=Null ? Plain form window : Num($o.type); $l; $t)
	SET WINDOW TITLE(String($o.title); This.window)
	SET WINDOW RECT($l; $t; $l+$w; $t+$h; This.window)
	DIALOG("write_window"; This; *)
	This.area:=cs.Area.new(Num(This._ref))
	
	// Closes the window and its document, without asking.
Function close()
	CALL FORM(This.window; Formula(CANCEL))
	
	// The close box, in the context of the form.
Function _closeBox()
	If (This._closing())
		CANCEL
	End if 
	
	// Asks about unsaved changes. True when the window may close.
Function _closing() : Boolean
	var $value; $window : Integer
	var $text : Text
	var $form : Object
	If (Not(This.ask)) || (Not(This.area.modified))
		return True
	End if 
	WR GET AREA PROPERTY(This.area.ref; wr confirm dialog; $value; $text)
	If ($value=0)
		return True
	End if 
	$form:={message: This._text("ask"); save: This._text("save"); dont: This._text("dont"); cancel: This._text("cancel"); answer: "cancel"}
	$window:=Open form window("write_save"; Movable form dialog box; Horizontally centered; Vertically centered)
	SET WINDOW TITLE(Get window title(This.window); $window)
	DIALOG("write_save"; $form)
	CLOSE WINDOW($window)
	Case of 
		: ($form.answer="dont")
			return True
		: ($form.answer="save")
			WR EXECUTE COMMAND(This.area.ref; wr cmd save)  // asks for a file when there is none
			return Not(This.area.modified)  // still so: the file dialog was cancelled, or saving failed
	End case 
	return False
	
Function _text($name : Text) : Text
	var $value : Integer
	var $text; $language : Text
	var $all; $texts : Object
	$all:={}
	$all.en:={ask: "Save the changes to this document?"; save: "Save"; dont: "Don’t Save"; cancel: "Cancel"}
	$all.ja:={ask: "この書類の変更を保存しますか?"; save: "保存"; dont: "保存しない"; cancel: "キャンセル"}
	$all.fr:={ask: "Enregistrer les modifications de ce document ?"; save: "Enregistrer"; dont: "Ne pas enregistrer"; cancel: "Annuler"}
	$all.de:={ask: "Änderungen an diesem Dokument sichern?"; save: "Sichern"; dont: "Nicht sichern"; cancel: "Abbrechen"}
	$all.es:={ask: "¿Guardar los cambios de este documento?"; save: "Guardar"; dont: "No guardar"; cancel: "Cancelar"}
	WR GET AREA PROPERTY(This.area.ref; wr interface language; $value; $text)
	$language:=($value>0) & ($value<6) ? ["en"; "ja"; "fr"; "de"; "es"][$value-1] : Substring(Get database localization(Current localization; *); 1; 2)
	$texts:=$all[$language]=Null ? $all.en : $all[$language]
	return String($texts[$name])
