//%attributes = {"invisible":true}
// Writes a test's result to Logs/<name>.json.
#DECLARE($name : Text; $result : Object)
Folder(fk logs folder).file($name+".json").setText(JSON Stringify($result; *))
