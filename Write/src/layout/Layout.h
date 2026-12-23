// Pages of a document. A layout is immutable; the next one takes over the pages that a change leaves alone (LAY-2).
// Lines are placed along two axes: u runs with the line, v from line to line. In horizontal writing these are x and
// y; in vertical writing u runs down the page, and v from its right edge (or its left one).
#pragma once
#include "typography/Typography.h"
#include <mutex>
#include <unordered_map>

namespace wr {

struct Piece { std::int32_t cluster; float u, advance; };                             // from the start of the line
struct LineBox {
    ParagraphPtr paragraph;
    ShapedPtr shaped;
    std::int32_t start = 0;                       // position of the paragraph in its story, as Page::shift leaves it
    std::int32_t from = 0, to = 0;                // characters of the paragraph
    std::int32_t c0 = 0, c1 = 0;                  // clusters
    std::uint8_t story = 0;                       // index in Page::stories
    Writing writing = Writing::horizontal;
    bool first = false, last = false;             // of the paragraph
    bool hyphen = false, hang = false, wrapped = false;                               // hang: the last mark is beyond the edge. wrapped: the paragraph goes on in the next line without a break
    bool repeat = false;                          // in a repeated table header
    double u = 0, v = 0, width = 0;               // where text starts, the top, the natural width
    double height = 0, baseline = 0;              // baseline: from v
    double ascent = 0, descent = 0;               // of the caret and the selection
    double below = 0;                             // empty space of the line spacing after the text, where the next line may put its ruby
    double box0 = 0, box1 = 0;                    // the extent of the text column that the line is in
    float space = 0, ideograph = 0;               // what justification adds
    std::vector<float> tabs;                      // the advance of each tab
    ShapedPtr label;                              // bullet or number, and where it starts
    double labelU = 0;
};
struct ParagraphBox { ParagraphPtr paragraph; Writing writing = Writing::horizontal; double u = 0, v = 0, width = 0, height = 0; bool first = true, last = true; };      // borders, background
struct CellBox { TablePtr table; std::int32_t row = 0, column = 0, start = 0; std::uint8_t story = 0; Writing writing = Writing::horizontal; double u = 0, v = 0, width = 0, height = 0; bool top = true, bottom = true; };
struct Mark { Writing writing = Writing::horizontal; double u0 = 0, v0 = 0, u1 = 0, v1 = 0; bool note = false; };      // column separators, the line above footnotes
struct Page {
    double width = 0, height = 0;
    std::int32_t section = 0, number = 1, numberFormat = 0;
    Writing writing = Writing::horizontal;
    bool first = false, right = true, blank = false;                                 // first: of its section
    Rect text;                                    // the area inside the margins, on the paper
    std::vector<StoryRef> stories;                // [0] the body
    std::vector<LineBox> lines;
    std::vector<ParagraphBox> boxes;
    std::vector<CellBox> cells;
    std::vector<Mark> marks;
    std::int32_t low = 0, high = 0;               // body positions on the page, before the shift
};
using PagePtr = std::shared_ptr<const Page>;

struct Checkpoint {                               // where a page starts
    std::int32_t section = 0, block = 0, offset = 0, position = 0, number = 1;
    bool clean = false, sectionStart = true;      // clean: composing may start here
    std::map<std::string, std::array<std::int32_t, 9>> counters;
    bool operator==(const Checkpoint&) const = default;
};

class Layout {
public:
    struct Ref { PagePtr page; std::int32_t shift = 0; Checkpoint at; };
    // values: overrides what references show, for merge. previous: may be null.
    static std::shared_ptr<const Layout> of(const Document&, bool references, const std::shared_ptr<const Layout>& previous = nullptr, const std::function<bool()>& stop = {});

    std::int32_t pages() const { return std::int32_t(refs_.size()); }
    const Page& page(std::int32_t i) const { return *refs_[std::size_t(i)].page; }
    std::int32_t shift(std::int32_t i) const { return refs_[std::size_t(i)].shift; }
    PagePtr bodyOf(std::int32_t i) const { return refs_[std::size_t(i)].page; }
    PagePtr margins(std::int32_t i) const;        // headers and footers, composed when asked for
    const Document& document() const { return document_; }
    bool references() const { return references_; }
    std::string pageText(std::int32_t i) const;   // its number as text

    struct Spot { std::int32_t page = -1; bool margin = false; std::int32_t line = -1; };
    struct Caret { std::int32_t page = -1; Rect rect; bool vertical = false; };
    struct Hit { std::int32_t page = 0; StoryRef story; std::int32_t position = 0; bool lineEnd = false; bool onText = false; std::int32_t object = -1; };      // object: position of the one under the point
    const LineBox& line(const Spot& s) const { return s.margin ? margins(s.page)->lines[std::size_t(s.line)] : page(s.page).lines[std::size_t(s.line)]; }
    std::int32_t startOf(const Spot& s) const { const LineBox& l = line(s); return l.start + (s.margin || l.story ? 0 : shift(s.page)); }
    // lineEnd: at a wrap, the end of the upper line instead of the start of the lower one. near: the page a header is wanted on.
    Spot find(const StoryRef&, std::int32_t position, bool lineEnd = false, std::int32_t near = -1) const;
    Caret caret(const StoryRef&, std::int32_t position, bool lineEnd = false, std::int32_t near = -1) const;
    Caret caretOn(const Spot&, std::int32_t offset) const;
    Hit hit(std::int32_t page, Point, const StoryRef* only = nullptr) const;
    std::int32_t offsetAt(const LineBox&, double u, bool& end) const;                 // the caret stop nearest to u, in the paragraph
    std::vector<std::pair<std::int32_t, Rect>> rects(const StoryRef&, Range, std::int32_t firstPage = 0, std::int32_t lastPage = 1 << 30) const;
    std::int32_t lineCount() const;               // of the body
    const StoryRef& storyOf(const Spot& s) const { const Page& p = s.margin ? *margins(s.page) : page(s.page); return p.stories[line(s).story]; }

    static std::vector<Piece> arrange(const LineBox&);          // in visual order
    static std::vector<float> stops(const LineBox&);            // u of every position from..to, from the start of the line
    static Rect physical(Writing, double pageWidth, double u, double v, double width, double height);
    static void logical(Writing, double pageWidth, Point, double& u, double& v);
    struct Shapes;
private:
    friend class Composer;
    Document document_;
    bool references_ = false;
    std::vector<Ref> refs_;
    std::shared_ptr<Shapes> shapes_;
    std::shared_ptr<const std::unordered_map<std::string, std::string>> notes_;       // marks of footnotes
    std::string toc_;
    mutable std::mutex lock_;
    mutable std::unordered_map<std::int32_t, PagePtr> margins_;
};
using LayoutPtr = std::shared_ptr<const Layout>;
bool showsPicture(const Document&, const Page&, const PagePicture&);                    // on this page (PIC-11)
double blocksHeight(const Document&, const Blocks&, double width);                    // for previews and tests

}  // namespace wr
