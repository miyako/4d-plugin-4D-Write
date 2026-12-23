// A section: paper, margins, columns and the direction of its text. Lengths are in points.
//   $doc.section.paper(595.3; 841.9).margins(56).writingMode("vertical-rl")
property doc : cs.Document
property number : Integer

Class constructor($doc : cs.Document; $number : Integer)
	This.doc:=$doc
	This.number:=$number
	
	// "horizontal", "vertical-rl" (Japanese) or "vertical-lr".
Function writingMode($mode : Text) : cs.Section
	var $i : Integer
	$i:=["horizontal"; "vertical-rl"; "vertical-lr"].indexOf($mode)
	If ($i<0)
		This.doc._throw(1; "Unknown writing mode: "+$mode)
		return This
	End if 
	return This.set(wr section writing mode; $i)
	
Function paper($width : Real; $height : Real) : cs.Section
	This.set(wr section page width; $width/This.doc._points())
	return This.set(wr section page height; $height/This.doc._points())
	
	// One value for all sides, or top, right, bottom and left.
Function margins($top : Real; $right : Real; $bottom : Real; $left : Real) : cs.Section
	var $u : Real
	$u:=This.doc._points()
	If (Count parameters=1)
		$right:=$top
		$bottom:=$top
		$left:=$top
	End if 
	This.set(wr section top margin; $top/$u)
	This.set(wr section right margin; $right/$u)
	This.set(wr section bottom margin; $bottom/$u)
	return This.set(wr section left margin; $left/$u)
	
Function columns($count : Integer; $spacing : Real) : cs.Section
	This.set(wr section columns; $count)
	return $spacing=0 ? This : This.set(wr section column spacing; $spacing/This.doc._points())
	
	// Any section property, by its wr section constant.
Function set($property : Integer; $value : Real) : cs.Section
	WR SET SECTION PROPERTY(This.doc.ref; This.number; $property; $value)
	This.doc._check("WR SET SECTION PROPERTY")
	return This
	
Function get($property : Integer) : Real
	return WR Get section property(This.doc.ref; This.number; $property)
