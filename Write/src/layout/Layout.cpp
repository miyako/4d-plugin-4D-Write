#include "Lines.h"
#include "core/Text.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace wr {

struct Layout::Shapes {
    struct Item { ParagraphPtr keep; ShapedPtr shaped; std::uint32_t used = 0; };
    std::unordered_map<std::string, Item> items;
    std::uint32_t round = 0;
    std::mutex lock;
};

namespace {

constexpr double kEndless = 1e7;
struct Item {                                     // a part of a flow that is not cut: a line, or rows of a table. v from its top
    double height = 0, after = 0;                 // after: space that is dropped at the end of a page
    std::vector<LineBox> lines;
    std::vector<ParagraphBox> boxes;
    std::vector<CellBox> cells;
    std::int32_t end = 0;                         // position after it
};
struct Flow { std::vector<Item> items; std::int32_t length = 0; double height() const { double h = 0; for (auto& i : items) h += i.height + i.after; return h; } };

void moveBy(Item& i, double u, double v) {
    for (LineBox& l : i.lines) { l.u += u; l.v += v; l.box0 += u; l.box1 += u; l.labelU += u; }
    for (ParagraphBox& b : i.boxes) { b.u += u; b.v += v; }
    for (CellBox& c : i.cells) { c.u += u; c.v += v; }
}
std::int32_t blocksLength(const Blocks& b) { Flat f(b); return f.length() + 1; }

char32_t bulletCharacter(std::int32_t code) {
    switch (code) {
        case 108: return 0x25CF; case 109: return 0x25CB; case 110: return 0x25A0; case 111: return 0x25A1; case 117: return 0x25C6; case 118: return 0x2756;
        case 167: return 0x25AA; case 168: return 0x25FB; case 183: return 0x2022; case 216: return 0x27A2; case 252: return 0x2713; case 251: return 0x2717; case 224: return 0x2192;
        default: return char32_t(code);
    }
}

}  // namespace

class Composer {
public:
    Composer(const Document& doc, bool references, Layout& into, const LayoutPtr& previous, const std::function<bool()>& stop) : d(doc), refs(references), out(into), prev(previous), cancelled(stop) {}
    const Document& d;
    bool refs;
    Layout& out;
    LayoutPtr prev;
    const std::function<bool()>& cancelled;
    std::int32_t pageCount = 1;
    bool usesCount = false, usesToc = false;

    // ---- paragraphs -------------------------------------------------------------------------------------------------------
    using Counters = std::map<std::string, std::array<std::int32_t, 9>>;
    ShapedPtr shapeOf(const ParagraphPtr& p, bool vertical, const std::string& pageNumber) {
        ShapeOptions o;
        o.vertical = vertical;
        o.references = refs;
        o.strict = d.settings.strictKinsoku;
        o.hyphenate = d.settings.hyphenation;
        static const std::set<std::int32_t> comma = {1036, 1031, 1034, 3082, 1040, 1043, 1046, 2070, 1053, 1030, 1044, 1035, 1045, 1029, 1038, 1049, 1055, 1032, 2060, 3084, 3079, 1027, 2067, 2068};
        o.decimal = comma.count(d.settings.language) ? u',' : u'.';
        std::string key;
        const Paragraph* raw = p.get();
        key.assign(reinterpret_cast<const char*>(&raw), sizeof raw);
        key += vertical ? 'v' : 'h';
        using K = Object::Kind;
        if (!p->objects.empty()) {
            o.value = [&](const Object& x) -> std::string {
                if (x.kind == K::pageNumber) return x.numberFormat ? numberText(std::atoi(pageNumber.c_str()), x.numberFormat) : pageNumber;
                if (x.kind == K::pageCount) { usesCount = true; return numberText(pageCount, x.numberFormat); }
                if (x.kind == K::toc) { usesToc = true; return out.toc_; }
                auto i = out.notes_->find(x.id);
                return i == out.notes_->end() ? "*" : i->second;
            };
            for (const ObjectPtr& x : p->objects) if (x->kind == K::pageNumber || x->kind == K::pageCount || x->kind == K::toc || x->kind == K::footnote) { key += '\1'; key += o.value(*x); }
        }
        auto& c = *out.shapes_;
        { std::lock_guard g(c.lock); if (auto i = c.items.find(key); i != c.items.end()) { i->second.used = c.round; return i->second.shaped; } }
        ShapedPtr s = shape(d, *p, o);
        std::lock_guard g(c.lock);
        c.items[key] = {p, s, c.round};
        return s;
    }
    ShapedPtr labelOf(const Paragraph& p, const Shaped& s, const Props& e, Counters& count, bool vertical) {
        std::string id = e.text(prop::listId);
        const List* list = id.empty() ? nullptr : d.list(id);
        std::int32_t bullet = std::int32_t(e.get(prop::bullet));
        std::u16string text;
        if (list && !list->levels.empty()) {
            std::size_t at = std::min<std::size_t>(std::size_t(std::max(0.0, e.get(prop::listLevel) - (e.get(prop::listLevel) > 0 ? 1 : 0))), std::min<std::size_t>(list->levels.size(), 9) - 1);
            auto [it, isNew] = count.try_emplace(id);
            auto& n = it->second;
            if (isNew) for (std::size_t i = 0; i < 9; ++i) n[i] = (i < list->levels.size() ? list->levels[i].start : 1) - 1;
            const ListLevel& l = list->levels[at];
            if (e.get(prop::listRestart) != 0) n[at] = l.start - 1;
            ++n[at];
            for (std::size_t i = at + 1; i < 9; ++i) n[i] = (i < list->levels.size() ? list->levels[i].start : 1) - 1;
            if (l.format == 0) text = l.text;
            else for (std::size_t i = 0; i < l.text.size(); ++i) {
                if (l.text[i] == u'%' && i + 1 < l.text.size() && l.text[i + 1] >= u'1' && l.text[i + 1] <= u'9') {
                    std::size_t k = std::size_t(l.text[++i] - u'1');
                    std::int32_t f = k < list->levels.size() ? list->levels[k].format : 1;
                    std::int32_t value = k < at && k < list->levels.size() ? std::max(n[k], list->levels[k].start) : n[k];
                    text += toUtf16(numberText(value, f <= 1 ? 0 : f - 1));
                } else text += l.text[i];
            }
        } else if (bullet) { std::string u; appendUtf8(u, std::uint32_t(bulletCharacter(bullet))); text = toUtf16(u); }
        if (text.empty()) return nullptr;
        Look k = s.looks.empty() ? lookOf(e) : s.looks[p.text.empty() || s.clusters.empty() ? 0 : s.clusters[0].look];
        k.underline = k.script = k.emphasis = k.tate = 0;
        k.strike = false;
        k.back = k.highlight = -1;
        return shapeText(text, k, vertical);
    }
    Para para(const ParagraphPtr& p, std::int32_t start, std::uint8_t story, Writing w, double grid, const std::string& number, Counters* count) {
        Para a;
        a.p = p;
        a.props = d.settings.defaults;
        a.props.merge(*p->props);
        a.shaped = shapeOf(p, w != Writing::horizontal, number);
        a.writing = w;
        a.start = start;
        a.story = story;
        a.grid = grid;
        a.defaultTab = std::max(1.0, d.settings.defaultTab);
        a.hang = d.settings.hanging;
        a.hyphenate = d.settings.hyphenation;
        a.left = a.props.get(prop::left); a.right = a.props.get(prop::right); a.indent = a.props.get(prop::indent);
        a.before = std::max(0.0, a.props.get(prop::spaceBefore)); a.after = std::max(0.0, a.props.get(prop::spaceAfter));
        if (count) a.label = labelOf(*p, *a.shaped, a.props, *count, w != Writing::horizontal);
        std::string id = a.props.text(prop::listId);
        if (const List* l = id.empty() ? nullptr : d.list(id); l && !l->levels.empty()) {
            const ListLevel& v = l->levels[std::min<std::size_t>(std::size_t(std::max(0.0, a.props.get(prop::listLevel) - 1)), l->levels.size() - 1)];
            if (!a.props.has(prop::left)) a.left = v.indent + v.hanging;
            if (!a.props.has(prop::indent)) a.indent = -v.hanging;
        } else if (a.props.get(prop::bullet) != 0 && a.indent >= 0) { a.left += 18; a.indent -= 18; }
        if (a.boxed()) {
            double w1 = borderWidth(std::int32_t(a.props.get(prop::borderStyle))), gap = a.props.get(prop::borderSpace);
            a.padTop = (a.on(prop::borderTop) || a.on(prop::borderInTop) ? w1 : 0) + gap;
            a.padBottom = (a.on(prop::borderBottom) || a.on(prop::borderInBottom) ? w1 : 0) + gap;
        }
        return a;
    }
    // Paragraphs and tables one below the other, as in a cell, a header or a footnote.
    Flow flow(const Blocks& b, double u0, double width, std::int32_t start, std::uint8_t story, Writing w, const std::string& number, Counters& count, int depth = 0) {
        Flow f;
        std::int32_t at = start;
        for (const Block& k : b.items) {
            if (auto* pp = std::get_if<ParagraphPtr>(&k)) {
                Para a = para(*pp, at, story, w, 0, number, &count);
                at += (*pp)->length() + 1;
                std::int32_t c = 0;
                bool first = true;
                double below = 0;
                for (Broken br; first || !br.done; first = false) {
                    Item i;
                    LineBox l = nextLine(a, c, u0, u0 + width, first, br, below);
                    below = l.below;
                    c = br.c1;
                    double lead = first ? (f.items.empty() ? 0 : a.before) + a.padTop : 0;
                    l.v = lead;
                    i.height = lead + l.height + (br.done ? a.padBottom : 0);
                    if (br.done) i.after = a.after;
                    i.end = l.start + l.to + (l.last ? 1 : 0);
                    if (a.boxed()) i.boxes.push_back(boxOf(a, u0, width, lead - (first ? a.padTop : 0), l.height + (first ? a.padTop : 0) + (br.done ? a.padBottom : 0), first, br.done));
                    i.lines.push_back(std::move(l));
                    f.items.push_back(std::move(i));
                }
            } else {
                const TablePtr& t = std::get<TablePtr>(k);
                if (depth > 8) { at += tableLength(*t); continue; }
                Rows r = rows(t, u0, width, at, story, w, number, count, depth + 1);
                at = r.end;
                while (r.row < std::int32_t(t->rows.size())) { Item i; fragment(r, kEndless, i, true); f.items.push_back(std::move(i)); }
            }
        }
        f.length = at - start;
        return f;
    }
    static ParagraphBox boxOf(const Para& a, double u0, double width, double v, double height, bool first, bool last) {
        ParagraphBox b;
        double gap = a.props.get(prop::borderSpace);
        double l = u0 + a.left + std::min(0.0, a.indent) - gap, r = u0 + width - a.right + gap;
        b.paragraph = a.p; b.writing = a.writing; b.u = l; b.width = std::max(1.0, r - l); b.v = v; b.height = height; b.first = first; b.last = last;
        return b;
    }
    static std::int32_t tableLength(const Table& t) { std::int32_t n = 0; for (const Row& r : t.rows) for (const Cell& c : r.cells) if (!c.covered) n += blocksLength(c.content); return n; }

