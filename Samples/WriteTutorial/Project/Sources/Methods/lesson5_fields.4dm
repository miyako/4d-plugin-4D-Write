//%attributes = {}
#DECLARE($doc : cs.Write.Document) : Text
// The fields show the current record.
$doc.clear()
READ ONLY([Clients])  // so that nobody waits for this record
ALL RECORDS([Clients])
ORDER BY([Clients]; [Clients]name; >)
$doc.paragraph("").field(->[Clients]contact)
$doc.paragraph("").field(->[Clients]name)
$doc.paragraph("").field(->[Clients]city).space(0; 24)
$doc.paragraph("Dear ").field(->[Clients]contact).text(",").space(0; 8)
$doc.paragraph("Our books show a balance of ").field(->[Clients]balance; "###,##0.00").text(". Please pay by ").field(->[Clients]due).text(".")
$doc.compute()
WR EXECUTE COMMAND($doc.ref; wr cmd view references)  // shows names or values
WR EXECUTE COMMAND($doc.ref; wr cmd view references)
return String(WR Count($doc.ref; wr nb objects))+" references, for "+[Clients]name
