// The numbered properties of text, documents, sections, tables and style sheets.
#include "Internal.h"
#include <algorithm>
#include <cmath>

namespace wr {
namespace {
bool whole(double v, double a, double b) { return std::isfinite(v) && v == std::floor(v) && v >= a && v <= b; }

// Where the text column starts and ends, from the edge that the printer reaches (UNI-2).
double edge(const Section& s, bool atStart) {
    const PageSetup& p = s.page;
    if (s.writing == Writing::horizontal) return atStart ? p.left - p.dead[3] : p.right - p.dead[1];
    return atStart ? p.top - p.dead[0] : p.bottom - p.dead[2];
}
std::int32_t styleNumber(const Document& d, const std::string& id) { for (std::size_t i = 0; i < d.styles.size(); ++i) if (d.styles[i].id == id) return std::int32_t(i) + 1; return 0; }
// Reads a property of resolved formatting as the language gives it.
double read(Area& a, const Props& e, int id) {
    switch (id) {
        case prop::fontNumber: return a.document.fontNumber(e.text(prop::font));
        case prop::style: return styleNumber(a.document, e.text(prop::style));
        case prop::language: { std::string t = e.text(prop::languageTag); return t.empty() ? a.document.settings.language : lcidOf(t); }
        case prop::tabCount: return double(e.tabs().size());
        case prop::listLevel: return e.text(prop::listId).empty() ? 0 : std::max(1.0, e.get(id));
        case prop::widow: return e.has(id) ? e.get(id) : a.document.settings.widow;
        default: return propertyFromPoints(a, id, e.get(id));
    }
}
// Every paragraph that the selection touches, and the runs of it that are selected.
template <class F> void eachSelected(Area& a, F fn) {
    const Flat& f = a.flat();
    Range r = a.range();
    for (std::size_t i = f.indexAt(r.first); i < f.entries().size(); ++i) {
        const Entry& e = f.entries()[i];
        if (e.start > r.last || (e.start == r.last && !r.empty() && e.start > r.first)) break;
        if (!fn(e, r)) break;
    }
}
std::string listFor(Document& d) {                // the list that numbers of the language use
    for (const List& l : d.lists) if (l.id == "wr-list") return l.id;
    List l;
    l.id = "wr-list";
    for (int i = 0; i < 9; ++i) l.levels.push_back({i % 3 == 0 ? 1 : i % 3 == 1 ? 2 : 4, u"%" + std::u16string(1, char16_t(u'1' + i)) + u".", 1, 18.0 * i, 18});
    d.lists.push_back(std::move(l));
    return "wr-list";
}
// Puts a value, already checked and in points, into formatting.
void write(Area& a, Props& p, int id, double v) {
    switch (id) {
        case prop::fontNumber: p.set(prop::font, a.document.fonts[std::size_t(v) - 1]).unset(prop::fontEast).unset(prop::fontComplex); break;
        case prop::style: if (v == 0) p.unset(id); else p.set(id, a.document.styles[std::size_t(v) - 1].id); break;
        case prop::language: p.set(prop::languageTag, languageTagOf(std::int32_t(v))); break;
        case prop::lineSpacing: p.set(id, v).unset(prop::spacingRule); break;
        case prop::listLevel: if (v == 0) p.unset(id).unset(prop::listId); else { if (p.text(prop::listId).empty()) p.set(prop::listId, listFor(a.document)); p.set(id, v).unset(prop::bullet); } break;
        case prop::bullet: p.set(id, v); if (v != 0) p.unset(prop::listId).unset(prop::listLevel); break;
        case prop::listRestart: if (v == 0) p.unset(id); else p.set(id, v); break;
        default: p.set(id, v);
    }
}
Err checkText(Area& a, int id, double& v) {       // v becomes points
    if (!prop::known(id)) return Err::textProperty;
    v = propertyToPoints(a, id, v);
    if (!prop::valid(id, v)) return Err::textValue;
    if (id == prop::fontNumber && (v < 1 || v > double(a.document.fonts.size()))) return Err::textValue;
    if (id == prop::style && (v < 0 || v > double(a.document.styles.size()))) return Err::stylesheet;
    if (id == prop::language && v != lcidOf(languageTagOf(std::int32_t(v)))) return Err::textValue;
    return Err::ok;
}
}  // namespace

double textWidth(const Section& s) {
    const PageSetup& p = s.page;
    double w = s.writing == Writing::horizontal ? p.width - p.left - p.right - p.binding : p.height - p.top - p.bottom;
    return std::max(1.0, (w - s.columnSpace * (s.columns - 1)) / s.columns);
}
double propertyToPoints(Area& a, int id, double v) {
    if (!prop::isLength(id)) return v;
    v *= a.unit();
    if (id == prop::left || id == prop::right) v -= edge(a.section(), id == prop::left);
    return std::fabs(v) < 1e-6 ? 0 : v;
}
double propertyFromPoints(Area& a, int id, double v) {
    if (!prop::isLength(id)) return v;
    if (id == prop::left || id == prop::right) v += edge(a.section(), id == prop::left);
    v = a.toUnit(v);
    return std::round(v * 1e6) / 1e6;             // 2.5 cm comes back as 2.5
}

// ---- text -------------------------------------------------------------------------------------------------------------------------

Property textProperty(Area& a, int id) {
    if (!prop::known(id) && id != prop::tabCount) return {Err::textProperty};
    Property out;
    bool first = true;
    auto put = [&](const Props& e) { double v = read(a, e, id); if (!first && v != out.value) out.same = false; first = false; out.value = v; };
    const Props base = a.document.settings.defaults;
    if (prop::ofParagraph(id) || id == prop::style) {
        // A style sheet of the characters wins over that of the paragraph.
        const Props* last = nullptr;
        eachSelected(a, [&](const Entry& e, Range r) {
            if (id == prop::style) {
                std::int32_t at = e.start;
                bool any = false;
                auto one = [&](const Run& x) { any = true; Props p = base; p.merge(*e.paragraph->props); if (x.props->has(id)) p.merge(*x.props); put(p); };
                for (const Run& x : e.paragraph->runs) { if (at < r.last && at + x.length > r.first) one(x); at += x.length; }
                if (!any) one(r.empty() ? a.look() : e.paragraph->runAt(r.first - e.start));
                return true;
            }
            if (e.paragraph->props.get() == last) return true;                              // shared: the same
            last = e.paragraph->props.get();
            Props p = base;
            put(p.merge(*e.paragraph->props));
            return true;
        });
        return out;
    }
    if (a.selection.empty()) { Props p = base; put(p.merge(*a.look().props)); return out; }
    const Props* last = nullptr;
    eachSelected(a, [&](const Entry& e, Range r) {
        std::int32_t at = e.start;
        for (const Run& x : e.paragraph->runs) {
            bool in = at < r.last && at + x.length > r.first;
            at += x.length;
            if (!in || x.props.get() == last) continue;
            last = x.props.get();
            Props p = base;
            put(p.merge(*x.props));
        }
        return true;
    });
    if (first) { Props p = base; put(p.merge(*a.look().props)); }                          // only paragraph marks
    return out;
}
Err setTextProperty(Area& a, int id, double v) {
    if (Err e = checkText(a, id, v); e != Err::ok) return e;
    bool paragraph = prop::ofParagraph(id) || (id == prop::style && v > 0 && a.document.styles[std::size_t(v) - 1].paragraph);
    if (id == prop::left || id == prop::right || id == prop::indent) {
        // A line needs some room.
        double width = textWidth(a.section());
        Err bad = Err::ok;
        eachSelected(a, [&](const Entry& e, Range) {
            Props p = *e.paragraph->props;
            p.set(id, v);
            double l = p.get(prop::left), r = p.get(prop::right), i = p.get(prop::indent);
            if (l + r > width - 4) bad = id == prop::left ? Err::leftMargin : Err::rightMargin;
            else if (l + i + r > width - 4) bad = id == prop::right ? Err::rightMargin : Err::indent;
            return bad == Err::ok;
        });
        if (bad != Err::ok) return bad;
    }
    a.change("undo.format", [&] {
        if (paragraph) a.setParagraphs([&](Props& p) { write(a, p, id, v); });
        else a.setCharacters([&](Props& p) { write(a, p, id, v); });
        if (id == prop::style && v == 0) a.setParagraphs([&](Props& p) { p.unset(id); });
    });
    return Err::ok;
}
Err setFont(Area& a, const std::string& name) {
    if (name.empty() || !fontInstalled(name)) return Err::font;
    a.change("undo.format", [&] { double n = a.document.fontNumber(name); a.setCharacters([&](Props& p) { write(a, p, prop::fontNumber, n); }); });
    return Err::ok;
}
std::string fontOf(Area& a, bool& same) {
    Property p = textProperty(a, prop::fontNumber);
    same = p.same;
    return a.document.fonts[std::size_t(p.value) - 1];
}

// ---- document --------------------------------------------------------------------------------------------------------------------

Property documentProperty(Area& a, int id) {
    using namespace docProp;
    const Settings& s = a.document.settings;
    const Section& x = a.section();
    const PageSetup& p = x.page;
    auto length = [&](double points) { return Property{Err::ok, std::round(a.toUnit(points) * 1e6) / 1e6}; };
    auto plain = [](double v) { return Property{Err::ok, v}; };
    switch (id) {
        case docProp::firstPage: return plain(s.firstPage);
        case columnSeparators: return plain(x.separator);
        case differentFirst: return plain(p.differentFirst);
        case differentSides: return plain(p.differentSides);
        case widow: return plain(s.widow);
        case docProp::unit: return plain(s.unit);
        case defaultTab: return length(s.defaultTab);
        case language: return plain(s.language);
        case columns: return plain(x.columns);
        case columnSpace: return length(x.columnSpace);
        case binding: return length(p.binding);
        case opposite: return plain(s.oppositePages);
        case rightFirst: return plain(s.rightFirst);
        case leftMargin: return length(p.left);
        case rightMargin: return length(p.right);
        case topMargin: return length(p.top);
        case bottomMargin: return length(p.bottom);
        case headerTop: return length(p.headerTop);
        case headerBottom: return length(p.headerBottom);
        case footerTop: return length(p.footerTop);
        case footerBottom: return length(p.footerBottom);
        case paperWidth: return length(p.width);
        case paperHeight: return length(p.height);
        case deadLeft: return length(p.dead[3]);
        case deadTop: return length(p.dead[0]);
        case printableWidth: return length(p.width - p.dead[1] - p.dead[3]);
        case printableHeight: return length(p.height - p.dead[0] - p.dead[2]);
        case dataSize: return plain(double(writeNative(a.document).size()));
        case undoSize: return plain(double(a.undoBytes()));
        case linkColor: return plain(s.linkColor);
        case visitedColor: return plain(s.visitedColor);
        case firstTop: return length(p.firstTop);
        case firstBottom: return length(p.firstBottom);
        case firstHeaderTop: return length(p.firstHeaderTop);
        case firstHeaderBottom: return length(p.firstHeaderBottom);
        case firstFooterTop: return length(p.firstFooterTop);
        case firstFooterBottom: return length(p.firstFooterBottom);
        case columnWidth: return length(textWidth(x));
        case writing: return plain(int(x.writing));
        case docProp::fit: return plain(a.fit);
        case strictKinsoku: return plain(s.strictKinsoku);
        case lineGrid: return length(x.grid);
        case pageOrder: return plain(s.pageOrder >= 0 ? s.pageOrder : x.writing == Writing::verticalRl);
        case hyphenation: return plain(s.hyphenation);
        case hanging: return plain(s.hanging);
        default: if (id >= 0 && id < docProp::count) return plain(a.view[std::size_t(id)]); return {Err::docProperty};
    }
}
// The page must keep some room for text.
static bool sound(const PageSetup& p, const Section& s) {
    double w = p.width - p.left - p.right - p.binding, h = p.height - p.top - p.bottom;
    if (w < 10 || h < 10 || (p.differentFirst && p.height - p.firstTop - p.firstBottom < 10)) return false;
    return ((s.writing == Writing::horizontal ? w : h) - s.columnSpace * (s.columns - 1)) / s.columns >= 5;
}
Err setDocumentProperty(Area& a, int id, double v) {
    using namespace docProp;
    if (!std::isfinite(v)) return Err::docValue;
    auto flag = [&](auto fn) { if (!whole(v, 0, 1)) return Err::docValue; a.change("undo.document", [&] { fn(v != 0); }); return Err::ok; };
    // Values that belong to the section with the caret.
    auto onSection = [&](auto fn, bool ok = true) {
        if (!ok) return Err::docValue;
        std::int32_t i = a.caretSection();
        Section probe = a.section();
        fn(probe);
        if (!sound(probe.page, probe)) return Err::docValue;
        a.change("undo.document", [&] { fn(mutableSection(a.document, i)); });
        return Err::ok;
    };
    double points = v * a.unit();
    auto length = [&](double PageSetup::* m, double least = 0) { return onSection([&](Section& s) { s.page.*m = points; }, points >= least && points <= 14400); };
    switch (id) {
        case docProp::firstPage: if (!whole(v, -1e6, 1e6)) return Err::docValue; a.change("undo.document", [&] { a.document.settings.firstPage = std::int32_t(v); }); return Err::ok;
        case viewMode:
            if (!whole(v, 0, 2)) return Err::docValue;
            a.view[viewMode] = std::int32_t(v);
            if (v != 0 && a.selection.story.frame != frameText) a.selectStory({});
            return Err::ok;
        case columnSeparators: if (!whole(v, 0, 1)) return Err::docValue; return onSection([&](Section& s) { s.separator = v != 0; });
        case differentFirst: if (!whole(v, 0, 1)) return Err::docValue; return onSection([&](Section& s) { s.page.differentFirst = v != 0; });
        case differentSides: if (!whole(v, 0, 1)) return Err::docValue; return onSection([&](Section& s) { s.page.differentSides = v != 0; });
        case widow: return flag([&](bool on) { a.document.settings.widow = on; });
        case docProp::unit: if (!whole(v, 0, 4)) return Err::docValue; a.change("undo.document", [&] { a.document.settings.unit = std::int32_t(v); }); return Err::ok;
        case defaultTab: if (points < 1 || points > 14400) return Err::docValue; a.change("undo.document", [&] { a.document.settings.defaultTab = points; }); return Err::ok;
        case language: if (!whole(v, 1, 1e6) || lcidOf(languageTagOf(std::int32_t(v))) != std::int32_t(v)) return Err::docValue; a.change("undo.document", [&] { a.document.settings.language = std::int32_t(v); }); return Err::ok;
        case columns: return onSection([&](Section& s) { s.columns = std::int32_t(v); }, whole(v, 1, 100));
        case columnSpace: return onSection([&](Section& s) { s.columnSpace = points; }, points >= 0);
        case binding: return length(&PageSetup::binding);
        case opposite: return flag([&](bool on) { a.document.settings.oppositePages = on; });
        case rightFirst: return flag([&](bool on) { a.document.settings.rightFirst = on; });
        case leftMargin: return length(&PageSetup::left);
        case rightMargin: return length(&PageSetup::right);
        case topMargin: return length(&PageSetup::top);
        case bottomMargin: return length(&PageSetup::bottom);
        case headerTop: return length(&PageSetup::headerTop);
        case headerBottom: return length(&PageSetup::headerBottom);
        case footerTop: return length(&PageSetup::footerTop);
        case footerBottom: return length(&PageSetup::footerBottom);
        case paperWidth: return onSection([&](Section& s) { s.page.width = points; s.page.dead = {}; }, points >= 20 && points <= 14400);
        case paperHeight: return onSection([&](Section& s) { s.page.height = points; s.page.dead = {}; }, points >= 20 && points <= 14400);
        case deadLeft: case deadTop: case printableWidth: case printableHeight: case dataSize: case undoSize: case columnWidth: return Err::docProperty;
        case linkColor: case visitedColor: if (!whole(v, -1, 0xFFFFFF)) return Err::docValue; a.change("undo.document", [&] { (id == linkColor ? a.document.settings.linkColor : a.document.settings.visitedColor) = std::int32_t(v); }); return Err::ok;
        case firstTop: return length(&PageSetup::firstTop);
        case firstBottom: return length(&PageSetup::firstBottom);
        case firstHeaderTop: return length(&PageSetup::firstHeaderTop);
        case firstHeaderBottom: return length(&PageSetup::firstHeaderBottom);
        case firstFooterTop: return length(&PageSetup::firstFooterTop);
        case firstFooterBottom: return length(&PageSetup::firstFooterBottom);
        case writing: return onSection([&](Section& s) { s.writing = Writing(int(v)); }, whole(v, 0, 2));
        case docProp::fit: if (!whole(v, 0, 2)) return Err::docValue; a.fit = std::int32_t(v); return Err::ok;
        case strictKinsoku: return flag([&](bool on) { a.document.settings.strictKinsoku = on; });
        case lineGrid: return onSection([&](Section& s) { s.grid = points; }, points >= 0 && points <= 1000);
        case pageOrder: return flag([&](bool on) { a.document.settings.pageOrder = on; });
        case hyphenation: return flag([&](bool on) { a.document.settings.hyphenation = on; });
        case hanging: return flag([&](bool on) { a.document.settings.hanging = on; });
        default:
            if (id < 0 || id >= docProp::count) return Err::docProperty;
            if (!whole(v, 0, 1)) return Err::docValue;
            a.view[std::size_t(id)] = std::int32_t(v);
            return Err::ok;
    }
}

// ---- sections ------------------------------------------------------------------------------------------------------------------------

Property sectionProperty(Area& a, std::int32_t n, int id) {
    if (n < 0 || n > std::int32_t(a.document.sections.size())) return {Err::parameter2};
    const Section& s = n ? *a.document.sections[std::size_t(n - 1)] : a.section();
    const PageSetup& p = s.page;
    auto length = [&](double points) { return Property{Err::ok, std::round(a.toUnit(points) * 1e6) / 1e6}; };
    switch (id) {
        case 1: return {Err::ok, double(s.writing)};
        case 2: return length(p.width);
        case 3: return length(p.height);
        case 4: return length(p.top);
        case 5: return length(p.bottom);
        case 6: return length(p.left);
        case 7: return length(p.right);
        case 8: return {Err::ok, double(s.columns)};
        case 9: return length(s.columnSpace);
        case 10: return {Err::ok, double(s.separator)};
        case 11: return {Err::ok, double(s.firstNumber.value_or(0))};
        case 12: return {Err::ok, double(s.numberFormat)};
        case 13: return {Err::ok, double(p.differentFirst)};
        case 14: return {Err::ok, double(p.differentSides)};
        case 15: return length(s.grid);
        default: return {Err::option};
    }
}
Err setSectionProperty(Area& a, std::int32_t n, int id, double v) {
    if (n < 0 || n > std::int32_t(a.document.sections.size())) return Err::parameter2;
    if (id < 1 || id > 15) return Err::option;
    std::int32_t at = n ? n - 1 : a.caretSection();
    double points = v * a.unit();
    bool ok = std::isfinite(v);
    switch (id) {
        case 1: ok = ok && whole(v, 0, 2); break;
        case 2: case 3: ok = ok && points >= 20 && points <= 14400; break;
        case 8: ok = ok && whole(v, 1, 100); break;
        case 10: case 13: case 14: ok = ok && whole(v, 0, 1); break;
        case 11: ok = ok && whole(v, 0, 1e6); break;
        case 12: ok = ok && whole(v, 0, 5); break;
        default: ok = ok && points >= 0 && points <= 14400;
    }
    if (!ok) return Err::optionValue;
    auto put = [&](Section& s) {
        PageSetup& p = s.page;
        switch (id) {
            case 1: s.writing = Writing(int(v)); break;
            case 2: p.width = points; p.dead = {}; break;
            case 3: p.height = points; p.dead = {}; break;
            case 4: p.top = points; break;
            case 5: p.bottom = points; break;
            case 6: p.left = points; break;
            case 7: p.right = points; break;
            case 8: s.columns = std::int32_t(v); break;
            case 9: s.columnSpace = points; break;
            case 10: s.separator = v != 0; break;
            case 11: if (v == 0) s.firstNumber.reset(); else s.firstNumber = std::int32_t(v); break;
            case 12: s.numberFormat = std::int32_t(v); break;
            case 13: p.differentFirst = v != 0; break;
            case 14: p.differentSides = v != 0; break;
            case 15: s.grid = points; break;
        }
    };
    Section probe = *a.document.sections[std::size_t(at)];
    put(probe);
    if (!sound(probe.page, probe)) return Err::optionValue;
    a.change("undo.section", [&] { put(mutableSection(a.document, at)); });
    return Err::ok;
}

// ---- tables ---------------------------------------------------------------------------------------------------------------------------

std::optional<TableSpan> selectedCells(Area& a) {
    Range r = a.range();
    auto from = cellAt(a.document, a.selection.story, r.first), to = cellAt(a.document, a.selection.story, r.empty() ? r.first : r.last);
    if (!from) return std::nullopt;
    TableSpan s{*from, from->row, from->column, from->row, from->column};
    const Table* t = tableAt(a.document, a.selection.story, from->table);
    if (!t) return std::nullopt;
    if (to && to->table == from->table) { s.top = std::min(from->row, to->row); s.bottom = std::max(from->row, to->row); s.left = std::min(from->column, to->column); s.right = std::max(from->column, to->column); }
    // A merged cell counts whole.
    for (std::int32_t y = s.top; y <= s.bottom; ++y) for (std::int32_t x = s.left; x <= s.right; ++x) { const Cell& c = t->rows[std::size_t(y)].cells[std::size_t(x)]; if (!c.covered) { s.bottom = std::max(s.bottom, y + c.rowSpan - 1); s.right = std::max(s.right, x + c.colSpan - 1); } }
    return s;
}
Property tableProperty(Area& a, int id) {
    auto s = selectedCells(a);
    if (!s) return {Err::notInTable};
    const Table& t = *tableAt(a.document, a.selection.story, s->cell.table);
    const Row& r = t.rows[std::size_t(s->cell.row)];
    const Cell& c = r.cells[std::size_t(s->cell.column)];
    auto length = [&](double points) { return Property{Err::ok, std::round(a.toUnit(points) * 1e6) / 1e6}; };
    switch (id) {
        case 1: return {Err::ok, double(t.rows.size())};
        case 2: return {Err::ok, double(t.columns.size())};
        case 3: return {Err::ok, double(t.headerRows)};
        case 4: return {Err::ok, double(t.splitRows)};
        case 5: return {Err::ok, double(t.align)};
        case 6: return length(t.columns[std::size_t(s->cell.column)]);
        case 7: return length(r.height);
        case 8: return {Err::ok, double(r.rule)};
        case 9: return {Err::ok, double(c.vertical)};
        case 10: return {Err::ok, double(c.shading)};
        case 11: case 12: case 13: case 14: return length(c.margins[std::size_t(id - 11)]);
        case 15: return length(c.border);
        case 16: return {Err::ok, double(c.borderColor)};
        case 17: return {Err::ok, double(c.colSpan > 1 || c.rowSpan > 1)};
        default: return {Err::option};
    }
}
Err setTableProperty(Area& a, int id, double v) {
    if (id < 1 || id > 17) return Err::option;
    auto s = selectedCells(a);
    if (!s) return Err::notInTable;
    const Table& now = *tableAt(a.document, a.selection.story, s->cell.table);
    double points = v * a.unit();
    bool ok = std::isfinite(v);
    switch (id) {
        case 1: case 2: return Err::option;       // to be read only
        case 3: ok = ok && whole(v, 0, double(now.rows.size())); break;
        case 4: case 17: ok = ok && whole(v, 0, 1); break;
        case 5: case 8: case 9: ok = ok && whole(v, 0, 2); break;
        case 6: ok = ok && points >= 1 && points <= 14400; break;
        case 10: case 16: ok = ok && whole(v, -1, 0xFFFFFF); break;
        case 15: ok = ok && points >= 0 && points <= 100; break;
        default: ok = ok && points >= 0 && points <= 14400;
    }
    if (!ok) return Err::optionValue;
    a.change("undo.table", [&] {
        updateTable(a.document, a.selection.story, s->cell.table, [&](Table& t) {
            auto cells = [&](auto fn) { for (std::int32_t y = s->top; y <= s->bottom; ++y) for (std::int32_t x = s->left; x <= s->right; ++x) fn(t.rows[std::size_t(y)].cells[std::size_t(x)]); };
            switch (id) {
                case 3: t.headerRows = std::int32_t(v); break;
                case 4: t.splitRows = v != 0; break;
                case 5: t.align = std::int32_t(v); break;
                case 6: for (std::int32_t x = s->left; x <= s->right; ++x) t.columns[std::size_t(x)] = points; break;
                case 7: for (std::int32_t y = s->top; y <= s->bottom; ++y) { Row& r = t.rows[std::size_t(y)]; r.height = points; if (!r.rule && points > 0) r.rule = 1; } break;
                case 8: for (std::int32_t y = s->top; y <= s->bottom; ++y) t.rows[std::size_t(y)].rule = std::int32_t(v); break;
                case 9: cells([&](Cell& c) { c.vertical = std::int32_t(v); }); break;
                case 10: cells([&](Cell& c) { c.shading = std::int32_t(v); }); break;
                case 11: case 12: case 13: case 14: cells([&](Cell& c) { c.margins[std::size_t(id - 11)] = points; }); break;
                case 15: cells([&](Cell& c) { c.border = points; }); break;
                case 16: cells([&](Cell& c) { c.borderColor = std::int32_t(std::max(0.0, v)); }); break;
                case 17: if (v != 0) mergeCells(t, s->top, s->left, s->bottom, s->right); else splitCell(t, s->cell.row, s->cell.column); break;
            }
        });
        if (id == 17) a.afterEdit(std::min(a.range().first, Flat(a.document, a.selection.story).length()));
    });
    return Err::ok;
}

// ---- style sheets ------------------------------------------------------------------------------------------------------------------------

static Style* styleAt(Area& a, std::int32_t n) { return n >= 1 && std::size_t(n) <= a.document.styles.size() ? &a.document.styles[std::size_t(n - 1)] : nullptr; }
Property styleProperty(Area& a, std::int32_t n, int id, bool& applied) {
    applied = false;
    Style* s = styleAt(a, n);
    if (!s) return {Err::stylesheet};
    if (id == prop::tabCount) { applied = !s->props.tabs().empty(); return {Err::ok, double(s->props.tabs().size())}; }
    if (!prop::known(id) || id == prop::style) return {Err::textProperty};
    applied = s->props.has(id == prop::fontNumber ? prop::font : id == prop::language ? prop::languageTag : id == prop::listLevel ? prop::listId : id);
    Props e = a.document.settings.defaults;
    e.merge(s->props);
    return {Err::ok, read(a, e, id)};
}
Err setStyleProperty(Area& a, std::int32_t n, int id, double v, bool apply) {
    if (!styleAt(a, n)) return Err::stylesheet;
    if (id == prop::style || !prop::known(id)) return Err::textProperty;
    if (apply) if (Err e = checkText(a, id, v); e != Err::ok) return e;
    a.change("undo.style", [&] {
        Props& p = styleAt(a, n)->props;
        if (apply) write(a, p, id, v);
        else if (id == prop::fontNumber) p.unset(prop::font).unset(prop::fontEast).unset(prop::fontComplex);
        else if (id == prop::language) p.unset(prop::languageTag);
        else if (id == prop::listLevel) p.unset(prop::listId).unset(id);
        else p.unset(id);
    });
    return Err::ok;
}
// What a style sheet sets, split into what paragraphs and what characters take.
static std::pair<Props, Props> parts(const Style& s) {
    Props p, c;
    for (const Props::Item& i : s.props.items()) {
        Props& to = prop::ofParagraph(i.id) ? p : c;
        if (i.id == prop::tabs) to.setTabs(i.tabs); else if (!i.s.empty()) to.set(i.id, i.s); else to.set(i.id, i.n);
    }
    return {p, c};
}
Err applyStyle(Area& a, std::int32_t n) {
    Style* s = styleAt(a, n);
    if (!s) return Err::stylesheet;
    Style st = *s;
    a.change("undo.style", [&] {
        auto [p, c] = parts(st);
        if (!st.paragraph) { a.setCharacters([&](Props& q) { q.merge(c).set(prop::style, st.id); }); return; }
        formatParagraphs(a.document, a.selection.story, a.range(), [&](Paragraph& q) {      // whole paragraphs
            Props r = *q.props;
            q.props = share(r.merge(p).set(prop::style, st.id));
            for (Run& u : q.runs) { Props k = *u.props; u.props = share(k.merge(c).unset(prop::style)); }
        });
        a.afterEdit(a.selection.caret);
    });
    return Err::ok;
}
// Calls fn for the paragraphs and runs that a style sheet is assigned to.
static void eachUse(Document& d, const std::string& id, const std::function<void(Paragraph&, Run*)>& fn) {
    detail::eachStory(d, [&](const StoryRef& r) {
        formatParagraphs(d, r, {0, 1 << 30}, [&](Paragraph& p) {
            if (p.props->text(prop::style) == id) fn(p, nullptr);
            for (Run& u : p.runs) if (u.props->text(prop::style) == id) fn(p, &u);
        });
    });
}
Err updateStyle(Area& a, std::int32_t n) {
    Style* s = styleAt(a, n);
    if (!s) return Err::stylesheet;
    Style st = *s;
    Selection keep = a.selection;
    a.change("undo.style", [&] {
        auto [p, c] = parts(st);
        eachUse(a.document, st.id, [&](Paragraph& q, Run* u) {
            if (u) { Props k = *u->props; u->props = share(k.merge(c)); return; }
            Props r = *q.props;
            q.props = share(r.merge(p));
            for (Run& x : q.runs) if (!x.props->has(prop::style)) { Props k = *x.props; x.props = share(k.merge(c)); }
        });
    });
    a.selection = keep;
    return Err::ok;
}
Err deleteStyle(Area& a, std::int32_t n) {
    Style* s = styleAt(a, n);
    if (!s) return Err::stylesheet;
    if (s->reserved) return Err::reservedStylesheet;
    std::string id = s->id;
    Selection keep = a.selection;
    a.change("undo.style", [&] {
        eachUse(a.document, id, [](Paragraph& q, Run* u) { PropsPtr& p = u ? u->props : q.props; Props r = *p; p = share(r.unset(prop::style)); });
        a.document.styles.erase(a.document.styles.begin() + (n - 1));
    });
    a.selection = keep;
    return Err::ok;
}

}  // namespace wr
