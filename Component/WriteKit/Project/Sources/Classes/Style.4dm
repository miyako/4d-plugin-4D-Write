// Colors, and the look of a style sheet for Document.addStyle().
shared singleton Class constructor()
	
	// A color for the WR commands (0x00RRGGBB) from "#1F6FB4", a number or {red; green; blue} (0 to 255).
Function color($color : Variant) : Integer
	var $hex : Text
	var $i; $n; $d : Integer
	Case of 
		: (Value type($color)=Is object)
			return ($color.red << 16) | ($color.green << 8) | $color.blue
		: (Value type($color)=Is text)
			$hex:=Uppercase(Replace string($color; "#"; ""))
			If (Match regex("[0-9A-F]{6}"; $hex; 1))
				For ($i; 1; 6)
					$d:=Position($hex[[$i]]; "0123456789ABCDEF")-1
					$n:=($n << 4) | $d
				End for 
				return $n
			End if 
			throw(1076; "Unknown color: "+$color)
		: (Value type($color)=Is real) | (Value type($color)=Is longint)
			return $color
	End case 
	return -1
	
	// Sets the attributes of $look on a style sheet: {font; size; bold; italic; underline; color; align;
	// before; after; level}, all optional.
Function apply($doc : cs.Document; $number : Integer; $look : Object)
	var $k : Text
	If ($look=Null)
		return 
	End if 
	For each ($k; $look)
		Case of 
			: ($k="font")
				WR SET STYLESHEET FONT($doc.ref; $number; $look.font)
				$doc._check("WR SET STYLESHEET FONT")
			: ($k="size")
				This._set($doc; $number; wr font size; $look.size)
			: ($k="bold")
				This._set($doc; $number; wr bold; Num($look.bold))
			: ($k="italic")
				This._set($doc; $number; wr italic; Num($look.italic))
			: ($k="underline")
				This._set($doc; $number; wr underline; Num($look.underline))
			: ($k="color")
				This._set($doc; $number; wr text color; This.color($look.color))
			: ($k="align")
				This._set($doc; $number; wr justification; ["left"; "center"; "right"; "justify"].indexOf($look.align))
			: ($k="before")
				This._set($doc; $number; wr space before; $look.before/$doc._points())
			: ($k="after")
				This._set($doc; $number; wr space after; $look.after/$doc._points())
			: ($k="level")
				This._set($doc; $number; wr outline level; $look.level)
			Else 
				$doc._throw(1; "Unknown attribute of a style sheet: "+$k)
		End case 
	End for each 
	
Function _set($doc : cs.Document; $number : Integer; $property : Integer; $value : Real)
	WR SET STYLESHEET TEXT PROP($doc.ref; $number; $property; $value; 1)
	$doc._check("WR SET STYLESHEET TEXT PROP")
