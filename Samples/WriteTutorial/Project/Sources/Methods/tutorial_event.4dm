//%attributes = {}
// The events of lesson 8. 1 refuses the key.
#DECLARE($area : Integer; $event : Integer; $a3 : Integer; $a4 : Integer; $a5 : Integer; $key : Integer) : Integer
Case of 
	: ($event=wr on key)
		return (($key>=48) & ($key<=57)) ? 1 : 0
	: ($event=wr on content change)
		SET WINDOW TITLE(String(WR Count($area; wr nb words))+" words"; Current form window)
End case 
return 0
