//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $picture : Picture
$doc.clear()
READ PICTURE FILE(File("/RESOURCES/boat.png").platformPath; $picture)
$doc.paragraph("A picture in the text ").picture($picture; 60).text(" moves with the words.")
$doc.paragraph("A picture on the page stays where you put it.").space(20; 0)
WR SET DOC PROPERTY($doc.ref; wr unit; 2)
WR INSERT PICTURE($doc.ref; $picture; 1; 320; 200; 0; 0)  // on this page, 320 and 200 points from its corner
WR SET SELECTION($doc.ref; 0; 0)
return String(WR Count($doc.ref; wr nb pictures in text flow))+" in the text, "+String(WR Count($doc.ref; wr nb pictures in page))+" on the page"