    // ---- tables -----------------------------------------------------------------------------------------------------------------
    struct CellFlow { std::int32_t row, column, start; const Cell* cell; Flow flow; std::size_t next = 0; bool begun = false; double left() const { double h = 0; for (std::size_t i = next; i < flow.items.size(); ++i) h += flow.items[i].height + (i + 1 < flow.items.size() ? flow.items[i].after : 0); return h; } };
    struct Rows {
        TablePtr table;
        double u = 0;
        std::vector<double> x, heights;           // the left edge of each column, and the right one of the last
        std::vector<CellFlow> cells;
        std::int32_t row = 0, end = 0;
        std::uint8_t story = 0;
        Writing writing = Writing::horizontal;
    };
    Rows rows(const TablePtr& t, double u0, double width, std::int32_t start, std::uint8_t story, Writing w, const std::string& number, Counters& count, int depth) {
        Rows r;
        r.table = t; r.story = story; r.writing = w;
        double total = 0;
        for (double c : t->columns) total += c;
        r.u = u0 + t->indent + (t->align == 1 ? (width - total) / 2 : t->align == 2 ? width - total : 0);
        r.x.push_back(r.u);
        for (double c : t->columns) r.x.push_back(r.x.back() + c);
        r.heights.assign(t->rows.size(), 0);
        for (std::size_t y = 0; y < t->rows.size(); ++y) for (std::size_t x = 0; x < t->rows[y].cells.size(); ++x) {
            const Cell& c = t->rows[y].cells[x];
            if (c.covered) continue;
            double a = r.x[x] + c.margins[3], b = r.x[std::min(r.x.size() - 1, x + std::size_t(c.colSpan))] - c.margins[1];
            CellFlow f{std::int32_t(y), std::int32_t(x), start, &c, flow(c.content, a, std::max(4.0, b - a), start, story, w, number, count, depth), 0, false};
            start += f.flow.length;
            r.cells.push_back(std::move(f));
        }
        r.end = start;
        measureRows(r);
        return r;
    }
    static double need(const CellFlow& c) { return c.left() + c.cell->margins[0] + c.cell->margins[2]; }
    static void measureRows(Rows& r) {            // of the rows that are still to come
        const Table& t = *r.table;
        for (std::int32_t y = r.row; y < std::int32_t(t.rows.size()); ++y) r.heights[std::size_t(y)] = r.heights[std::size_t(y)] < 0 ? 0 : t.rows[std::size_t(y)].height;
        for (int pass = 0; pass < 2; ++pass) for (const CellFlow& c : r.cells) {
            std::int32_t last = c.row + c.cell->rowSpan - 1;
            if ((c.cell->rowSpan > 1) != (pass == 1) || last < r.row || t.rows[std::size_t(last)].rule == 2) continue;
            double have = 0;
            for (std::int32_t y = std::max(c.row, r.row); y <= last; ++y) have += r.heights[std::size_t(y)];
            if (double n = need(c); n > have) r.heights[std::size_t(last)] += n - have;
        }
    }
    // Puts rows into an item until the room is used up. one: stops after rows that belong together.
    void fragment(Rows& r, double room, Item& out, bool one, bool force = true) {
        const Table& t = *r.table;
        const std::int32_t n = std::int32_t(t.rows.size());
        std::int32_t q = r.row;
        double h = 0;
        std::vector<double> top{0};
        std::int32_t tied = q + 1;
        while (q < n && h + r.heights[std::size_t(q)] <= room + 0.01) {
            for (const CellFlow& c : r.cells) if (c.row == q) tied = std::max(tied, q + c.cell->rowSpan);
            h += r.heights[std::size_t(q)];
            top.push_back(h);
            ++q;
            if (one && q >= tied) break;
        }
        bool cut = false;
        if (q < n && !(one && q >= tied)) {       // the next row does not fit: part of it may
            double space = room - h;
            bool fits = t.splitRows && t.rows[std::size_t(q)].rule != 2;
            for (const CellFlow& c : r.cells) if (fits && c.row <= q && c.row + c.cell->rowSpan > q && c.next < c.flow.items.size() && c.cell->rowSpan == 1 && c.cell->margins[0] + c.flow.items[c.next].height + c.cell->margins[2] > space) fits = false;
            if (r.heights[std::size_t(q)] - space < 6) fits = false;
            if ((fits && space > 12) || (q == r.row && force)) { cut = true; h += std::max(space, 1.0); top.push_back(h); }
        }
        const std::int32_t to = cut ? q + 1 : q;
        if (to == r.row) return;
        for (CellFlow& c : r.cells) {
            std::int32_t last = c.row + c.cell->rowSpan;
            if (last <= r.row || c.row >= to) continue;
            double v0 = top[std::size_t(std::max(c.row, r.row) - r.row)], v1 = top[std::size_t(std::min(last, to) - r.row)];
            bool ends = last <= to && !(cut && last == to);
            bool whole = ends && !c.begun;
            CellBox b;
            b.table = r.table; b.row = c.row; b.column = c.column; b.start = c.start; b.story = r.story; b.writing = r.writing;
            b.u = r.x[std::size_t(c.column)]; b.width = r.x[std::min(r.x.size() - 1, std::size_t(c.column + c.cell->colSpan))] - b.u;
            b.v = v0; b.height = v1 - v0; b.top = !c.begun; b.bottom = ends;
            out.cells.push_back(b);
            double v = v0 + c.cell->margins[0], limit = v1 - c.cell->margins[2];
            if (whole && c.cell->vertical) { double free = limit - v - c.left(); if (free > 0) v += c.cell->vertical == 1 ? free / 2 : free; }
            bool placed = false;
            while (c.next < c.flow.items.size()) {
                Item& i = c.flow.items[c.next];
                if (!ends && v + i.height > limit + 0.01 && (placed || !force || q != r.row)) break;
                moveBy(i, 0, v);
                v += i.height + i.after;
                std::move(i.lines.begin(), i.lines.end(), std::back_inserter(out.lines));
                std::move(i.boxes.begin(), i.boxes.end(), std::back_inserter(out.boxes));
                std::move(i.cells.begin(), i.cells.end(), std::back_inserter(out.cells));
                ++c.next;
                placed = true;
            }
            c.begun = true;
        }
        out.height = h;
        r.row = q;
        if (cut) {
            bool rest = false;
            for (const CellFlow& c : r.cells) if (c.row <= q && c.row + c.cell->rowSpan - 1 == q && c.next < c.flow.items.size()) rest = true;
            if (!rest) ++r.row; else r.heights[std::size_t(q)] = -1;
        }
        if (r.row < n) measureRows(r);
    }

