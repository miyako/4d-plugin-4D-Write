//%attributes = {"invisible":true}
// WriteKit: the example of the manual, tables, sections, merge, files, thrown errors.
var $doc; $one : cs.Write.Document
var $table : cs.Write.Table
var $p : cs.Write.Paragraph
var $run : cs.Write.Run
var $c : Collection
var $f : 4D.File
var $folder : 4D.Folder
var $text : Text
var $error : Integer
$doc:=cs.Write.Document.new()
$doc.addStyle("Heading"; {font: "Georgia"; size: 18; bold: True; color: "#1F6FB4"; after: 6; level: 1})
$doc.section.margins(56).columns(1)
$p:=$doc.paragraph("請求書").style("Heading")
check($p.value="請求書"; $p.value)
check($p.get(wr font size)=18; "style "+String($p.get(wr font size)))
$p:=$doc.paragraph("Total: ")
check($p.get(wr font size)#18; "a new paragraph has its own look")
$run:=$p.run("12.50").bold().color("#C00000")
check($run.value="12.50"; $run.value)
check($run.get(wr bold)=1; "bold run")
$p.text(" due").align("right")
check($p.value="Total: 12.50 due"; $p.value)
$run:=$p.run("!")
check($run.get(wr bold)=0; "a run keeps its own look only")
check($run.get(wr text color)=0; "colour "+String($run.get(wr text color)))
$p.space(28.35; 0)
check(Abs($p.get(wr space before)-1)<0.01; "points to cm "+String($p.get(wr space before)))
$table:=$doc.table(3; 2)
$table.cell(1; 1).text("品目").bold().fill("#EEF4FB")
$table.cell(1; 2).text("Price").align("right"; "middle")
$table.fill([{name: "Pen"; price: 1.5}; {name: "Paper"; price: 12}]; ["name"; {path: "price"; format: "###,##0.00"; align: "right"}]; 2)
check($table.cell(1; 1).value="品目"; "cell 1,1 "+$table.cell(1; 1).value)
check($table.cell(3; 1).value="Paper"; "cell 3,1 "+$table.cell(3; 1).value)
check($table.cell(3; 2).value=String(12; "###,##0.00"); "cell 3,2 "+$table.cell(3; 2).value)
check(WR Count($doc.ref; wr nb tables)=1; "one table")
$p:=$doc.paragraph("After the table").footnote("A note")
check(WR Count($doc.ref; wr nb footnotes)=1; "footnote")
$doc.newSection("page").writingMode("vertical-rl")
$doc.paragraph("縦書き").ruby("たてがき")
check($doc.section.number=2; "section "+String($doc.section.number))
check($doc.section.get(wr section writing mode)=1; "vertical")
$doc.header("Report").footer("Page {page}")
check($doc.pages>=2; "pages "+String($doc.pages))
$text:=$doc.text
$f:=Folder(Temporary folder; fk platform path).file(Generate UUID+" 書.docx")
$doc.save($f)
$one:=cs.Write.Document.new($f)
check(Position("Paper"; $one.text)>0; "opened "+$one.text)
check(WR Count($one.ref; wr nb sections)=2; "sections of the file")
$f.delete()
$one.fromBlob($doc.toBlob())
check($one.text=$text; "blob")
$one.close()
$doc.clear()
check($doc.text=""; "clear")
$table:=$doc.table(2; 2)
$table.cell(1; 1).text("a").fill("#FFFFFF")
$table.cell(2; 2).text("d")
check($table.cell(2; 2).value="d"; "a table at the start")
$doc.compute()
$doc.close()
$doc:=cs.Write.Document.new()
$p:=$doc.paragraph("").expression("write_value(4)")
WR EXECUTE COMMAND($doc.ref; wr cmd freeze all references)
check($doc.text="Value 4"; "a method of this project, from the component: "+$doc.text)
$doc.close()
// Merge
$doc:=cs.Write.Document.new()
$doc.paragraph("Dear ").expression("customer.name").text(", you owe ").expression("total"; "###,##0.00").text(".")
$c:=$doc.merge([{customer: {name: "Ada 花"}; total: 1234.5}; {customer: {name: "Bob"}; total: 7}])
check($c.length=2; "two documents")
check($c[0].text=("Dear Ada 花, you owe "+String(1234.5; "###,##0.00")+"."); $c[0].text)
check($c[1].text=("Dear Bob, you owe "+String(7; "###,##0.00")+"."); $c[1].text)
$c[0].close()
$c[1].close()
$folder:=Folder(Temporary folder; fk platform path).folder(Generate UUID)
$folder.create()
$doc.merge([{id: "a"; total: 1}; {id: "b"; total: 2}]; {folder: $folder; name: "id"})
check($folder.files().length=2; "two files")
check($folder.file("a.pdf").size>1000; "PDF")
$folder.delete(Delete with contents)
// Errors are thrown, with the code of the command
Try
	$doc.paragraph("x").style("Missing")
Catch
	$error:=Last errors[0].errCode
End try
check($error=1078; "thrown "+String($error))
$error:=0
Try
	$doc.open(File("/PACKAGE/missing.docx"))
Catch
	$error:=Last errors[0].errCode
End try
check($error#0; "file error "+String($error))
$doc.close()
