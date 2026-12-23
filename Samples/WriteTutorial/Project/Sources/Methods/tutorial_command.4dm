//%attributes = {}
// Save in lesson 8. Other commands go on as usual.
#DECLARE($area : Integer; $command : Integer)
var $client : cs.ClientsEntity
If ($command=wr cmd save)
	$client:=ds.Clients.all().first()
	$client.letter_:=4D.Blob.new(WR Area to blob($area; 1))
	$client.save()
	WR SET AREA PROPERTY($area; wr modified; 0)
Else 
	WR EXECUTE COMMAND($area; $command)
End if 
