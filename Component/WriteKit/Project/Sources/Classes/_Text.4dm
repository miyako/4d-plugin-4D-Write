// What paragraphs, runs and cells share: a range of the document, and the look of its text.
property doc : cs.Document
property first : Integer
property last : Integer

Class constructor($doc : cs.Document; $first : Integer; $last : Integer)
	This.doc:=$doc
	This.first:=$first
	This.last:=$last
	
	// The text of the range.
Function get value() : Text
	return WR Get text(This.doc.ref; This.first; This.last)
	
Function bold($on : Variant) : cs._Text
	return This.set(wr bold; ($on=Null) || Bool($on) ? 1 : 0)
	
Function italic($on : Variant) : cs._Text
	return This.set(wr italic; ($on=Null) || Bool($on) ? 1 : 0)
	
Function underline($on : Variant) : cs._Text
	return This.set(wr underline; ($on=Null) || Bool($on) ? 1 : 0)
	
Function strikethrough($on : Variant) : cs._Text
	return This.set(wr strikethrough; ($on=Null) || Bool($on) ? 1 : 0)
	
	// Font family, and size in points.
Function font($name : Text; $size : Real) : cs._Text
	If ($name#"")
		This._remember("font")
		This._select()
		WR SET FONT(This.doc.ref; $name)
		This.doc._check("WR SET FONT")
	End if 
	return $size=0 ? This : This.set(wr font size; $size)
	
Function size($points : Real) : cs._Text
	return This.set(wr font size; $points)
	
	// Text color: "#1F6FB4", a number (0x00RRGGBB) or {red; green; blue}.
Function color($color : Variant) : cs._Text
	return This.set(wr text color; cs.Style.me.color($color))
	
Function highlight($color : Variant) : cs._Text
	return This.set(wr highlight color; cs.Style.me.color($color))
	
	// The reading of the text, above it or to its right in vertical text.
Function ruby($reading : Text) : cs._Text
	This._select()
	WR SET RUBY(This.doc.ref; $reading; 0)
	This.doc._check("WR SET RUBY")
	return This
	
	// Any text property, by its wr constant.
Function set($property : Integer; $value : Real) : cs._Text
	This._remember(String($property))
	This._select()
	WR SET TEXT PROPERTY(This.doc.ref; $property; $value)
	This.doc._check("WR SET TEXT PROPERTY")
	return This
	
Function get($property : Integer) : Real
	var $same : Integer
	This._select()
	return WR Get text property(This.doc.ref; $property; $same)
	
	// Runs keep their look to themselves: see Run.
Function _remember($key : Text)
	
Function _select()
	WR SET SELECTION(This.doc.ref; This.first; This.last)