    // ---- pages -------------------------------------------------------------------------------------------------------------------
    struct Hole { double u0, u1, v0, v1; bool across; };
    struct Note { std::vector<Item> items; std::size_t next = 0; std::uint8_t story = 0; StoryRef ref; };
    struct State {
        Page page;
        Checkpoint at;
        double u0 = 0, u1 = 0, top = 0, bottom = 0;   // of the section's region on this page
        double v = 0, deepest = 0;
        std::int32_t column = 0, columns = 1;
        double columnWidth = 0, columnSpace = 0;
        std::vector<Hole> holes;
        std::vector<Item> notes;                  // of this column
        double notesHeight = 0;
        std::vector<Note> carry;
        Counters counters;
        std::int32_t number = 1;
        bool open = false;
        bool empty = true;                        // nothing on the column yet
        double after = 0;                         // of the last paragraph
    } s;
    bool probing = false, failed = false, stopped = false;
    std::int32_t block = 0, cluster = 0, position = 0;           // the cursor
    bool midTable = false;
    const Section* sec = nullptr;
    std::int32_t secIndex = 0;
    std::vector<Layout::Ref> done;
    std::function<bool(const Checkpoint&)> joins;                // true: the rest is taken over

    std::string numberOf(std::int32_t n) const { return numberText(n, sec->numberFormat); }
    static bool isRight(const Settings& t, std::int32_t number, std::int32_t first) { return ((number - first) % 2 == 0) == t.rightFirst; }
    struct Edges { double left, right, top, bottom; std::int32_t header, footer; double headerTop, footerTop, footerBottom; };
    Edges edges(const Section& x, std::int32_t index, bool first, bool right, std::int32_t number, bool measured) {
        const PageSetup& p = x.page;
        Edges e{p.left, p.right, p.top, p.bottom, frameRightHeader, frameRightFooter, p.headerTop, p.footerTop, p.footerBottom};
        bool facing = p.facing || d.settings.oppositePages;
        bool turned = facing && !right;
        if (facing && x.writing == Writing::verticalRl) turned = !turned;
        if (turned) std::swap(e.left, e.right);
        (turned ? e.right : e.left) += p.binding;
        if (p.differentFirst && first) { e.top = p.firstTop; e.bottom = p.firstBottom; e.header = frameFirstHeader; e.footer = frameFirstFooter; e.headerTop = p.firstHeaderTop; e.footerTop = p.firstFooterTop; e.footerBottom = p.firstFooterBottom; }
        else if (p.differentSides && !right) { e.header = frameLeftHeader; e.footer = frameLeftFooter; }
        if (measured) {                           // a tall header pushes the text down
            double w = std::max(10.0, p.width - e.left - e.right);
            double h = frameHeight(x, index, e.header, w, number), f = frameHeight(x, index, e.footer, w, number);
            e.top = std::max(e.top, std::min(e.headerTop + h, p.height / 2));
            e.bottom = std::max(e.bottom, std::min(std::max(e.footerTop, e.footerBottom + f), p.height / 2));
        }
        return e;
    }
    std::map<std::pair<const Section*, std::int32_t>, double> frameHeights;
    double frameHeight(const Section& x, std::int32_t, std::int32_t frame, double width, std::int32_t number) {
        const Blocks& b = x.stories[std::size_t(frame)];
        if (b.items.size() == 1 && b.items[0].index() == 0 && std::get<ParagraphPtr>(b.items[0])->text.empty()) return 0;
        auto [i, isNew] = frameHeights.try_emplace({&x, frame}, 0);
        if (isNew) { Counters c; i->second = flow(b, 0, width, 0, 1, Writing::horizontal, numberOf(number), c).height(); }
        return i->second;
    }
    void setRegion(double top) {                  // columns from here down
        s.columns = std::max(1, sec->columns);
        s.columnSpace = s.columns > 1 ? sec->columnSpace : 0;
        s.columnWidth = std::max(8.0, (s.u1 - s.u0 - (s.columns - 1) * s.columnSpace) / s.columns);
        s.column = 0;
        s.top = s.v = s.deepest = top;
        s.empty = true;
    }
    void openPage(bool sectionStart) {
        s.page = {};
        s.page.stories = {StoryRef{}};
        s.page.section = secIndex;
        s.page.number = s.number;
        s.page.numberFormat = sec->numberFormat;
        s.page.writing = sec->writing;
        s.page.width = sec->page.width; s.page.height = sec->page.height;
        s.page.first = sectionStart;
        std::int32_t first = d.settings.firstPage;
        s.page.right = !(d.settings.oppositePages || sec->page.facing || sec->page.differentSides) || isRight(d.settings, s.number, first);
        geometry(true);
        s.page.low = 1 << 30; s.page.high = -1;
        s.open = true;
        s.notes.clear();
        s.notesHeight = 0;
        s.holes.clear();
        for (const PagePicture& p : d.pictures) if (p.wrap && showsPicture(d, s.page, p)) {
            double u, v, u2, v2, m = 6;
            Layout::logical(sec->writing, s.page.width, {p.x - m, p.y - m}, u, v);
            Layout::logical(sec->writing, s.page.width, {p.x + p.width + m, p.y + p.height + m}, u2, v2);
            s.holes.push_back({std::min(u, u2), std::max(u, u2), std::min(v, v2), std::max(v, v2), p.wrap == 3});
        }
        s.at = {secIndex, block, cluster, position, s.number, !midTable && s.carry.empty(), sectionStart, s.counters};
        placeCarry();
    }
    void geometry(bool fresh) {
        Edges e = edges(*sec, secIndex, s.page.first, s.page.right, s.number, true);
        double W = s.page.width, H = s.page.height, top;
        if (fresh) s.page.text = {e.left, e.top, W - e.left - e.right, H - e.top - e.bottom};
        if (sec->writing == Writing::horizontal) { s.u0 = e.left; s.u1 = W - e.right; top = e.top; s.bottom = H - e.bottom; }
        else { s.u0 = e.top; s.u1 = H - e.bottom; top = sec->writing == Writing::verticalRl ? e.right : e.left; s.bottom = W - (sec->writing == Writing::verticalRl ? e.left : e.right); }
        s.bottom = std::max(s.bottom, top + 20);
        if (fresh) setRegion(top);
    }
    double columnU() const { return s.u0 + s.column * (s.columnWidth + s.columnSpace); }
    double floor() const { return s.bottom - s.notesHeight; }
    void closeColumn() {
        s.deepest = std::max(s.deepest, s.v);
        if (s.notes.empty()) return;
        double v = s.bottom - s.notesHeight;
        s.page.marks.push_back({sec->writing, columnU(), v + 4, columnU() + std::min(s.columnWidth, 144.0), v + 4, true});
        v += 8;
        for (Item& i : s.notes) { moveBy(i, columnU(), v); v += i.height + i.after; take(i); }
        s.notes.clear();
        s.notesHeight = 0;
        s.deepest = s.bottom;
    }
    void take(Item& i) {
        for (const LineBox& l : i.lines) if (!l.story && !l.repeat) { s.page.low = std::min(s.page.low, l.start + l.from); s.page.high = std::max(s.page.high, l.start + l.to); }
        std::move(i.lines.begin(), i.lines.end(), std::back_inserter(s.page.lines));
        std::move(i.boxes.begin(), i.boxes.end(), std::back_inserter(s.page.boxes));
        std::move(i.cells.begin(), i.cells.end(), std::back_inserter(s.page.cells));
    }
    void separators() {
        if (sec->separator && s.columns > 1 && s.column > 0) for (std::int32_t c = 1; c <= s.column; ++c) { double u = s.u0 + c * (s.columnWidth + s.columnSpace) - s.columnSpace / 2; s.page.marks.push_back({sec->writing, u, s.top, u, s.deepest, false}); }
    }
    void closePage() {
        if (!s.open) return;
        closeColumn();
        separators();
        if (s.page.high < 0) { s.page.low = s.page.high = position; }
        done.push_back({std::make_shared<const Page>(std::move(s.page)), 0, s.at});
        s.open = false;
        ++s.number;
        if (cancelled && cancelled()) stopped = true;
    }
    void nextColumn(bool page = false) {
        if (probing && (page || s.column + 1 >= s.columns)) { failed = true; s.bottom = kEndless; return; }
        closeColumn();
        if (!page && s.column + 1 < s.columns) { ++s.column; s.v = s.top; s.empty = true; s.after = 0; placeCarry(); return; }
        closePage();
        openPage(false);
        s.after = 0;
        if (!stopped && s.at.clean && joins && joins(s.at)) stopped = joined = true;
    }
    bool joined = false;

