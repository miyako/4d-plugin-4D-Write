//%attributes = {}
// The folder lessons write their files to: Output, beside the Project folder.
#DECLARE() : 4D.Folder
var $folder : 4D.Folder
$folder:=Folder(Get 4D folder(Database folder); fk platform path).folder("Output")
$folder.create()
return $folder
