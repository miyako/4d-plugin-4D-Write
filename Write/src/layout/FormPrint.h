// A document in an area that 4D prints with a form (PRN-6): no paper and no margins, all of the text at the width of the area.
#pragma once
#include "Layout.h"

namespace wr {

struct FormPages {                                // from the top of the area down
    struct Part { std::int32_t page = 0; double top = 0, height = 0; };                // the page of the layout, and how much of it is used
    LayoutPtr layout;
    std::vector<Part> parts;
    double height = 0;
};
// Horizontal text grows downwards. Vertical text keeps the height of the area for its columns: what does not fit in the
// width goes on in another block of that height below. A picture on a page keeps its distance from the text that its page
// starts with; one that is on every page is there once. Headers, footers and page breaks belong to paper.
FormPages formPages(const Document&, double width, double height);

}  // namespace wr