    // ---- footnotes ----------------------------------------------------------------------------------------------------------------
    std::uint8_t storyIndex(const StoryRef& r) { for (std::size_t i = 0; i < s.page.stories.size(); ++i) if (s.page.stories[i] == r) return std::uint8_t(i); s.page.stories.push_back(r); return std::uint8_t(s.page.stories.size() - 1); }
    Note noteOf(const ObjectPtr& o) {
        Note n;
        n.ref = {frameText, 0, o->id};
        Counters c;
        constexpr double hang = 12;
        Flow f = flow(*o->note, hang, s.columnWidth - hang, 0, 255, sec->writing, numberOf(s.number), c);
        if (!f.items.empty() && !f.items[0].lines.empty()) {
            LineBox& l = f.items[0].lines[0];
            Look k = l.shaped->looks.empty() ? Look{} : l.shaped->looks[0];
            k.script = 1;
            auto i = out.notes_->find(o->id);
            l.label = shapeText(toUtf16(i == out.notes_->end() ? "*" : i->second), k, sec->writing != Writing::horizontal);
            l.labelU = 0;
        }
        n.items = std::move(f.items);
        return n;
    }
    void addNote(Note n) {
        std::uint8_t story = storyIndex(n.ref);
        if (s.notes.empty()) s.notesHeight = 8;
        while (n.next < n.items.size()) {
            Item& i = n.items[n.next];
            if (s.v + s.notesHeight + i.height > s.bottom + 0.01 && !(s.empty && s.notes.empty())) break;
            for (LineBox& l : i.lines) l.story = story;
            for (CellBox& c : i.cells) c.story = story;
            s.notesHeight += i.height + i.after;
            s.notes.push_back(std::move(i));
            ++n.next;
        }
        if (s.notes.empty()) s.notesHeight = 0;
        if (n.next < n.items.size()) s.carry.push_back(std::move(n));
    }
    void placeCarry() { auto c = std::exchange(s.carry, {}); for (Note& n : c) { if (s.carry.empty()) addNote(std::move(n)); else s.carry.push_back(std::move(n)); } }
    std::vector<ObjectPtr> notesIn(const LineBox& l) const {
        std::vector<ObjectPtr> v;
        if (!l.paragraph->objects.empty() && !l.repeat) for (std::int32_t i = l.c0; i < l.c1; ++i) { const Cluster& c = l.shaped->clusters[std::size_t(i)]; if (c.object >= 0) { const ObjectPtr& o = l.paragraph->objects[std::size_t(c.object)]; if (o->kind == Object::Kind::footnote && o->note && (v.empty() || v.back() != o)) v.push_back(o); } }
        return v;
    }
    double noteStart(const LineBox& l) {          // the least room that its notes take
        double h = 0;
        for (const ObjectPtr& o : notesIn(l)) { Note n = noteOf(o); if (!n.items.empty()) h += n.items[0].height; }
        return h ? h + (s.notes.empty() ? 8 : 0) : 0;
    }

