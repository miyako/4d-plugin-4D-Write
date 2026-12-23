// A document without a window. Build it from top to bottom, then save it.
//   $doc:=cs.Write.Document.new()
//   $doc.paragraph("Invoice").style("Heading")
//   $doc.save(File("/DATA/invoice.docx"))
//   $doc.close()
// 4D has no destructors: call close() when you are done, always in loops.
// A failed call throws a 4D error with the code that the WR command sets.
property ref : Integer
property offscreen : Boolean
property _fresh : Boolean

Class constructor($file : 4D.File)
	This._plugin()
	This.ref:=WR New offscreen area
	This.offscreen:=True
	This._fresh:=True
	This._check("WR New offscreen area")
	If ($file=Null)
		This._normal()
	Else 
		This.open($file)
	End if 
	
	// Frees the document. An area on a form belongs to its form.
Function close()
	If (This.offscreen & (This.ref#0))
		WR DELETE OFFSCREEN AREA(This.ref)
		This.ref:=0
	End if 
	
	// MARK: - Files
	
	// Opens .4ww, .docx, .html, .rtf or .txt. A file that code opens may run its
	// 4D expressions; {trust: False} forbids it, for files from others.
Function open($file : 4D.File; $options : Object) : cs.Document
	var $type : Text
	If ($options#Null) && ($options.trust#Null)
		WR SET AREA PROPERTY(This.ref; wr trust; Bool($options.trust) ? 1 : 0)
	End if 
	WR OPEN DOCUMENT(This.ref; $file.platformPath; $type)
	This._check("WR OPEN DOCUMENT")
	This._fresh:=False
	return This
	
	// Saves in the format of the file's extension: .4ww, .docx, .html, .rtf, .txt or .pdf.
Function save($file : 4D.File) : cs.Document
	var $type : Text
	Case of 
		: ($file.extension=".4ww")
			$type:="4WWD"
		: ($file.extension=".4wwt")
			$type:="4WWT"
		: ($file.extension=".docx")
			$type:="DOCX"
		: ($file.extension=".html") | ($file.extension=".htm")
			$type:="HTML"
		: ($file.extension=".rtf")
			$type:="RTF"
		: ($file.extension=".txt")
			$type:="TEXT"
		: ($file.extension=".pdf")
			$type:="PDF"
		Else 
			This._throw(1; "Unknown file extension: "+$file.extension)
			return This
	End case 
	WR SAVE DOCUMENT(This.ref; $file.platformPath; $type)
	This._check("WR SAVE DOCUMENT")
	return This
	
Function exportPDF($file : 4D.File) : cs.Document
	WR SAVE DOCUMENT(This.ref; $file.platformPath; "PDF")
	This._check("WR SAVE DOCUMENT")
	return This
	
	// The document in the native format, to keep in a field or an attribute.
Function toBlob() : 4D.Blob
	var $blob : Blob
	$blob:=WR Area to blob(This.ref; 1)
	This._check("WR Area to blob")
	return 4D.Blob.new($blob)
	
Function fromBlob($blob : 4D.Blob) : cs.Document
	var $b : Blob
	$b:=$blob
	WR BLOB TO AREA(This.ref; $b)
	This._check("WR BLOB TO AREA")
	This._fresh:=False
	return This
	
	// What the last import could not keep.
Function get report() : Object
	return WR Get import report(This.ref)
	
	// An empty document in place of this one. Asks nothing, also on a form.
Function clear() : cs.Document
	WR SET AREA PROPERTY(This.ref; wr modified; 0)
	WR EXECUTE COMMAND(This.ref; wr cmd new)
	This._check("WR EXECUTE COMMAND")
	This._normal()
	This._fresh:=True
	return This
	
	// MARK: - Content
	
	// Adds a paragraph at the end. It starts with the look of the style sheet Normal, if there is one, not of the paragraph above.
Function paragraph($text : Text) : cs.Paragraph
	var $first : Integer
	$first:=This._newParagraph()
	WR INSERT TEXT(This.ref; $text)
	This._check("WR INSERT TEXT")
	return cs.Paragraph.new(This; $first; This._length())
	
	// Adds a table at the end.
Function table($rows : Integer; $columns : Integer) : cs.Table
	var $first; $last : Integer
	This._newParagraph()
	WR INSERT TABLE(This.ref; $rows; $columns)
	This._check("WR INSERT TABLE")
	WR GET SELECTION(This.ref; $first; $last)
	This._fresh:=True  // the empty paragraph after the table
	return cs.Table.new(This; $first; $rows; $columns)
	
Function pageBreak() : cs.Document
	This._newParagraph()
	WR EXECUTE COMMAND(This.ref; wr cmd insert page break)
	This._check("WR EXECUTE COMMAND")
	This._fresh:=True
	return This
	
	// What follows goes to the next column of the section.
Function columnBreak() : cs.Document
	This._newParagraph()
	WR EXECUTE COMMAND(This.ref; wr cmd insert column break)
	This._check("WR EXECUTE COMMAND")
	This._fresh:=True
	return This
	
	// The last section, the one that is being written.
Function get section() : cs.Section
	return cs.Section.new(This; WR Count(This.ref; wr nb sections))
	
	// Starts a section: "page", "continuous", "even" or "odd".
Function newSection($kind : Text) : cs.Section
	This._newParagraph()
	WR INSERT SECTION BREAK(This.ref; $kind="continuous" ? 1 : ($kind="even" ? 2 : ($kind="odd" ? 3 : 0)))
	This._check("WR INSERT SECTION BREAK")
	This._fresh:=True
	return This.section
	
	// Writes the header or footer of every page. "{page}" stands for the page number.
Function header($text : Text) : cs.Document
	return This._margin(wr right header; $text)
	
Function footer($text : Text) : cs.Document
	return This._margin(wr right footer; $text)
	
	// Creates a style sheet, or changes the one with that name. $look: see Style.apply().
Function addStyle($name : Text; $look : Object) : cs.Document
	var $number : Integer
	$number:=This._style($name)
	If ($number=0)
		$number:=WR Create stylesheet(This.ref; $name; 1)  // for whole paragraphs
		This._check("WR Create stylesheet")
	End if 
	cs.Style.me.apply(This; $number; $look)
	return This
	
	// MARK: - Values
	
	// Computes fields, expressions and dates.
Function compute() : cs.Document
	WR EXECUTE COMMAND(This.ref; wr cmd compute references)
	If (WR Error number(This.ref)#1107)  // nothing to compute
		This._check("WR EXECUTE COMMAND")
	End if 
	return This
	
	// One new document for each object. A field [Table]name takes the attribute "name", an expression the
	// attribute with its text (a path such as "customer.name" works too). Other references stay as they are.
	// $options: {folder: 4D.Folder; name: Text; extension: ".pdf"} saves each one there and returns no documents:
	// name is the attribute that names the files.
Function merge($items : Collection; $options : Object) : Collection
	var $out : Collection
	var $item : Object
	var $doc : cs.Document
	var $blob : 4D.Blob
	var $i : Integer
	var $name : Text
	$out:=[]
	$blob:=This.toBlob()
	For each ($item; $items)
		$i+=1
		$doc:=cs.Document.new().fromBlob($blob)
		$doc._fill($item)
		If ($options#Null) && ($options.folder#Null)
			$name:=$options.name=Null ? String($i; "00000") : String($item[$options.name])
			$doc.save($options.folder.file($name+($options.extension=Null ? ".pdf" : $options.extension)))
			$doc.close()
		Else 
			$out.push($doc)
		End if 
	End for each 
	return $out
	
Function get text() : Text
	return WR Get text(This.ref; 0; This._length())
	
Function get pages() : Integer
	return WR Count(This.ref; wr nb pages)
	
	// MARK: - Private
	
	// What new paragraphs start with: the look of an empty document, written out so that it replaces any other.
Function _normal()
	var $same; $style; $k : Integer
	This.addStyle("Normal"; {font: WR Get font(This.ref; $same); size: WR Get text property(This.ref; wr font size; $same); \
		bold: False; italic: False; underline: False; color: 0; align: "left"; before: 0; after: 0; level: 0})
	$style:=This._style("Normal")
	For each ($k; [wr shadow; wr strikethrough; wr superscript or subscript; wr capital case; wr emphasis mark; wr tate chu yoko; wr character spacing; wr keep with next; wr keep lines; \
		wr bullet; wr left border; wr right border; wr top border; wr bottom border; wr inside top border; wr inside bottom border])
		WR SET STYLESHEET TEXT PROP(This.ref; $style; $k; 0; 1)
		This._check("WR SET STYLESHEET TEXT PROP")
	End for each 
	For each ($k; [wr left margin; wr first indent; wr right margin])
		WR SET STYLESHEET TEXT PROP(This.ref; $style; $k; WR Get text property(This.ref; $k; $same); 1)
		This._check("WR SET STYLESHEET TEXT PROP")
	End for each 
	For each ($k; [wr highlight color; wr text back color; wr border back color])
		WR SET STYLESHEET TEXT PROP(This.ref; $style; $k; -1; 1)
		This._check("WR SET STYLESHEET TEXT PROP")
	End for each 
	
Function _fill($item : Object)
	var $frame; $n; $k; $table; $field; $type; $date; $time : Integer
	var $name; $format : Text
	var $value : Variant
	For each ($frame; [0; 1; 2; 3; 4; 5; 6])
		WR SET FRAME(This.ref; $frame)
		If (WR Error number(This.ref)=0) && (WR Get frame(This.ref)=$frame)
			$n:=WR Count(This.ref; wr nb objects)
			For ($k; $n; 1; -1)  // from the end: a replaced reference is no longer counted
				WR SELECT(This.ref; 1; $k)
				WR GET REFERENCE(This.ref; $table; $field; $name; $type; $format; $date; $time)
				If (WR Error number(This.ref)=0)
					If ($type=1)
						$name:=Field name($table; $field)
					End if 
					$value:=This._path($item; $name)
					If ($value#Null)
						WR INSERT TEXT(This.ref; This._shown($value; $format))
						This._check("WR INSERT TEXT")
					End if 
				End if 
			End for 
		End if 
	End for each 
	WR SET FRAME(This.ref; 0)
	
Function _path($item : Variant; $path : Text) : Variant
	var $value : Variant
	var $name : Text
	If (Value type($item)#Is object)
		return Null
	End if 
	If ($item[$path]#Null)
		return $item[$path]
	End if 
	$value:=$item
	For each ($name; Split string($path; "."))
		If (Value type($value)#Is object)
			return Null
		End if 
		$value:=$value[$name]
	End for each 
	return $value
	
Function _shown($value : Variant; $format : Text) : Text
	Case of 
		: ($value=Null)
			return ""
		: (Value type($value)=Is text)
			return $value
		: ($format="") | (Value type($value)=Is Boolean)
			return String($value)
		Else 
			return String($value; $format)
	End case 
	
Function _margin($frame : Integer; $text : Text) : cs.Document
	var $parts : Collection
	var $i : Integer
	WR SET FRAME(This.ref; $frame)
	This._check("WR SET FRAME")
	WR SET SELECTION(This.ref; 0; MAXLONG)
	WR DELETE SELECTION(This.ref)
	$parts:=Split string($text; "{page}")
	For ($i; 0; $parts.length-1)
		If ($i>0)
			WR INSERT PAGE NUMBER(This.ref; 0; 0)
			This._check("WR INSERT PAGE NUMBER")
		End if 
		WR INSERT TEXT(This.ref; $parts[$i])
	End for 
	WR SET FRAME(This.ref; 0)
	return This
	
	// Puts the caret in an empty paragraph at the end, with the look of the style sheet Normal.
Function _newParagraph() : Integer
	var $n; $style : Integer
	$n:=This._length()
	WR SET SELECTION(This.ref; $n; $n)
	If (Not(This._fresh))
		WR INSERT TEXT(This.ref; Char(Carriage return))
		$n:=This._length()
		WR SET SELECTION(This.ref; $n; $n)
	End if 
	$style:=This._style("Normal")
	If ($style>0)
		WR APPLY STYLESHEET(This.ref; $style)
	End if 
	This._fresh:=False
	return $n
	
Function _style($name : Text) : Integer
	var $i; $apply; $protected : Integer
	var $other; $key : Text
	For ($i; 1; WR Count(This.ref; wr nb stylesheets))
		WR GET STYLESHEET INFO(This.ref; $i; $other; $apply; $protected; $key)
		If ($other=$name)
			return $i
		End if 
	End for 
	return 0
	
	// The position after the last character.
Function _length() : Integer
	var $first; $last; $f; $l : Integer
	WR GET SELECTION(This.ref; $f; $l)
	WR SET SELECTION(This.ref; MAXLONG; MAXLONG)
	WR GET SELECTION(This.ref; $first; $last)
	WR SET SELECTION(This.ref; $f; $l)
	return $last
	
	// Points in the unit of the document.
Function _points() : Real
	Case of 
		: (WR Get doc property(This.ref; wr unit)=0)
			return 72/2.54
		: (WR Get doc property(This.ref; wr unit)=1)
			return 72
		: (WR Get doc property(This.ref; wr unit)=3)
			return 72/25.4
	End case 
	return 1
	
Function _check($command : Text)
	var $error : Integer
	$error:=WR Error number(This.ref)
	If ($error#0)
		This._throw($error; $command+": "+WR Error text($error))
	End if 
	
Function _throw($code : Integer; $message : Text)
	throw($code; $message)
	
Function _plugin()
	ARRAY LONGINT($numbers; 0)
	ARRAY TEXT($names; 0)
	PLUGIN LIST($numbers; $names)
	If (Find in array($names; "4D Write")<0) & (Find in array($names; "Write")<0)
		throw(1; "WriteKit needs the 4D Write plug-in (Write.bundle) in the Plugins folder.")
	End if 
