// A cell of a table. Rows and columns count from 1.
//   $table.cell(1; 2).text("Price").bold().align("right").fill("#EEF4FB")
Class extends _Text

property table : cs.Table
property row : Integer
property column : Integer

Class constructor($table : cs.Table; $row : Integer; $column : Integer)
	var $at : Integer
	$at:=$table._at($row; $column)
	Super($table.doc; $at; $at+$table._length($row; $column))
	This.table:=$table
	This.row:=$row
	This.column:=$column
	
	// Replaces the text of the cell.
Function text($text : Text) : cs.Cell
	var $before : Integer
	This._select()
	$before:=This.doc._length()
	WR INSERT TEXT(This.doc.ref; $text)
	This.doc._check("WR INSERT TEXT")
	This.last+=This.doc._length()-$before
	This._grown(This.doc._length()-$before; True)
	return This
	
	// The content as a paragraph, to append fields, pictures and runs.
Function get paragraph() : cs.Paragraph
	return cs.Paragraph.new(This.doc; This.first; This.last; This)
	
	// "left", "center", "right" or "justify"; and "top", "middle" or "bottom".
Function align($horizontal : Text; $vertical : Text) : cs.Cell
	var $i : Integer
	If ($horizontal#"")
		$i:=["left"; "center"; "right"; "justify"].indexOf($horizontal)
		If ($i<0)
			This.doc._throw(1076; "Unknown alignment: "+$horizontal)
			return This
		End if 
		This.set(wr justification; $i)
	End if 
	If ($vertical#"")
		$i:=["top"; "middle"; "bottom"].indexOf($vertical)
		If ($i<0)
			This.doc._throw(1076; "Unknown alignment: "+$vertical)
			return This
		End if 
		This.property(wr table vertical alignment; $i)
	End if 
	return This
	
	// The background.
Function fill($color : Variant) : cs.Cell
	return This.property(wr table shading; cs.Style.me.color($color))
	
	// Any table property, by its wr table constant, of this cell, its row or its column.
Function property($property : Integer; $value : Real) : cs.Cell
	This._select()
	WR SET TABLE PROPERTY(This.doc.ref; $property; $value)
	This.doc._check("WR SET TABLE PROPERTY")
	return This
	
Function _grown($n : Integer; $already : Boolean)
	If (Not($already))
		This.last+=$n
	End if 
	This.table._grow(This.row; This.column; $n)
