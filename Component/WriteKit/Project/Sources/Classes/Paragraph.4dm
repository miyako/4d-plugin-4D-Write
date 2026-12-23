// A paragraph at the end of a document, or of a table cell. What it appends goes after its text.
//   $doc.paragraph("Dear ").field(->[People]name).text(",").align("justify").space(0; 6)
Class extends _Text

property _cell : cs.Cell
property _changed : Object  // what runs changed, with the value of the paragraph

Class constructor($doc : cs.Document; $first : Integer; $last : Integer; $cell : cs.Cell)
	Super($doc; $first; $last)
	This._cell:=$cell
	This._changed:={}
	
	// Appends text with the look of the paragraph.
Function text($text : Text) : cs.Paragraph
	This._append(Formula(WR INSERT TEXT($1; $2)); $text; "WR INSERT TEXT")
	return This
	
	// Appends text and returns it, to give it a look of its own.
Function run($text : Text) : cs.Run
	var $from : Integer
	$from:=This.last
	This.text($text)
	return cs.Run.new(This.doc; $from; This.last; This)
	
	// Appends a field of the current record. $format is a 4D number or date format.
Function field($field : Pointer; $format : Text) : cs.Paragraph
	var $before : Integer
	This._caret()
	$before:=This.doc._length()
	WR INSERT FIELD(This.doc.ref; Table($field); Field($field); $format)
	This.doc._check("WR INSERT FIELD")
	This._grown($before)
	return This
	
	// Appends a 4D expression. merge() replaces it when an object has a property of that name.
Function expression($expression : Text; $format : Text) : cs.Paragraph
	var $before : Integer
	This._caret()
	$before:=This.doc._length()
	WR INSERT EXPRESSION(This.doc.ref; $expression; $format)
	This.doc._check("WR INSERT EXPRESSION")
	This._grown($before)
	return This
	
	// Appends a picture in the line. Sizes are in points; with only a width the picture keeps its proportions.
Function picture($picture : Picture; $width : Real; $height : Real) : cs.Paragraph
	var $before; $w; $h : Integer
	var $unit : Real
	This._caret()
	$before:=This.doc._length()
	WR INSERT PICTURE(This.doc.ref; $picture)
	This.doc._check("WR INSERT PICTURE")
	This._grown($before)
	If ($width>0)
		PICTURE PROPERTIES($picture; $w; $h)
		If ($height=0)
			$height:=$width*$h/$w
		End if 
		$unit:=This.doc._points()
		WR SET SELECTION(This.doc.ref; This.last-1; This.last)
		WR SET PICTURE SIZE(This.doc.ref; $width/$unit; $height/$unit)
		This.doc._check("WR SET PICTURE SIZE")
	End if 
	return This
	
	// The page number.
Function pageNumber() : cs.Paragraph
	var $before : Integer
	This._caret()
	$before:=This.doc._length()
	WR INSERT PAGE NUMBER(This.doc.ref; 0; 0)
	This.doc._check("WR INSERT PAGE NUMBER")
	This._grown($before)
	return This
	
	// A footnote at the end of the paragraph.
Function footnote($text : Text) : cs.Paragraph
	var $before : Integer
	This._caret()
	$before:=This.doc._length()
	WR INSERT FOOTNOTE(This.doc.ref; $text)
	This.doc._check("WR INSERT FOOTNOTE")
	This._grown($before)
	return This
	
Function bookmark($name : Text) : cs.Paragraph
	This._select()
	WR INSERT BOOKMARK(This.doc.ref; $name)
	This.doc._check("WR INSERT BOOKMARK")
	return This
	
	// Applies a style sheet by its name. It must exist: see Document.addStyle().
Function style($name : Text) : cs.Paragraph
	var $number : Integer
	$number:=This.doc._style($name)
	If ($number=0)
		This.doc._throw(1078; "No style sheet is called "+$name)
	Else 
		This._select()
		WR APPLY STYLESHEET(This.doc.ref; $number)
		This.doc._check("WR APPLY STYLESHEET")
	End if 
	return This
	
	// "left", "center", "right" or "justify".
Function align($align : Text) : cs.Paragraph
	var $i : Integer
	$i:=["left"; "center"; "right"; "justify"].indexOf($align)
	If ($i<0)
		This.doc._throw(1076; "Unknown alignment: "+$align)
		return This
	End if 
	return This.set(wr justification; $i)
	
	// Points before and after the paragraph.
Function space($before : Real; $after : Real) : cs.Paragraph
	This.set(wr space before; $before/This.doc._points())
	return This.set(wr space after; $after/This.doc._points())
	
	// 1 for a chapter, 2 for a section of it, …; 0 for text. Tables of contents and outlines use it.
Function level($level : Integer) : cs.Paragraph
	return This.set(wr outline level; $level)
	
	// Marks the paragraph with a bullet.
Function bullet() : cs.Paragraph
	return This.set(wr bullet; wr black circle bullet)
	
Function _caret()
	WR SET SELECTION(This.doc.ref; This.last; This.last)
	
Function _append($do : 4D.Function; $text : Text; $command : Text)
	var $before : Integer
	This._caret()
	$before:=This.doc._length()
	$do.call(Null; This.doc.ref; $text)
	This.doc._check($command)
	This._grown($before)
	
	// A look for the whole paragraph is what later text gets, too.
Function _remember($key : Text)
	OB REMOVE(This._changed; $key)
	
Function _grown($before : Integer)
	var $n : Integer
	var $key : Text
	var $changed : Object
	var $new : cs._Text
	$n:=This.doc._length()-$before
	This.last+=$n
	If (Not(OB Is empty(This._changed)))
		$changed:=This._changed
		This._changed:={}
		$new:=cs._Text.new(This.doc; This.last-$n; This.last)
		For each ($key; $changed)
			If ($key="font")
				$new.font($changed.font)
			Else 
				$new.set(Num($key); $changed[$key])
			End if 
		End for each 
	End if 
	If (This._cell#Null)
		This._cell._grown($n)
	End if 
