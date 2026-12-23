//%attributes = {}
// Text to fill pages with. Also an expression in lesson 10.
#DECLARE($shelf : Integer) : Text
return ["Tide tables for the whole coast, and the notebooks of three harbor masters. The oldest is from a winter when the bay froze and people walked to the lighthouse."; \
	"Novels that begin with a journey. Some end at sea, some in a kitchen, and one in a railway station where nobody has bought a ticket for years."; \
	"Maps on paper, folded many times. Please unfold them on the large table, and ask at the desk if a corner tears."; \
	"Cookery, with a drawer of recipes that readers wrote by hand. Take one home and leave one of yours."; \
	"Birds, shells and stones. The small lamp helps with the fine print, and the magnifying glass is tied to the shelf."; \
	"Picture books at a height that suits the readers. Grown-ups may sit on the floor."][Mod($shelf-1; 6)]
