//%attributes = {"invisible":true}
// The area "letter" keeps its document in the field letter_ of the form's table.
var letter : Integer
var record : Object
record:=New object("adding"; True; "values"; New collection)
FORM SET INPUT([Letters]; "input")
ADD RECORD([Letters]; *)
record.records:=Records in table([Letters])
ADD RECORD([Letters]; *)
record.adding:=False
ALL RECORDS([Letters])
ORDER BY([Letters]; [Letters]ID; >)
MODIFY RECORD([Letters]; *)
record.size:=BLOB size([Letters]letter_)
gui_result("gui_record"; record)
