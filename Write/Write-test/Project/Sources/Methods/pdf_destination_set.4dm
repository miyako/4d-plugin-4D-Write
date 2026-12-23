//%attributes = {"invisible":true}
// Points 4D's print settings at a PDF file: on macOS the PDF file destination (3), on Windows
// (where 4D refuses 3) the Microsoft Print to PDF printer with the file destination (2).
// Returns the previous settings for pdf_destination_restore; .ok is true when printing now
// writes a PDF to $pdf.
#DECLARE($pdf : Text) : Object
var $saved : Object
var $destination; $check : Integer
var $previous; $checkPath : Text
GET PRINT OPTION(Destination option; $destination; $previous)
$saved:=New object("pdf"; $pdf; "destination"; $destination; "path"; $previous; "printer"; Get current printer; "ok"; False)
If (Is Windows)
	ARRAY TEXT($printers; 0)
	PRINTERS LIST($printers)
	If (Find in array($printers; "Microsoft Print to PDF")>0)
		SET CURRENT PRINTER("Microsoft Print to PDF")
		SET PRINT OPTION(Destination option; 2; $pdf)
		GET PRINT OPTION(Destination option; $check; $checkPath)
		$saved.ok:=($check=2) & (Get current printer="Microsoft Print to PDF")
	End if
Else
	SET PRINT OPTION(Destination option; 3; $pdf)
	GET PRINT OPTION(Destination option; $check; $checkPath)
	$saved.ok:=($check=3)
End if
$saved.destinationSet:=$check
return $saved
