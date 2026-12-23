// A table. Fill it through its cells, or with a collection.
//   $table:=$doc.table(3; 2)
//   $table.fill($items; ["name"; "price"])
property doc : cs.Document
property first : Integer
property rows : Integer
property columns : Integer
property _lengths : Collection

Class constructor($doc : cs.Document; $first : Integer; $rows : Integer; $columns : Integer)
	This.doc:=$doc
	This.first:=$first
	This.rows:=$rows
	This.columns:=$columns
	This._lengths:=[].resize($rows*$columns; 0)
	
Function cell($row : Integer; $column : Integer) : cs.Cell
	If (($row<1) | ($row>This.rows) | ($column<1) | ($column>This.columns))
		This.doc._throw(1; "The table has no cell "+String($row)+", "+String($column))
		$row:=1
		$column:=1
	End if 
	return cs.Cell.new(This; $row; $column)
	
	// Writes a value of each element, one row for each, from $row (1 when it is missing).
	// $paths: names of attributes, or {path; format; align}.
Function fill($items : Collection; $paths : Collection; $row : Integer) : cs.Table
	var $item; $p : Variant
	var $r; $c : Integer
	var $cell : cs.Cell
	$r:=$row=0 ? 1 : $row
	For each ($item; $items) While ($r<=This.rows)
		$c:=1
		For each ($p; $paths)
			$cell:=This.cell($r; $c)
			If (Value type($p)=Is object)
				$cell.text(This.doc._shown(This.doc._path($item; $p.path); String($p.format)))
				If ($p.align#Null)
					$cell.align($p.align)
				End if 
			Else 
				$cell.text(This.doc._shown(This.doc._path($item; $p); ""))
			End if 
			$c+=1
		End for each 
		$r+=1
	End for each 
	return This
	
	// The width of a column, in points.
Function width($column : Integer; $points : Real) : cs.Table
	This.cell(1; $column).property(wr table column width; $points/This.doc._points())
	return This
	
	// The first $rows rows are repeated on every page.
Function headerRows($rows : Integer) : cs.Table
	This.cell(1; 1).property(wr table header rows; $rows)
	return This
	
	// The position of a cell in the document: every cell ends with one character.
Function _at($row : Integer; $column : Integer) : Integer
	var $k : Integer
	$k:=(($row-1)*This.columns)+$column-1
	return This.first+$k+($k=0 ? 0 : This._lengths.slice(0; $k).sum())
	
Function _length($row : Integer; $column : Integer) : Integer
	return This._lengths[(($row-1)*This.columns)+$column-1]
	
Function _grow($row : Integer; $column : Integer; $n : Integer)
	This._lengths[(($row-1)*This.columns)+$column-1]+=$n
