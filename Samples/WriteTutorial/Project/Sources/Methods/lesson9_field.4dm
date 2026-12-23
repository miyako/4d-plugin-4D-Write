//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The whole document fits in a BLOB field or an object attribute.
var $client : cs.ClientsEntity
lesson2_styles($doc)
$client:=ds.Clients.all().first()
$client.letter_:=$doc.toBlob()
If (Not($client.save().success))
	return "The record is in use"
End if 
$doc.clear()
$doc.fromBlob($client.letter_)
return Substring($doc.text; 1; 13)+", from the record. A field called like the area, with an underscore, is saved with its record by itself."
