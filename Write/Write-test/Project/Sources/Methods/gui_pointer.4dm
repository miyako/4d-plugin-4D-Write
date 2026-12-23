//%attributes = {"invisible":true}
// Moves the pointer to a place in the form, in points.
#DECLARE($x : Integer; $y : Integer)
var $in; $out; $error : Text
CONVERT COORDINATES($x; $y; XY Current form; XY Screen)
If (Is macOS)
	LAUNCH EXTERNAL PROCESS("/usr/bin/osascript -l JavaScript -e 'ObjC.import(\"CoreGraphics\"); $.CGWarpMouseCursorPosition({x:"+String($x)+", y:"+String($y)+"})'"; $in; $out; $error)
Else 
	SET ENVIRONMENT VARIABLE("_4D_OPTION_HIDE_CONSOLE"; "true")
	LAUNCH EXTERNAL PROCESS("powershell -NoProfile -Command \"Add-Type -AssemblyName System.Windows.Forms; [Windows.Forms.Cursor]::Position=New-Object Drawing.Point("+String($x)+","+String($y)+")\""; $in; $out; $error)
End if 