    // ---- the text ---------------------------------------------------------------------------------------------------------------------
    bool freeSlot(double& v, double h, double& a, double& b) const {                 // beside the pictures
        for (int guard = 0; guard < 1000; ++guard) {
            double best0 = a, best1 = b, next = kEndless;
            std::vector<std::pair<double, double>> cuts;
            bool across = false;
            for (const Hole& x : s.holes) if (x.v0 < v + h && x.v1 > v && x.u0 < b && x.u1 > a) { next = std::min(next, x.v1); if (x.across) across = true; cuts.push_back({x.u0, x.u1}); }
            if (cuts.empty()) return true;
            if (!across) {
                std::sort(cuts.begin(), cuts.end());
                double at = a, widest = 0;
                for (auto& c : cuts) { if (c.first - at > widest) { widest = c.first - at; best0 = at; best1 = c.first; } at = std::max(at, c.second); }
                if (b - at > widest) { widest = b - at; best0 = at; best1 = b; }
                if (widest >= 48) { a = best0; b = best1; return true; }
            }
            v = next + 0.01;
        }
        return true;
    }
    std::vector<LineBox> breakAll(const Para& a, std::int32_t c, double v, Cluster::Kind& forced) {      // up to a forced break
        std::vector<LineBox> lines;
        forced = Cluster::text;
        bool first = c == 0;
        for (Broken br; lines.empty() || !br.done; first = false) {
            double u0 = columnU(), u1 = u0 + s.columnWidth, at = v;
            double above = first || lines.empty() ? 0 : lines.back().below;
            LineBox l = nextLine(a, c, u0, u1, first, br, above);
            if (!s.holes.empty()) for (int k = 0; k < 2; ++k) { double x0 = u0, x1 = u1; at = v; freeSlot(at, l.height, x0, x1); if (x0 != u0 || x1 != u1) l = nextLine(a, c, x0, x1, first, br, above); else break; }
            l.v = at;
            v = at + l.height;
            c = br.c1;
            lines.push_back(std::move(l));
            if (br.end == Cluster::pageBreak || br.end == Cluster::columnBreak) { forced = br.end; if (br.done && lastBlock()) lines.back().last = false; break; }
            if (lines.size() > 200000) break;
        }
        return lines;
    }
    bool lastBlock() const { return secIndex + 1 == std::int32_t(d.sections.size()) && block + 1 == std::int32_t(sec->stories[0].items.size()); }
    double estimate(const Block& k, bool firstOnly) {
        if (auto* p = std::get_if<ParagraphPtr>(&k)) {
            Para a = para(*p, 0, 0, sec->writing, sec->grid, numberOf(s.number), nullptr);
            double h = a.before + a.padTop + (firstOnly ? 0 : a.padBottom + a.after);
            Broken br;
            std::int32_t c = 0, n = 0;
            double below = 0;
            for (bool first = true; first || !br.done; first = false) { LineBox l = nextLine(a, c, 0, s.columnWidth, first, br, below); below = l.below; h += l.height; c = br.c1; if (firstOnly && ++n == 2) break; if (h > 1e5) break; }
            return h;
        }
        const Table& t = *std::get<TablePtr>(k);
        return t.rows.empty() ? 0 : std::max(20.0, t.rows[0].height);
    }
    void placeParagraph(const ParagraphPtr& p, bool chained) {
        Para a = para(p, position, 0, sec->writing, sec->grid, numberOf(s.number), cluster ? nullptr : &s.counters);
        if (cluster == 0 && a.on(prop::pageBreakBefore) && !(s.empty && s.column == 0)) { nextColumn(true); if (stopped) return; }
        if (cluster == 0 && !s.empty && !chained && a.on(prop::keepNext)) {                               // the whole chain moves, if it can
            double h = 0;
            const auto& items = sec->stories[0].items;
            bool ends = false;
            for (std::size_t j = std::size_t(block); j < items.size() && h <= s.bottom - s.top; ++j) {
                auto* q = std::get_if<ParagraphPtr>(&items[j]);
                Props e = d.settings.defaults;
                if (q) e.merge(*(*q)->props);
                bool on = q && e.get(prop::keepNext) != 0;
                h += estimate(items[j], !on);
                if (!on) { ends = true; break; }
            }
            if (ends && h <= s.bottom - s.top && s.v + h > floor()) { nextColumn(); if (stopped) return; }
        }
        for (;;) {
            bool start = cluster == 0;
            double lead = start ? (s.empty && !(s.page.first && s.column == 0) ? 0 : a.before) + a.padTop : 0;
            Cluster::Kind forced;
            auto lines = breakAll(a, cluster, s.v + lead, forced);
            std::size_t n = lines.size(), k = 0;
            double noteRoom = 0;
            for (; k < n; ++k) {
                noteRoom += noteStart(lines[k]);
                double pad = k + 1 == n && lines[k].last ? a.padBottom : 0;
                if (lines[k].v + lines[k].height + pad + noteRoom > floor() + 0.01) break;
            }
            if (k < n && forced == Cluster::text) {
                bool keep = a.on(prop::keepLines) && start;
                if (keep && !s.empty) k = 0;
                if (a.on(prop::widow) && d.settings.widow && k > 0) {
                    if (n - k == 1 && k >= 2) --k;
                    if (k == 1 && start && !s.empty) k = 0;
                }
            }
            if (k == 0 && s.empty) k = 1;         // never loop: a line that is taller than the page
            if (k == 0) { nextColumn(); if (stopped) return; if (!s.empty) continue; if (!p->objects.empty()) a.shaped = shapeOf(p, sec->writing != Writing::horizontal, numberOf(s.number)); continue; }
            Item i;
            bool all = k == n;
            double v0 = s.v + lead - (start ? a.padTop : 0);
            for (std::size_t j = 0; j < k; ++j) { s.v = lines[j].v + lines[j].height; i.lines.push_back(std::move(lines[j])); }
            const LineBox& last = i.lines.back();
            bool finished = all && last.last;
            if (finished) s.v += a.padBottom;
            if (a.boxed()) i.boxes.push_back(boxOf(a, columnU(), s.columnWidth, v0, s.v - v0, start, finished));
            cluster = last.c1;
            std::vector<ObjectPtr> notes;
            for (const LineBox& l : i.lines) for (auto& o : notesIn(l)) notes.push_back(o);
            take(i);
            s.empty = false;
            for (auto& o : notes) addNote(noteOf(o));
            if (all && forced != Cluster::text) {
                if (finished) { cluster = 0; ++block; position += p->length() + 1; if (block < std::int32_t(sec->stories[0].items.size())) nextColumn(forced == Cluster::pageBreak); return; }
                nextColumn(forced == Cluster::pageBreak);
                if (stopped) return;
                continue;
            }
            if (finished) { s.v += a.after; cluster = 0; ++block; position += p->length() + 1; return; }
            nextColumn();
            if (stopped) return;
        }
    }
    void placeTable(const TablePtr& t) {
        std::string number = numberOf(s.number);
        midTable = true;
        Rows r = rows(t, columnU(), s.columnWidth, position, 0, sec->writing, number, s.counters, 1);
        std::int32_t home = s.column;
        const std::int32_t n = std::int32_t(t->rows.size());
        for (bool begun = false; r.row < n && !failed;) {
            Item i;
            double head = 0;
            if (begun && t->headerRows > 0 && r.row >= t->headerRows) {                                     // its header again
                Counters c;
                auto top = std::make_shared<Table>(*t);
                top->rows.resize(std::size_t(t->headerRows));
                tidy(*top);
                Rows hr = rows(top, columnU(), s.columnWidth, position, 0, sec->writing, number, c, 1);
                Item h;
                fragment(hr, kEndless, h, false);
                if (h.height < (s.bottom - s.top) / 2) {
                    for (LineBox& l : h.lines) l.repeat = true;
                    for (CellBox& x : h.cells) x.table = t;
                    moveBy(h, 0, s.v);
                    head = h.height;
                    take(h);
                }
            }
            double room = floor() - s.v - head;
            double noteRoom = 0;
            for (const CellFlow& c : r.cells) if (c.row >= r.row) for (std::size_t x = c.next; x < c.flow.items.size() && noteRoom < room / 2; ++x) for (const LineBox& l : c.flow.items[x].lines) if (!l.paragraph->objects.empty()) noteRoom += noteStart(l);
            std::int32_t before = r.row;
            fragment(r, noteRoom > 0 ? std::max(20.0, room - noteRoom) : room, i, false, s.empty);
            if (i.cells.empty() && r.row == before) { nextColumn(); if (stopped) return; begun = begun || r.row > 0; shiftRows(r, home); continue; }
            moveBy(i, 0, s.v + head);
            s.v += head + i.height;
            std::vector<ObjectPtr> notes;
            for (const LineBox& l : i.lines) for (auto& o : notesIn(l)) notes.push_back(o);
            take(i);
            s.empty = false;
            begun = true;
            for (auto& o : notes) addNote(noteOf(o));
            if (r.row < n) { nextColumn(); if (stopped) return; shiftRows(r, home); }
        }
        midTable = false;
        position = r.end;
        cluster = 0;
        ++block;
    }
    void shiftRows(Rows& r, std::int32_t& home) {
        double by = (s.column - home) * (s.columnWidth + s.columnSpace);
        home = s.column;
        // Pages that face each other have other margins.
        double now = columnU() + r.table->indent + (r.table->align == 1 ? (s.columnWidth - (r.x.back() - r.x.front())) / 2 : r.table->align == 2 ? s.columnWidth - (r.x.back() - r.x.front()) : 0);
        by = now - r.x.front();
        if (by == 0) return;
        for (double& x : r.x) x += by;
        for (CellFlow& c : r.cells) for (std::size_t i = c.next; i < c.flow.items.size(); ++i) moveBy(c.flow.items[i], by, 0);
    }
    void runBlocks() {
        const auto& items = sec->stories[0].items;
        bool chained = false;
        while (block < std::int32_t(items.size()) && !stopped && !failed) {
            const Block& k = items[std::size_t(block)];
            if (auto* p = std::get_if<ParagraphPtr>(&k)) {
                Props e = d.settings.defaults;
                e.merge(*(*p)->props);
                bool keep = e.get(prop::keepNext) != 0;
                placeParagraph(*p, chained);
                chained = keep;
            } else { placeTable(std::get<TablePtr>(k)); chained = false; }
        }
    }
    void run(const Checkpoint* from) {
        std::int32_t first = 0;
        if (from) { first = from->section; block = from->block; cluster = from->offset; position = from->position; s.number = from->number; s.counters = from->counters; }
        else s.number = d.settings.firstPage;
        for (secIndex = first; secIndex < std::int32_t(d.sections.size()) && !stopped; ++secIndex) {
            const SectionPtr& held = d.sections[std::size_t(secIndex)];
            const Section* before = sec;
            sec = held.get();
            bool resumed = from && secIndex == first;
            if (!resumed) { block = cluster = 0; }
            if (!s.open && resumed) openPage(from->sectionStart);
            else {
                bool same = s.open && before && sec->start == 1 && before->writing == sec->writing && before->page.width == sec->page.width && before->page.height == sec->page.height;
                if (same) { const Section* now = std::exchange(sec, before); closeColumn(); separators(); sec = now; double v = s.deepest; geometry(false); setRegion(v); if (v > s.bottom - 14) nextColumn(true); }
                else {
                    if (s.open) closePage();
                    if (stopped) break;
                    if (sec->firstNumber) s.number = *sec->firstNumber;
                    if (secIndex > 0 && (sec->start == 2 || sec->start == 3) && (s.number % 2 == 0) != (sec->start == 2)) {         // a blank page before it
                        Page blank;
                        blank.stories = {StoryRef{}};
                        blank.section = secIndex; blank.number = s.number; blank.numberFormat = sec->numberFormat; blank.width = sec->page.width; blank.height = sec->page.height; blank.blank = true;
                        blank.low = blank.high = position;
                        done.push_back({std::make_shared<const Page>(std::move(blank)), 0, {secIndex, 0, 0, position, s.number, false, true, {}}});
                        ++s.number;
                    }
                    openPage(true);
                    if (s.at.clean && joins && joins(s.at)) { stopped = joined = true; break; }
                }
            }
            State region = s;
            std::int32_t b0 = block, c0 = cluster, p0 = position;
            std::size_t pages = done.size();
            runBlocks();
            bool more = secIndex + 1 < std::int32_t(d.sections.size()) && d.sections[std::size_t(secIndex) + 1]->start == 1;
            if (!stopped && s.columns > 1 && (sec->balance || more) && done.size() == pages && region.notes.empty()) {
                State full = s;
                std::int32_t b1 = block, c1 = cluster, p1 = position;
                double used = s.column * (s.bottom - s.top) + (s.v - s.top), depth = region.bottom - region.top;
                bool ok = false;
                for (double h = std::max(14.0, used / s.columns); h < depth && !ok; h += 6) {
                    s = region; block = b0; cluster = c0; position = p0; failed = false; probing = true;
                    s.bottom = s.top + h;
                    runBlocks();
                    ok = !failed;
                }
                probing = failed = false;
                if (ok) { closeColumn(); s.bottom = region.bottom; } else { s = std::move(full); block = b1; cluster = c1; position = p1; }
            }
        }
        if (!joined && s.open && !(stopped && !joined)) { sec = d.sections.back().get(); bool was = stopped; closePage(); stopped = was; }
    }
    PagePtr margins(std::int32_t index, const Page& body) {
        sec = d.sections[std::size_t(body.section)].get();
        auto p = std::make_shared<Page>();
        p->width = body.width; p->height = body.height; p->section = body.section; p->number = body.number;
        p->stories = {StoryRef{}};
        if (body.blank) return p;
        Edges e = edges(*sec, body.section, body.first, body.right, body.number, false);
        double w = std::max(10.0, body.width - e.left - e.right);
        (void)index;
        for (std::int32_t frame : {e.header, e.footer}) {
            p->stories.push_back({frame, body.section, {}});
            Counters c;
            Flow f = flow(sec->stories[std::size_t(frame)], e.left, w, 0, std::uint8_t(p->stories.size() - 1), Writing::horizontal, numberOf(body.number), c);
            double v = frame == e.header ? e.headerTop : std::min(body.height - e.footerTop, body.height - e.footerBottom - f.height());
            for (Item& i : f.items) {
                moveBy(i, 0, v);
                v += i.height + i.after;
                std::move(i.lines.begin(), i.lines.end(), std::back_inserter(p->lines));
                std::move(i.boxes.begin(), i.boxes.end(), std::back_inserter(p->boxes));
                std::move(i.cells.begin(), i.cells.end(), std::back_inserter(p->cells));
            }
        }
        return p;
    }
};

