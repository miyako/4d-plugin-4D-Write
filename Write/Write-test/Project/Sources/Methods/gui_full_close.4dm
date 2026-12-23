//%attributes = {"invisible":true}
#DECLARE($area : Integer)
gui_shot("gui_full_1")
WR INSERT TEXT($area; "inside")
WR EXECUTE COMMAND($area; wr cmd goto full window)  // back to the form
