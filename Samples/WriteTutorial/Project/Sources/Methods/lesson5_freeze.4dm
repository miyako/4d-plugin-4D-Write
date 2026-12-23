//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Freezing makes the values ordinary text, so that a letter you keep never changes.
lesson5_fields($doc)
WR EXECUTE COMMAND($doc.ref; wr cmd freeze all references)
return String(WR Count($doc.ref; wr nb objects))+" references left: "+$doc.text
