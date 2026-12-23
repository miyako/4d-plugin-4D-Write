//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// Prints without a dialog. Here the paper is a PDF file: leave the first line out to use the printer.
lesson3_headers($doc)
WR SET PRINT OPTION($doc.ref; wr destination option; 3; 0; tutorial_output().file("printed.pdf").platformPath)
WR PRINT($doc.ref; 0; 1)
return WR Error number($doc.ref)=0 ? "Printed to Output/printed.pdf" : WR Error text(WR Error number($doc.ref))
