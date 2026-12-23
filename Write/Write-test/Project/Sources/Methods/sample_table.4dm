//%attributes = {"invisible":true}
var $doc : cs.Write.Document
var $table : cs.Write.Table
$doc:=cs.Write.Document.new()
$table:=$doc.table(3; 2).headerRows(1)
$table.cell(1; 1).text("Item").bold().fill("#EEF4FB")
$table.cell(1; 2).text("Price").bold().fill("#EEF4FB").align("right"; "middle")
$table.fill([{name: "Pen"; price: 1.5}; {name: "Paper"; price: 12}]; ["name"; {path: "price"; format: "###,##0.00"; align: "right"}]; 2)
check($table.cell(3; 1).value="Paper"; $table.cell(3; 1).value)  // manual:hide
$doc.close()
