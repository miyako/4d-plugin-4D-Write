// The commands that the original did not have (section 8 of DESIGN.md).
#include "Internal.h"
#include "core/Json.h"
#include <algorithm>
#include <cmath>

namespace wr::detail {
namespace {
using K = Object::Kind;

bool inBody(Area& a) { return a.selection.story.frame == frameText && a.selection.story.note.empty(); }
void insertTableCommand(Ctx& c) {
    Area& a = c.open();
    std::int32_t rows = c.i(1), columns = c.i(2);
    require(rows >= 1 && rows <= 10000, Err::parameter2);
    require(columns >= 1 && columns <= 100, Err::parameter3);
    double width = textWidth(a.section());
    if (auto in = cellAt(a.document, a.selection.story, a.selection.caret)) { const Table& t = *tableAt(a.document, a.selection.story, in->table); width = std::max(20.0, t.columns[std::size_t(in->column)] - 8); }
    a.change("undo.table", [&] {
        PropsPtr look = a.look().props;
        a.removeSelection();
        std::int32_t at = a.selection.caret;
        std::size_t depth; { const Flat& f = a.flat(); depth = f.entries()[f.indexAt(at)].path.steps.size(); }
        insertTable(a.document, a.selection.story, at, makeTable(rows, columns, width, look));
        ++a.version;
        // The caret goes to the first cell.
        const Flat& f = a.flat();
        std::int32_t to = at;
        for (const Entry& e : f.entries()) if (e.start >= at && e.path.steps.size() > depth) { to = e.start; break; }
        a.afterEdit(to);
    });
}
void setTable(Ctx& c) { check(setTableProperty(c.open(), c.i(1), c.d(2))); }
void getTable(Ctx& c) { Property p = tableProperty(c.look(), c.i(1)); check(p.error); c.result(Arg{p.value}); }
void sectionBreak(Ctx& c) {
    Area& a = c.open();
    std::int32_t kind = c.i(1);
    require(kind >= 0 && kind <= 3, Err::parameter2);
    require(inBody(a) && !cellAt(a.document, a.selection.story, a.selection.caret), Err::unavailable);
    a.change("undo.section", [&] { a.removeSelection(); std::int32_t at = a.selection.caret; insertSection(a.document, at, kind); ++a.version; a.afterEdit(std::min(at + 1, a.length())); });
}
void setSection(Ctx& c) { check(setSectionProperty(c.open(), c.i(1), c.i(2), c.d(3))); }
void getSection(Ctx& c) { Property p = sectionProperty(c.look(), c.i(1), c.i(2)); check(p.error); c.result(Arg{p.value}); }
void setRuby(Ctx& c) {
    Area& a = c.open();
    std::u16string t = toUtf16(c.s(1));
    std::int32_t align = c.i(2);
    require(align >= 0 && align <= 3, Err::parameter3);
    Range r = a.range();
    require(!r.empty(), Err::selection);
    const Flat& f = a.flat();
    require(f.indexAt(r.first) == f.indexAt(r.last) || t.empty(), Err::selection);       // a reading belongs to one paragraph
    std::shared_ptr<const Ruby> ruby = t.empty() ? nullptr : std::make_shared<const Ruby>(Ruby{t, align});
    a.change("undo.ruby", [&] { formatCharacters(a.document, a.selection.story, r, [&](Run& x) { x.ruby = ruby; }); ++a.version; });
}
void footnote(Ctx& c) {
    Area& a = c.open();
    require(inBody(a), Err::unavailable);
    Object o;
    o.kind = K::footnote;
    o.id = newId('o');
    Props small = a.document.settings.defaults;
    Run look;
    look.props = share(Props{}.set(prop::size, std::max(6.0, std::round(small.get(prop::size) * 0.83))));
    o.note = std::make_shared<const Blocks>(fragmentOfText(toUtf16(c.s(1)), look, share({})));
    a.change("undo.insert", [&] { a.selection.anchor = a.selection.caret = a.range().last; a.insert(std::move(o)); });
}
void bookmark(Ctx& c) {
    Area& a = c.open();
    std::string name = trim(c.s(1));
    require(!name.empty() && name.size() <= 255, Err::parameter2);
    Range r = a.range();
    a.change("undo.insert", [&] {
        // A name is used once: the bookmark moves.
        eachStory(a.document, [&](const StoryRef& s) {
            Flat f(a.document, s);
            for (const Entry& e : f.entries()) if (std::any_of(e.paragraph->bookmarks.begin(), e.paragraph->bookmarks.end(), [&](const Bookmark& b) { return sameName(b.name, name); })) { Paragraph p = *e.paragraph; std::erase_if(p.bookmarks, [&](const Bookmark& b) { return sameName(b.name, name); }); updateParagraph(a.document, s, e.path, std::make_shared<const Paragraph>(std::move(p))); }
        });
        Flat f(a.document, a.selection.story);
        const Entry& e = f.entries()[f.indexAt(r.first)];
        Paragraph p = *e.paragraph;
        p.bookmarks.push_back({newId('b'), name, r.first - e.start, std::min(r.last - e.start, p.length())});
        updateParagraph(a.document, a.selection.story, e.path, std::make_shared<const Paragraph>(std::move(p)));
        ++a.version;
    });
}
void toc(Ctx& c) { Area& a = c.open(); require(inBody(a), Err::unavailable); Object o; o.kind = K::toc; o.id = newId('o'); a.change("undo.insert", [&] { a.insert(std::move(o)); }); }

std::int32_t styleNamed(Area& a, const std::string& name) { for (std::size_t i = 0; i < a.document.styles.size(); ++i) if (sameName(a.document.styles[i].name, name)) return std::int32_t(i) + 1; return 0; }
constexpr const char* kRules[] = {"multiple", "atLeast", "exact"};
Props selectionProps(Area& a, bool paragraph) {
    const Flat& f = a.flat();
    Range r = a.range();
    const Entry& e = f.entries()[f.indexAt(r.last > r.first ? r.last - 1 : r.last)];
    return paragraph ? *e.paragraph->props : *(r.empty() ? a.look() : e.paragraph->runAt(r.last - e.start)).props;
}
// The attribute's scope and name. Unknown pairs are errors of their parameters.
enum class A { language, documentLanguage, alt, characterStyle, paragraphStyle, title, description, rule, alpha };
A attribute(Ctx& c) {
    std::string s = lower(trim(c.s(1))), n = lower(trim(c.s(2)));
    static const char* scopes[] = {"text", "paragraph", "section", "document", "table", "cell", "picture"};
    require(std::any_of(std::begin(scopes), std::end(scopes), [&](const char* x) { return s == x; }), Err::parameter2);
    if (s == "text") { if (n == "language") return A::language; if (n == "stylename") return A::characterStyle; if (n == "textcoloralpha") return A::alpha; }
    if (s == "paragraph") { if (n == "stylename") return A::paragraphStyle; if (n == "linespacingrule") return A::rule; }
    if (s == "document" && n == "language") return A::documentLanguage;
    if (s == "table") { if (n == "tabletitle") return A::title; if (n == "tabledescription") return A::description; }
    if (s == "picture" && n == "alttext") return A::alt;
    fail(Err::parameter3);
}
void setAttribute(Ctx& c) {
    Area& a = c.open();
    std::string v = c.s(3);
    switch (attribute(c)) {
        case A::language: {
            require(v.size() <= 35 && std::all_of(v.begin(), v.end(), [](char x) { return std::isalnum(static_cast<unsigned char>(x)) || x == '-'; }), Err::parameter4);
            a.change("undo.format", [&] { a.setCharacters([&](Props& p) { if (v.empty()) p.unset(prop::languageTag); else p.set(prop::languageTag, v); }); });
            return;
        }
        case A::documentLanguage: { std::int32_t l = lcidOf(v); require(l > 0, Err::parameter4); check(setDocumentProperty(a, docProp::language, l)); return; }
        case A::characterStyle: case A::paragraphStyle: { std::int32_t n = styleNamed(a, v); require(n > 0, Err::stylesheet); check(applyStyle(a, n)); return; }
        case A::rule: {
            std::int32_t rule = -1;
            for (int i = 0; i < 3; ++i) if (lower(kRules[i]) == lower(trim(v))) rule = i;
            require(rule >= 0, Err::parameter4);
            a.change("undo.format", [&] { a.setParagraphs([&](Props& p) {
                bool points = p.get(prop::spacingRule) != 0;
                if (points != (rule != 0)) p.set(prop::lineSpacing, rule ? std::round(p.get(prop::lineSpacing) * 14.4) : 1.0);          // lines and points do not convert exactly
                if (rule) p.set(prop::spacingRule, rule); else p.unset(prop::spacingRule);
            }); });
            return;
        }
        case A::alpha: {
            char* end = nullptr;
            double x = json::readNumber(v.c_str(), &end);
            require(!v.empty() && end && !*end && x >= 0 && x <= 1, Err::parameter4);
            a.change("undo.format", [&] { a.setCharacters([&](Props& p) { if (x >= 1) p.unset(prop::colorAlpha); else p.set(prop::colorAlpha, x); }); });
            return;
        }
        case A::title: case A::description: {
            bool title = attribute(c) == A::title;
            auto s = selectedCells(a);
            require(s.has_value(), Err::notInTable);
            a.change("undo.table", [&] { updateTable(a.document, a.selection.story, s->cell.table, [&](Table& t) { (title ? t.title : t.description) = v; }); ++a.version; });
            return;
        }
        case A::alt: {
            if (std::int32_t n = a.selectedPicture()) { a.change("undo.picture", [&] { a.pagePicture(n)->alt = v; }); return; }
            ObjectPtr o = a.selectedObject();
            require(o && o->kind == K::picture, Err::noPicture);
            Object x = *o;
            x.alt = v;
            a.change("undo.picture", [&] { replaceObject(a.document, a.selection.story, a.range().first, std::make_shared<const Object>(x)); ++a.version; });
            return;
        }
    }
}
void getAttribute(Ctx& c) {
    Area& a = c.look();
    std::string v;
    switch (attribute(c)) {
        case A::language: v = selectionProps(a, false).text(prop::languageTag); if (v.empty()) v = languageTagOf(a.document.settings.language); break;
        case A::documentLanguage: v = languageTagOf(a.document.settings.language); break;
        case A::characterStyle: if (const Style* s = a.document.style(selectionProps(a, false).text(prop::style))) v = s->name; break;
        case A::paragraphStyle: if (const Style* s = a.document.style(selectionProps(a, true).text(prop::style))) v = s->name; break;
        case A::rule: v = kRules[std::clamp(int(selectionProps(a, true).get(prop::spacingRule)), 0, 2)]; break;
        case A::alpha: { Props p = selectionProps(a, false); double x = p.has(prop::colorAlpha) ? p.get(prop::colorAlpha) : 1; char b[32]; std::snprintf(b, sizeof b, "%g", x); v = b; break; }
        case A::title: case A::description: { auto s = selectedCells(a); require(s.has_value(), Err::notInTable); const Table* t = tableAt(a.document, a.selection.story, s->cell.table); v = attribute(c) == A::title ? t->title : t->description; break; }
        case A::alt: {
            if (std::int32_t n = a.selectedPicture()) { v = a.pagePicture(n)->alt; break; }
            ObjectPtr o = a.selectedObject();
            require(o && o->kind == K::picture, Err::noPicture);
            v = o->alt;
        }
    }
    c.result(Arg{v});
}
void importReport(Ctx& c) { Area& a = c.look(); c.result(Arg{(a.report.isObject() ? a.report : Report{}.toJson()).dump()}); }
void eventInfoCommand(Ctx& c) { Area& a = c.look(); require(a.eventInfo.isObject(), Err::noEvent); c.result(Arg{a.eventInfo.dump()}); }
void validate(Ctx& c) { c.look(); AreaPtr p = c.area; json::Value v = c.unlocked([&] { return validateReferences(c.host, p); }); c.result(Arg{v.dump()}); }

const Command kCommands[] = {
    {"WR INSERT TABLE", insertTableCommand}, {"WR SET TABLE PROPERTY", setTable}, {"WR Get table property", getTable}, {"WR INSERT SECTION BREAK", sectionBreak}, {"WR SET SECTION PROPERTY", setSection}, {"WR Get section property", getSection},
    {"WR SET RUBY", setRuby}, {"WR INSERT FOOTNOTE", footnote}, {"WR INSERT BOOKMARK", bookmark}, {"WR INSERT TOC", toc}, {"WR SET ATTRIBUTE", setAttribute}, {"WR Get attribute", getAttribute}, {"WR Get import report", importReport},
    {"WR Get event info", eventInfoCommand}, {"WR Validate references", validate}};
}  // namespace
std::span<const Command> extensionHandlers() { return kCommands; }
}  // namespace wr::detail
