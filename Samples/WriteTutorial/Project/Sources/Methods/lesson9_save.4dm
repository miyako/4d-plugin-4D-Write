//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $extension : Text
lesson2_styles($doc)
For each ($extension; [".4ww"; ".docx"; ".html"; ".rtf"; ".txt"; ".pdf"])
	$doc.save(tutorial_output().file("library"+$extension))
End for each 
return "6 files in the folder Output"
