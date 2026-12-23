//%attributes = {}
// Creates the sample data on first run, or again with $reset. All names are invented.
#DECLARE($reset : Boolean)
var $client : cs.ClientsEntity
var $row : Collection
If ($reset)
	ds.Clients.all().drop()
End if 
If (ds.Clients.all().length=0)
	For each ($row; [["Harbor Books"; "Ravi Lund"; "2 Quay Street"; "Eastport"; 1250.5]; \
		["Blue Door Bakery"; "Mina Okada"; "14 Mill Lane"; "Weston"; 86.4]; \
		["Northlight Studio"; "Sam Carver"; "5 Hill Road"; "Eastport"; 430]])
		$client:=ds.Clients.new()
		$client.name:=$row[0]
		$client.contact:=$row[1]
		$client.street:=$row[2]
		$client.city:=$row[3]
		$client.balance:=$row[4]
		$client.due:=!2027-01-31!
		$client.save()
	End for each 
End if 
