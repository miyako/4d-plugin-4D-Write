//%attributes = {"invisible":true}
// Restores the print settings saved by pdf_destination_set.
#DECLARE($saved : Object)
SET PRINT OPTION(Destination option; $saved.destination; $saved.path)
If (Is Windows) & (String($saved.printer)#"")
	SET CURRENT PRINTER($saved.printer)
End if
