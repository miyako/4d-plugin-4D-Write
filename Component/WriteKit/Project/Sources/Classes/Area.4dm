// A 4D Write area on a form: pass the variable or the value of the object.
//   $area:=cs.Write.Area.new(letter)
//   $area.insert("Hello")
Class extends Document

Class constructor($ref : Integer)
	Super()
	Super.close()
	This.ref:=$ref
	This.offscreen:=False
	This._fresh:=This._length()=0
	
	// Replaces the selection.
Function insert($text : Text) : cs.Area
	WR INSERT TEXT(This.ref; $text)
	This._check("WR INSERT TEXT")
	return This
	
	// The selected characters, as text to give a look to.
Function get selection() : cs.Run
	var $first; $last : Integer
	WR GET SELECTION(This.ref; $first; $last)
	return cs.Run.new(This; $first; $last)
	
Function select($first : Integer; $last : Integer) : cs.Area
	WR SET SELECTION(This.ref; $first; $last)
	WR SCROLL TO SELECTION(This.ref)
	return This
	
	// Runs a command of the menus, by its wr cmd constant.
Function command($command : Integer) : cs.Area
	WR EXECUTE COMMAND(This.ref; $command)
	This._check("WR EXECUTE COMMAND")
	return This
	
	// Calls $method for an event ($event: a wr on constant, or -1 for all).
Function on($event : Integer; $method : Text) : cs.Area
	WR ON EVENT(This.ref; $event; $method)
	This._check("WR ON EVENT")
	return This
	
Function get modified() : Boolean
	var $value : Integer
	var $text : Text
	WR GET AREA PROPERTY(This.ref; wr modified; $value; $text)
	return $value=1
