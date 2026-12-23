//%attributes = {"invisible":true}
// The method for the event wr on key: capitals become small letters.
#DECLARE($area : Integer; $shift : Integer; $alt : Integer; $ctrl : Integer; $event : Integer; $code : Integer) : Integer
If (($event=wr on key) & ($code>=65) & ($code<=90))
	WR INSERT TEXT($area; Lowercase(Char($code)))
	return 1  // the area does not type the key itself
End if 
return 0
