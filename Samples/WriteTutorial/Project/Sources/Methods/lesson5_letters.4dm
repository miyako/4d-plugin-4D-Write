//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// One document for each record of the selection, printed as one PDF file.
lesson5_fields($doc)
WR SET PRINT OPTION($doc.ref; wr destination option; 3; 0; tutorial_output().file("letters.pdf").platformPath)
WR PRINT MERGE($doc.ref; Table(->[Clients]); 0)
return String(Records in selection([Clients]))+" letters in Output/letters.pdf"
