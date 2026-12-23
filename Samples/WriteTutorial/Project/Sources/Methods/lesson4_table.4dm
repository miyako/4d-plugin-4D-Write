//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
var $items : Collection
var $table : cs.Write.Table
$items:=[{name: "Atlas of tides"; copies: 2; price: 34.5}; {name: "Knots and ropes"; copies: 5; price: 12}; {name: "Birds of the bay"; copies: 3; price: 18.9}]
$doc.clear()
$doc.paragraph("New books").bold().size(16).space(0; 6)
$table:=$doc.table($items.length+1; 3)
$table.cell(1; 1).text("Title")
$table.cell(1; 2).text("Copies")
$table.cell(1; 3).text("Price")
$table.fill($items; ["name"; {path: "copies"; align: "right"}; {path: "price"; format: "###,##0.00"; align: "right"}]; 2)
return $table.cell(3; 1).value
