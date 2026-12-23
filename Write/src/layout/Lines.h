// Lines of one paragraph. Private to layout/.
#pragma once
#include "Layout.h"

namespace wr {

struct Para {                                     // a paragraph ready to be broken into lines
    ParagraphPtr p;
    ShapedPtr shaped;
    Props props;                                  // with the defaults of the document
    double left = 0, right = 0, indent = 0, before = 0, after = 0;
    double padTop = 0, padBottom = 0;             // borders
    ShapedPtr label;
    double defaultTab = 36, grid = 0;
    bool hyphenate = false;
    bool hang = false;                            // full stops and commas may stand beyond the edge
    Writing writing = Writing::horizontal;
    std::int32_t start = 0;
    std::uint8_t story = 0;
    bool boxed() const;
    bool on(int id) const { return props.get(id) != 0; }
};
struct Broken { std::int32_t c1 = 0; double width = 0; std::vector<float> tabs; bool hyphen = false, hang = false, wrapped = false; Cluster::Kind end = Cluster::text; bool done = false; };
Broken breakLine(const Para&, std::int32_t c0, double room, double fromMargin);
void measure(const Para&, LineBox&, double above = 0);     // height, baseline, caret. above: empty space at the end of the line before
LineBox nextLine(const Para&, std::int32_t c0, double u0, double u1, bool first, Broken& out, double above = 0);        // between two edges; v is 0
double borderWidth(std::int32_t style);

}  // namespace wr
