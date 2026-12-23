//%attributes = {"invisible":true}
var $area : Integer
$area:=WR New offscreen area  // manual:hide
WR ON EVENT($area; wr on key; "sample_event")
check(WR Get on event method($area; wr on key)="sample_event"; "event method")  // manual:hide
check(sample_event($area; 1; 0; 0; wr on key; 65)=1; "stopped")  // manual:hide
check(WR Get text($area; 0; 10)="a"; WR Get text($area; 0; 10))  // manual:hide
WR DELETE OFFSCREEN AREA($area)  // manual:hide
