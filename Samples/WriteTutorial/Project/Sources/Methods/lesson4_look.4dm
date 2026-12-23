//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $table : cs.Write.Table
var $c; $r : Integer
$doc.clear()
$table:=$doc.table(5; 3)
$table.headerRows(1).width(1; 220).width(2; 90).width(3; 90)
For ($c; 1; 3)
	$table.cell(1; $c).text(["Boat"; "Berth"; "Paid"][$c-1]).bold().color("#FFFFFF").fill("#1F6FB4").align("center"; "middle")
End for 
For ($r; 2; 5)
	$table.cell($r; 1).text(["Marlin"; "Petrel"; "Sandpiper"; "Tern"][$r-2])
	$table.cell($r; 2).text("B"+String($r*3)).align("center")
	$table.cell($r; 3).text(["yes"; "no"; "yes"; "yes"][$r-2]).align("center")
	If ($r%2=1)
		For ($c; 1; 3)
			$table.cell($r; $c).fill("#EEF4FB")
		End for 
	End if 
End for 
return $table.cell(4; 1).value
