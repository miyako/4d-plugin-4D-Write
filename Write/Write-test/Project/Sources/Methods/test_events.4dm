//%attributes = {"invisible":true}
// Methods that the plugin calls.
var writeEvents : Collection
var $a : Integer
writeEvents:=[]
$a:=WR New offscreen area
WR ON EVENT($a; -1; "write_on_event")
check(WR Get on event method($a; 0)="write_on_event"; "method name "+WR Get on event method($a; 0))
WR ON ERROR("write_on_error")
check(WR Get on error method="write_on_error"; "error method")
WR SET FRAME($a; 12)
check((writeEvents.length=1) && (writeEvents[0][2]=1091) && (writeEvents[0][3]#""); JSON Stringify(writeEvents))
WR ON ERROR("")
WR SET FRAME($a; 12)
check(writeEvents.length=1; "no method any more")
WR DELETE OFFSCREEN AREA($a)