// ---- the whole ---------------------------------------------------------------------------------------------------------------

static bool sameFrame(const Document& a, const Document& b) {        // everything but the sections
    const Settings &x = a.settings, &y = b.settings;
    return a.pictures == b.pictures && a.lists == b.lists && x.firstPage == y.firstPage && x.language == y.language && x.defaultTab == y.defaultTab && x.widow == y.widow && x.strictKinsoku == y.strictKinsoku && x.hyphenation == y.hyphenation && x.hanging == y.hanging &&
           x.oppositePages == y.oppositePages && x.rightFirst == y.rightFirst && x.linkColor == y.linkColor && x.visitedColor == y.visitedColor && x.defaults == y.defaults;
}
static bool sameSetup(const Section& a, const Section& b) {
    if (!(a.page == b.page && a.columns == b.columns && a.columnSpace == b.columnSpace && a.separator == b.separator && a.balance == b.balance && a.writing == b.writing && a.start == b.start && a.firstNumber == b.firstNumber && a.numberFormat == b.numberFormat && a.grid == b.grid)) return false;
    for (std::size_t i = 1; i < a.stories.size(); ++i) if (a.stories[i].items != b.stories[i].items) return false;
    return true;
}
std::shared_ptr<const Layout> Layout::of(const Document& d, bool references, const LayoutPtr& previous, const std::function<bool()>& stop) {
    installTypography();
    auto notes = std::make_shared<std::unordered_map<std::string, std::string>>();
    std::int32_t count = 0;
    bool dynamic = false;
    std::function<void(const Blocks&)> scan = [&](const Blocks& b) {
        for (const Block& k : b.items) {
            if (auto* p = std::get_if<ParagraphPtr>(&k)) { for (const ObjectPtr& o : (*p)->objects) { if (o->kind == Object::Kind::footnote) (*notes)[o->id] = std::to_string(++count); if (o->kind == Object::Kind::toc || o->kind == Object::Kind::pageCount) dynamic = true; } }
            else for (const Row& r : std::get<TablePtr>(k)->rows) for (const Cell& c : r.cells) if (!c.covered) scan(c.content);
        }
    };
    for (const SectionPtr& s : d.sections) scan(s->stories[0]);
    bool near = previous && previous->references_ == references && sameFrame(d, previous->document_);
    std::shared_ptr<Layout> out;
    std::int32_t pageCount = previous ? previous->pages() : 1;
    std::string toc = previous ? previous->toc_ : std::string();
    for (int pass = 0; pass < 4; ++pass) {
        out = std::make_shared<Layout>();
        out->document_ = d;
        out->references_ = references;
        out->shapes_ = near ? previous->shapes_ : std::make_shared<Shapes>();
        if (pass) out->shapes_ = std::make_shared<Shapes>();
        ++out->shapes_->round;
        out->notes_ = notes;
        out->toc_ = toc;
        Composer c(d, references, *out, previous, stop);
        c.pageCount = pageCount;
        const Checkpoint* from = nullptr;
        std::size_t keep = 0;
        const Document* old = near && pass == 0 && !dynamic ? &previous->document_ : nullptr;
        if (old) {
            std::size_t f = 0, n = std::min(d.sections.size(), old->sections.size());
            while (f < n && d.sections[f] == old->sections[f]) ++f;
            if (f == d.sections.size() && f == old->sections.size()) { out->refs_ = previous->refs_; return out; }
            std::int32_t changed = 0;
            bool alike = f < n && sameSetup(*d.sections[f], *old->sections[f]);
            std::int32_t tailNew = 0, delta = 0;
            if (alike) {
                const auto &x = d.sections[f]->stories[0].items, &y = old->sections[f]->stories[0].items;
                std::size_t m = std::min(x.size(), y.size()), t = 0;
                while (std::size_t(changed) < m && x[std::size_t(changed)] == y[std::size_t(changed)]) ++changed;
                while (t < m - std::size_t(changed) && x[x.size() - 1 - t] == y[y.size() - 1 - t]) ++t;
                tailNew = std::int32_t(x.size() - t);
                delta = std::int32_t(x.size()) - std::int32_t(y.size());
                bool rest = d.sections.size() == old->sections.size() && *notes == *previous->notes_;
                for (std::size_t i = f + 1; rest && i < n; ++i) if (d.sections[i] != old->sections[i]) rest = false;
                if (rest && t > 0) c.joins = [&, f, tailNew, delta, at = std::size_t(0)](const Checkpoint& p) mutable {
                    bool later = p.section > std::int32_t(f);
                    if (!later && !(p.section == std::int32_t(f) && p.block >= tailNew)) return false;
                    Checkpoint q = p;
                    if (!later) q.block -= delta;
                    for (; at < previous->refs_.size(); ++at) {
                        const Checkpoint& o = previous->refs_[at].at;
                        if (std::pair(o.section, o.block) < std::pair(q.section, q.block) || (o.section == q.section && o.block == q.block && o.offset < q.offset)) continue;
                        q.position = o.position;
                        if (!(o == q)) return false;
                        std::int32_t by = p.position - o.position;
                        for (std::size_t i = at; i < previous->refs_.size(); ++i) { Ref r = previous->refs_[i]; r.shift += by; r.at.position += by; if (r.at.section == std::int32_t(f)) r.at.block += delta; c.done.push_back(std::move(r)); }
                        return true;
                    }
                    return false;
                };
            }
            std::size_t i = previous->refs_.size();
            auto before = [&](const Checkpoint& p) { return p.section < std::int32_t(f) || (alike && p.section == std::int32_t(f) && p.block < changed); };
            while (i > 0 && !before(previous->refs_[i - 1].at)) --i;
            if (i > 0) --i;                       // the page with the change; one more, for what might move up to it
            if (i > 0) --i;
            while (i > 0 && !previous->refs_[i].at.clean) --i;
            if (i > 0) { from = &previous->refs_[i].at; keep = i; }
        }
        for (std::size_t i = 0; i < keep; ++i) c.done.push_back(previous->refs_[i]);
        c.run(from);
        if (c.stopped && !c.joined) return nullptr;
        out->refs_ = std::move(c.done);
        auto& shapes = *out->shapes_;
        if (shapes.items.size() > 4096 && !old) std::erase_if(shapes.items, [&](auto& x) { return x.second.used != shapes.round; });
        else if (shapes.items.size() > 256 && shapes.round % 64 == 0) {                 // drop what no document uses any more
            std::erase_if(shapes.items, [&](auto& x) { return x.second.keep.use_count() == 1; });
        }
        if (!dynamic) break;
        std::string text;
        if (c.usesToc) for (std::int32_t i = 0; i < out->pages(); ++i) for (const LineBox& l : out->page(i).lines) if (!l.story && l.first && !l.repeat && l.paragraph->props->get(prop::outline) > 0 && !l.paragraph->text.empty()) {
            std::u16string t;
            std::int32_t on = i;                  // page breaks before the first word move the heading on
            for (char16_t x : l.paragraph->text) { if (x >= 0x20 && x != kObject) t += x; else if (x == u'\f' && t.empty()) ++on; }
            if (!text.empty()) text += '\n';
            for (int k = 1; k < int(l.paragraph->props->get(prop::outline)); ++k) text += "  ";
            text += toUtf8(t) + '\t' + out->pageText(std::min(on, out->pages() - 1));
        }
        bool stable = (!c.usesCount || pageCount == out->pages()) && text == toc;
        pageCount = out->pages();
        toc = std::move(text);
        if (stable) break;
    }
    return out;
}
std::string Layout::pageText(std::int32_t i) const { const Page& p = page(i); return numberText(p.number, p.numberFormat); }
PagePtr Layout::margins(std::int32_t i) const {
    std::lock_guard g(lock_);
    auto [at, isNew] = margins_.try_emplace(i);
    if (isNew) {
        std::function<bool()> none;
        Composer c(document_, references_, const_cast<Layout&>(*this), nullptr, none);
        c.pageCount = pages();
        at->second = c.margins(i, page(i));
    }
    return at->second;
}
double blocksHeight(const Document& d, const Blocks& b, double width) {
    Document one = d;
    auto s = std::make_shared<Section>(*d.sections[0]);
    s->page.width = width; s->page.left = s->page.right = 0; s->page.top = s->page.bottom = 0; s->page.height = 1e6; s->columns = 1; s->writing = Writing::horizontal;
    for (std::size_t i = 1; i < s->stories.size(); ++i) s->stories[i] = emptyBlocks();
    s->stories[0] = b;
    one.sections = {s};
    one.pictures.clear();
    auto l = Layout::of(one, false);
    double h = 0;
    for (const LineBox& x : l->page(0).lines) h = std::max(h, x.v + x.height);
    for (const CellBox& x : l->page(0).cells) h = std::max(h, x.v + x.height);
    return h;
}

