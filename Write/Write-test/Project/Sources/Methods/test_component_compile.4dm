//%attributes = {"invisible":true}
// WriteKit compiles for every processor, with this project's plugin.
var $root : 4D.Folder
var $status; $e : Object
var $plugins; $plugin : 4D.Folder
$root:=test_folder.parent.folder("Component/WriteKit")
$plugins:=$root.folder("Plugins")
If ($plugins.exists)
	$plugins.delete(Delete with contents)
End if 
$plugins.create()
For each ($plugin; test_folder.folder("Write-test/Plugins").folders())
	$plugin.copyTo($plugins)
End for each 
$status:=Compile project($root.folder("Project").file("WriteKit.4DProject"); {targets: Is macOS ? ["x86_64_generic"; "arm64_macOS_lib"] : ["x86_64_generic"]})
For each ($e; $status.errors)
	LOG EVENT(Into system standard outputs; ($e.isError ? "FAIL " : "warning ")+String($e.code.path)+" "+String($e.lineInFile)+": "+$e.message+"\n")
End for each 
LOG EVENT(Into system standard outputs; ($status.success ? "PASS\n" : "FAIL\n"))
