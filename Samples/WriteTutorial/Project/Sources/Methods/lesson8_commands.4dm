//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The method runs when someone chooses a command. This one saves in the record.
lesson2_styles($doc)
WR ON COMMAND($doc.ref; "tutorial_command")
return "Choose File > Save. "+WR Get on command method($doc.ref)+" runs instead."