bool showsPicture(const Document& d, const Page& p, const PagePicture& x) {
    if (p.blank) return false;
    if (x.page > 0) return x.page == p.number;
    const PageSetup& g = d.sections[std::size_t(p.section)]->page;
    if (p.first && p.section == 0 && g.differentFirst) return false;
    bool differ = g.differentSides || g.facing || d.settings.oppositePages;
    return x.page == -10 || (x.page == -11 && (!differ || p.right)) || (x.page == -12 && differ && !p.right);
}

// ---- finding things ------------------------------------------------------------------------------------------------------------

Rect Layout::physical(Writing w, double pageWidth, double u, double v, double width, double height) {
    if (w == Writing::horizontal) return {u, v, width, height};
    return {w == Writing::verticalRl ? pageWidth - v - height : v, u, height, width};
}
void Layout::logical(Writing w, double pageWidth, Point p, double& u, double& v) {
    if (w == Writing::horizontal) { u = p.x; v = p.y; return; }
    u = p.y;
    v = w == Writing::verticalRl ? pageWidth - p.x : p.x;
}
static std::int32_t lineIn(const Page& p, std::uint8_t story, std::int32_t at, bool lineEnd) {
    std::int32_t fallback = -1;
    for (std::size_t i = 0; i < p.lines.size(); ++i) {
        const LineBox& l = p.lines[i];
        std::int32_t o = at - l.start;
        if (l.story != story || l.repeat || o < l.from || o > l.to) continue;
        if (o < l.to || l.last || (lineEnd && l.wrapped)) return std::int32_t(i);
        fallback = std::int32_t(i);
    }
    return fallback;
}
Layout::Spot Layout::find(const StoryRef& r, std::int32_t at, bool lineEnd, std::int32_t near) const {
    if (r.frame == frameText && r.note.empty()) {
        Spot weak;
        for (std::int32_t i = 0; i < pages(); ++i) {
            const Page& p = page(i);
            std::int32_t o = at - shift(i);
            if (o < p.low || o > p.high) continue;
            std::int32_t l = lineIn(p, 0, o, lineEnd);
            if (l < 0) continue;
            const LineBox& x = p.lines[std::size_t(l)];
            if (o - x.start < x.to || x.last || (lineEnd && x.wrapped)) return {i, false, l};
            weak = {i, false, l};
        }
        return weak;
    }
    auto on = [&](std::int32_t i) -> Spot {
        const bool margin = r.note.empty();
        PagePtr held = margin ? margins(i) : nullptr;
        const Page& p = margin ? *held : page(i);
        for (std::size_t k = 1; k < p.stories.size(); ++k) if (p.stories[k] == r) if (std::int32_t l = lineIn(p, std::uint8_t(k), at, lineEnd); l >= 0) return {i, margin, l};
        return {};
    };
    if (near >= 0 && near < pages()) if (Spot s = on(near); s.page >= 0) return s;
    for (std::int32_t i = 0; i < pages(); ++i) { if (r.note.empty() && page(i).section != r.section) continue; if (Spot s = on(i); s.page >= 0) return s; }
    return {};
}
Layout::Caret Layout::caretOn(const Spot& s, std::int32_t offset) const {
    PagePtr held = s.margin ? margins(s.page) : refs_[std::size_t(s.page)].page;
    const LineBox& l = held->lines[std::size_t(s.line)];
    auto x = stops(l);
    double u = l.u + x[std::size_t(std::clamp(offset - l.from, 0, l.to - l.from))];
    u = std::min(u, std::max(l.box1, l.u));       // trailing spaces do not take the caret off the page
    return {s.page, physical(l.writing, held->width, u - 0.5, l.v + l.baseline - l.ascent, 1, l.ascent + l.descent), l.writing != Writing::horizontal};
}
Layout::Caret Layout::caret(const StoryRef& r, std::int32_t at, bool lineEnd, std::int32_t near) const {
    Spot s = find(r, at, lineEnd, near);
    if (s.page < 0) return {};
    return caretOn(s, at - startOf(s));
}
std::int32_t Layout::offsetAt(const LineBox& l, double u, bool& end) const {
    auto x = stops(l);
    std::size_t best = 0;
    std::vector<std::int32_t> allowed;
    std::int32_t to = l.to;
    if (!l.last && !l.wrapped && to > l.from) --to;                                    // after the break is the next line
    double d = 1e18;
    for (std::int32_t i = l.from; i <= to; ++i) {
        if (i > l.from && i < l.to && clusterStart(l.paragraph->text, i) != i) continue;
        double e = std::fabs(l.u + x[std::size_t(i - l.from)] - u);
        if (e < d) { d = e; best = std::size_t(i - l.from); }
    }
    std::int32_t o = l.from + std::int32_t(best);
    end = o == l.to && l.wrapped;
    return o;
}
Layout::Hit Layout::hit(std::int32_t i, Point pt, const StoryRef* only) const {
    Hit h;
    if (!pages()) return h;
    i = std::clamp(i, 0, pages() - 1);
    h.page = i;
    PagePtr body = refs_[std::size_t(i)].page, edge = margins(i);
    const Page* from = nullptr;
    const LineBox* best = nullptr;
    double least = 1e18;
    auto look = [&](const Page& p, bool margin) {
        const CellBox* cell = nullptr;
        for (const CellBox& c : p.cells) { double u, v; logical(c.writing, p.width, pt, u, v); if (u >= c.u && u < c.u + c.width && v >= c.v && v < c.v + c.height && (!cell || c.width * c.height <= cell->width * cell->height)) cell = &c; }
        for (const LineBox& l : p.lines) {
            const StoryRef& r = p.stories[l.story];
            if (l.repeat || (only && !(r == *only))) continue;
            double u, v;
            logical(l.writing, p.width, pt, u, v);
            if (cell && !(l.box0 >= cell->u - 0.1 && l.box1 <= cell->u + cell->width + 0.1 && l.v >= cell->v - 0.1 && l.v < cell->v + cell->height)) continue;
            double du = u < l.box0 ? l.box0 - u : u > l.box1 ? u - l.box1 : 0, dv = v < l.v ? l.v - v : v >= l.v + l.height ? v - l.v - l.height + 0.001 : 0;
            double score = du * 1000 + dv;
            if (!only && (margin || !r.note.empty()) && dv > 2) score += 1e9;               // another frame only when it is hit
            if (score < least) { least = score; best = &l; from = &p; }
        }
    };
    look(*body, false);
    look(*edge, true);
    if (!best) return h;
    double u, v;
    logical(best->writing, from->width, pt, u, v);
    std::int32_t o = offsetAt(*best, u, h.lineEnd), base = best->start + (from == body.get() && !best->story ? shift(i) : 0);
    h.story = from->stories[best->story];
    h.position = base + o;
    h.onText = v >= best->v && v < best->v + best->height && u >= best->u - 2 && u <= best->u + best->width + 2;
    if (h.onText) for (const Piece& p : arrange(*best)) if (u >= best->u + p.u && u < best->u + p.u + p.advance) { const Cluster& c = best->shaped->clusters[std::size_t(p.cluster)]; if (c.object >= 0) h.object = base + c.from; }
    return h;
}
std::vector<std::pair<std::int32_t, Rect>> Layout::rects(const StoryRef& r, Range x, std::int32_t p0, std::int32_t p1) const {
    std::vector<std::pair<std::int32_t, Rect>> out;
    if (x.empty()) return out;
    bool body = r.frame == frameText && r.note.empty(), margin = r.frame != frameText;
    for (std::int32_t i = std::max(0, p0); i <= std::min(p1, pages() - 1); ++i) {
        PagePtr p = margin ? margins(i) : refs_[std::size_t(i)].page;
        std::int32_t by = body ? shift(i) : 0;
        if (body && (x.last <= p->low + by || x.first > p->high + by)) continue;
        for (const LineBox& l : p->lines) {
            if (l.repeat || !(p->stories[l.story] == r)) continue;
            std::int32_t a = x.first - by - l.start, b = x.last - by - l.start;
            if (b <= l.from || a > l.to || (a == l.to && !l.last)) continue;
            double from = 1e9, to = -1e9;
            auto flush = [&] { if (to > from) out.push_back({i, physical(l.writing, p->width, l.u + from, l.v, to - from, l.height)}); from = 1e9; to = -1e9; };
            for (const Piece& k : arrange(l)) {
                const Cluster& c = l.shaped->clusters[std::size_t(k.cluster)];
                bool in = c.from + c.length > a && c.from < b;
                if (!in) { flush(); continue; }
                double u0 = k.u, u1 = k.u + k.advance;
                if (c.length > 1) {               // part of a ligature
                    double w = k.advance / c.length;
                    std::int32_t s0 = std::max(0, a - c.from), s1 = std::min<std::int32_t>(c.length, b - c.from);
                    if (c.level & 1) { u1 = k.u + k.advance - s0 * w; u0 = k.u + k.advance - s1 * w; } else { u0 = k.u + s0 * w; u1 = k.u + s1 * w; }
                }
                from = std::min(from, u0);
                to = std::max(to, u1);
            }
            if (l.last && b > l.to && a <= l.to) {                                       // the paragraph mark
                double end = stops(l).back();
                if (l.shaped->rtl) { from = std::min(from, end - 5); to = std::max(to, end); } else { from = std::min(from, end); to = std::max(to, end + 5); }
            }
            flush();
        }
    }
    return out;
}
std::int32_t Layout::lineCount() const { std::int32_t n = 0; for (std::int32_t i = 0; i < pages(); ++i) for (const LineBox& l : page(i).lines) if (!l.story && !l.repeat) ++n; return n; }

}  // namespace wr
