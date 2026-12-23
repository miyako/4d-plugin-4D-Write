//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The method gets the area and the event. 1 as its result refuses a key.
$doc.clear()
$doc.paragraph("Type here. Digits are refused, and the window title counts the words.")
WR ON EVENT($doc.ref; wr on key; "tutorial_event")
WR ON EVENT($doc.ref; wr on content change; "tutorial_event")
return "Calls "+WR Get on event method($doc.ref; wr on key)
