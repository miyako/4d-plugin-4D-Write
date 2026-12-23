//%attributes = {"invisible":true}
var $area; $style; $same : Integer
$area:=WR New offscreen area
WR INSERT TEXT($area; "Chapter one")
$style:=WR Create stylesheet($area; "Chapter"; 1; "C")  // 1: for paragraphs. Ctrl or Command, Shift and C
WR SET STYLESHEET TEXT PROP($area; $style; wr font size; 18; 1)
WR SET STYLESHEET TEXT PROP($area; $style; wr justification; wr centered; 1)
WR SET STYLESHEET TEXT PROP($area; $style; wr outline level; 1; 1)  // for the table of contents
WR SET SELECTION($area; 0; 0)
WR APPLY STYLESHEET($area; $style)
check(WR Get text property($area; wr font size; $same)=18; "size "+String(WR Get text property($area; wr font size; $same)))  // manual:hide
check(WR Get text property($area; wr justification; $same)=1; "centered")  // manual:hide
WR DELETE OFFSCREEN AREA($area)
