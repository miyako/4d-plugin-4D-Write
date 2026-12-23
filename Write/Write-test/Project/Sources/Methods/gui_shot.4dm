//%attributes = {"invisible":true}
#DECLARE($name : Text)
var $picture : Picture
FORM SCREENSHOT($picture)
WRITE PICTURE FILE(Get 4D folder(Logs folder)+$name+".png"; $picture; ".png")
