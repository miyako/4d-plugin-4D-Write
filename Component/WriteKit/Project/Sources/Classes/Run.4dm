// Characters inside a paragraph. The look you give them is theirs alone: text that the paragraph
// appends later has the look of the paragraph again.
//   $doc.paragraph("Total: ").run("12.50").bold().color("#C00000")
Class extends _Text

property _paragraph : cs.Paragraph

Class constructor($doc : cs.Document; $first : Integer; $last : Integer; $paragraph : cs.Paragraph)
	Super($doc; $first; $last)
	This._paragraph:=$paragraph
	
	// Makes the text a link.
Function link($url : Text) : cs.Run
	var $label : Text
	$label:=This.value
	This._select()
	WR INSERT HYPERLINK(This.doc.ref; 1; 1; $label; $url; 0)
	This.doc._check("WR INSERT HYPERLINK")
	return This
	
Function _remember($key : Text)
	var $same : Integer
	If (This._paragraph#Null) && (This._paragraph._changed[$key]=Null)
		If ($key="font")
			This._select()
			This._paragraph._changed.font:=WR Get font(This.doc.ref; $same)
		Else 
			This._paragraph._changed[$key]:=This.get(Num($key))
		End if 
	End if 
