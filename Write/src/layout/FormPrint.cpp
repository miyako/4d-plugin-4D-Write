#include "FormPrint.h"
#include <algorithm>
#include <cmath>

namespace wr {

namespace {
constexpr double kLongest = 14400;                // the longest page that PDF has
struct Placed { const PagePicture* picture; std::int32_t position; double u, y; };      // u: from the left of the text, or from its right in vertical-rl
}

FormPages formPages(const Document& source, double width, double height) {
    width = std::max(20.0, width);
    height = std::clamp(height, 20.0, kLongest);
    std::vector<std::vector<Placed>> groups;      // of each page with pictures
    if (!source.pictures.empty()) {
        auto l = Layout::of(source, false);
        std::vector<bool> done(source.pictures.size(), false);
        for (std::int32_t i = 0; i < l->pages(); ++i) {
            const Page& p = l->page(i);
            std::vector<Placed> here;
            for (std::size_t k = 0; k < done.size(); ++k) if (const PagePicture& x = source.pictures[k]; !done[k] && showsPicture(source, p, x)) {
                done[k] = true;
                here.push_back({&x, p.low > p.high ? 0 : p.low + l->shift(i), p.writing == Writing::verticalRl ? p.text.right() - x.x - x.width : x.x - p.text.x, x.y - p.text.y});
            }
            if (!here.empty()) groups.push_back(std::move(here));
        }
    }
    Document d = source;
    d.pictures.clear();
    d.settings.firstPage = 1;                     // a picture is on the page with its number
    const double beyond = d.settings.hanging ? std::max(12.0, d.settings.defaults.get(prop::size)) : 0;           // room for punctuation that hangs
    for (std::size_t i = 0; i < d.sections.size(); ++i) {
        Section& s = mutableSection(d, std::int32_t(i));
        const bool vertical = s.writing != Writing::horizontal;
        PageSetup q;
        q.width = width;
        q.height = vertical ? height : kLongest;
        q.top = q.bottom = q.left = q.right = q.headerTop = q.headerBottom = q.footerTop = q.footerBottom = 0;
        (vertical ? q.bottom : q.right) = std::min(beyond, (vertical ? height : width) / 4);
        s.page = q;
        s.columns = 1;
        s.start = 1;
        s.firstNumber.reset();
        for (std::size_t k = 1; k < s.stories.size(); ++k) s.stories[k] = {};
    }
    auto breaks = [&] {                           // a page break is only the end of a line here
        for (std::size_t i = 0; i < d.sections.size(); ++i) for (auto& b : mutableSection(d, std::int32_t(i)).stories[0].items) if (auto* p = std::get_if<ParagraphPtr>(&b)) {
            const bool mark = (*p)->text.find_first_of(std::u16string{kPageBreak, kColumnBreak}) != std::u16string::npos, before = (*p)->props->get(prop::pageBreakBefore) != 0;
            if (!mark && !before) continue;
            auto q = std::make_shared<Paragraph>(**p);
            for (std::size_t k = 0; k < q->text.size(); ++k) if (char16_t& c = q->text[k]; c == kPageBreak || c == kColumnBreak) c = k + 1 == q->text.size() ? u'\u200B' : kLineBreak;
            if (before) { Props x = *q->props; x.set(prop::pageBreakBefore, 0); q->props = share(std::move(x)); }
            *p = std::move(q);
        }
    };
    breaks();
    FormPages out;
    out.layout = Layout::of(d, false);
    double room = 0;                              // above the text, for a picture that was above it on the paper
    if (!groups.empty() && out.layout->page(0).writing == Writing::horizontal) for (const Placed& x : groups[0]) if (x.position <= 0) room = std::max(room, -x.y);
    if (room > 0) { mutableSection(d, 0).page.top = std::min(room, kLongest / 2); out.layout = Layout::of(d, false); }
    // One page after the other: a picture that the text goes around moves the places of those on later pages.
    for (const auto& group : groups) {
        for (const Placed& x : group) {
            auto s = out.layout->find({}, x.position);
            if (s.page < 0 || s.line < 0) continue;
            const Page& p = out.layout->page(s.page);
            const LineBox& line = out.layout->line(s);
            PagePicture q = *x.picture;
            if (q.width > width) { q.height *= width / q.width; q.width = width; }
            if (p.writing != Writing::horizontal && q.height > height) { q.width *= height / q.height; q.height = height; }
            const double across = p.writing == Writing::verticalRl ? p.width - q.width - x.u - line.v : p.writing == Writing::verticalLr ? line.v + x.u : x.u;
            q.x = std::clamp(across, 0.0, std::max(0.0, p.width - q.width));
            q.y = std::clamp(p.writing == Writing::horizontal ? line.v + x.y : x.y, 0.0, std::max(0.0, p.height - q.height));
            q.page = p.number;
            d.pictures.push_back(std::move(q));
        }
        out.layout = Layout::of(d, false);
    }
    auto used = [&](const Page& p, bool notes) {
        double low = 12;
        for (const LineBox& l : p.lines) if (notes || l.story == 0) low = std::max(low, l.v + l.height);
        for (const ParagraphBox& b : p.boxes) low = std::max(low, b.v + b.height);
        for (const CellBox& c : p.cells) low = std::max(low, c.v + c.height);
        for (const PagePicture& x : d.pictures) if (showsPicture(d, p, x)) low = std::max(low, x.y + x.height);
        return std::ceil(low) + 1;
    };
    bool again = false;                           // footnotes stand at the end of the page, so the page ends after the text
    for (std::int32_t i = 0; i < out.layout->pages(); ++i) {
        const Page& p = out.layout->page(i);
        double top = p.height;
        for (const Mark& m : p.marks) if (m.note) top = std::min(top, m.v0);
        const double full = used(p, false) + 12 + p.height - top;
        if (p.writing != Writing::horizontal || top >= p.height || full >= p.height) continue;
        const std::int32_t last = i + 1 < out.layout->pages() ? out.layout->page(i + 1).section - 1 : std::int32_t(d.sections.size()) - 1;
        for (std::int32_t k = p.section; k <= last; ++k) mutableSection(d, k).page.height = full;
        again = true;
    }
    if (again) out.layout = Layout::of(d, false);
    for (std::int32_t i = 0; i < out.layout->pages(); ++i) {
        const Page& p = out.layout->page(i);
        double low = 12;
        if (p.writing != Writing::horizontal) low = p.height;
        else low = std::min(p.height, used(p, true));
        out.parts.push_back({i, out.height, low});
        out.height += low;
    }
    return out;
}

}  // namespace wr
