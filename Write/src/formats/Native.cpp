// The native package: a ZIP with document.json and the pictures (section 11 of DESIGN.md).
#include "Formats.h"
#include "Zip.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "render/Render.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wr {
using json::Value;
namespace {

constexpr const char* kMime = "application/vnd.4d.write";
struct Bad { Err e; std::string text; };

std::string colorText(double v) { char b[16]; std::snprintf(b, sizeof b, "#%06X", unsigned(v) & 0xFFFFFF); return v < 0 ? "auto" : b; }
double colorOf(const Value& v) {
    const std::string& s = v.string();
    if (s.size() < 7 || s[0] != '#') return -1;
    char* e = nullptr;
    const std::string digits = s.substr(1, 6);
    unsigned long n = std::strtoul(digits.c_str(), &e, 16);
    return e && *e ? -1 : double(n);
}
struct Name { int id; const char* name; };
const Name kNames[] = {
    {prop::bold, "bold"}, {prop::italic, "italic"}, {prop::shadow, "shadow"}, {prop::strike, "strikethrough"}, {prop::underline, "underline"}, {prop::script, "script"}, {prop::caps, "caps"}, {prop::size, "size"},
    {prop::color, "color"}, {prop::backColor, "background"}, {prop::strikeColor, "strikethroughColor"}, {prop::underlineColor, "underlineColor"}, {prop::shadowColor, "shadowColor"}, {prop::linkLook, "linkAppearance"}, {prop::style, "style"}, {prop::user, "user"},
    {prop::align, "align"}, {prop::lineSpacing, "lineSpacing"}, {prop::bullet, "bullet"}, {prop::left, "leftMargin"}, {prop::indent, "firstIndent"}, {prop::right, "rightMargin"}, {prop::borderBack, "fill"}, {prop::borderColor, "borderColor"}, {prop::borderStyle, "borderStyle"},
    {prop::borderLeft, "borderLeft"}, {prop::borderRight, "borderRight"}, {prop::borderInTop, "borderInsideTop"}, {prop::borderInBottom, "borderInsideBottom"}, {prop::borderSpace, "borderSpacing"}, {prop::borderTop, "borderTop"}, {prop::borderBottom, "borderBottom"},
    {prop::highlight, "highlight"}, {prop::spaceBefore, "spaceBefore"}, {prop::spaceAfter, "spaceAfter"}, {prop::outline, "outlineLevel"}, {prop::keepNext, "keepWithNext"}, {prop::keepLines, "keepLines"}, {prop::widow, "widowControl"}, {prop::spacing, "characterSpacing"},
    {prop::kerning, "kerning"}, {prop::ligatures, "ligatures"}, {prop::emphasis, "emphasisMark"}, {prop::orientation, "orientation"}, {prop::tateChuYoko, "tateChuYoko"}, {prop::language, "languageCode"}, {prop::listLevel, "listLevel"}, {prop::listRestart, "listRestart"},
    {prop::font, "font"}, {prop::fontEast, "fontEastAsian"}, {prop::fontComplex, "fontComplex"}, {prop::languageTag, "language"}, {prop::colorAlpha, "colorAlpha"}, {prop::spacingRule, "lineSpacingRule"}, {prop::tabs, "tabs"}, {prop::listId, "list"},
    {prop::pageBreakBefore, "pageBreakBefore"}, {prop::rtl, "rightToLeft"}, {prop::listFormat, "listFormat"}};
bool isText(int id) { return id == prop::font || id == prop::fontEast || id == prop::fontComplex || id == prop::languageTag || id == prop::style || id == prop::listId; }

Value propsToJson(const Props& p) {
    Value o = Value::object();
    for (const Props::Item& i : p.items()) {
        const char* name = nullptr;
        for (const Name& n : kNames) if (n.id == i.id) name = n.name;
        if (!name) continue;
        if (i.id == prop::tabs) {
            Value a = Value::array();
            static const char* align[] = {"", "left", "center", "right", "decimal", "separator"};
            for (const Tab& t : i.tabs) { Value x = Value::object(); x.set("position", t.at); x.set("align", align[std::clamp(t.align, 1, 5)]); if (!t.leader.empty()) x.set("leader", toUtf8(t.leader)); a.push(std::move(x)); }
            o.set(name, std::move(a));
        } else if (isText(i.id)) o.set(name, i.s);
        else if (prop::isColor(i.id)) o.set(name, colorText(i.n));
        else o.set(name, i.n);
    }
    return o;
}
Props propsFromJson(const Value& o) {
    Props p;
    for (const auto& [k, v] : o.members()) for (const Name& n : kNames) if (k == n.name) {
        if (n.id == prop::tabs) {
            std::vector<Tab> t;
            for (const Value& x : v.items()) {
                const std::string& a = x["align"].string();
                Tab b{x["position"].number(), a == "center" ? 2 : a == "right" ? 3 : a == "decimal" ? 4 : a == "separator" ? 5 : 1, toUtf16(x["leader"].string())};
                if (std::isfinite(b.at) && t.size() < 1000) t.push_back(std::move(b));
            }
            p.setTabs(std::move(t));
        } else if (isText(n.id)) { if (v.isString()) p.set(n.id, v.string()); }
        else if (prop::isColor(n.id)) p.set(n.id, colorOf(v));
        else if (v.isNumber() && std::isfinite(v.number()) && std::fabs(v.number()) < 1e10) p.set(n.id, std::clamp(v.number(), n.id == prop::size ? 0.5 : -2147483648.0, n.id == prop::size ? 4000.0 : 2147483647.0));
        break;
    }
    return p;
}
const char* const kKinds[] = {"field", "expression", "pageNumber", "pageCount", "dateTime", "html", "rtf", "picture", "footnote", "tableOfContents"};
template <std::size_t N> Value four(const std::array<double, N>& a) { Value v = Value::array(); for (double x : a) v.push(x); return v; }
std::array<double, 4> four(const Value& v, std::array<double, 4> other) { if (v.size() == 4) for (std::size_t i = 0; i < 4; ++i) other[i] = v.items()[i].number(other[i]); return other; }

Value blocksToJson(const Blocks&);
Value objectToJson(const Object& o) {
    Value v = Value::object();
    using K = Object::Kind;
    if (o.kind == K::picture) v.set("type", "picture"); else if (o.kind == K::footnote) v.set("type", "footnote"); else { v.set("type", "reference"); }
    v.set("id", o.id);
    if (o.kind != K::picture && o.kind != K::footnote) v.set("kind", kKinds[int(o.kind)]);
    if (o.kind == K::field) { Value f = Value::object(); f.set("table", o.table); f.set("field", o.field); f.set("tableName", o.tableName); f.set("fieldName", o.fieldName); v.set("field", std::move(f)); }
    if (!o.source.empty()) v.set("source", o.source);
    if (!o.format.empty()) v.set("format", o.format);
    if (o.dateFormat) v.set("dateFormat", o.dateFormat);
    if (o.timeFormat) v.set("timeFormat", o.timeFormat);
    if (o.numberFormat) v.set("numberFormat", o.numberFormat);
    if (!o.cached.empty()) v.set("cached", o.cached);
    if (o.kind == K::picture) {
        v.set("asset", o.asset); v.set("width", o.width); v.set("height", o.height);
        if (o.rotation != 0) v.set("rotation", o.rotation);
        if (o.crop != std::array<double, 4>{}) v.set("crop", four(o.crop));
        if (!o.lockAspect) v.set("lockAspect", false);
    }
    if (!o.alt.empty()) v.set("alt", o.alt);
    if (o.note) v.set("blocks", blocksToJson(*o.note));
    return v;
}
Value inlinesToJson(const Paragraph& p) {
    Value out = Value::array();
    std::int32_t at = 0;
    std::size_t object = 0;
    for (std::size_t r = 0; r < p.runs.size();) {
        auto link = p.runs[r].link;
        Value inner = Value::array();
        do {
            const Run& run = p.runs[r];
            Value parts = Value::array(), look = propsToJson(*run.props);
            auto put = [&](Value v) { if (look.size()) v.set("props", look); parts.push(std::move(v)); };
            std::u16string text;
            auto flush = [&] { if (text.empty()) return; Value v = Value::object(); v.set("type", "text"); v.set("text", toUtf8(text)); put(std::move(v)); text.clear(); };
            for (std::int32_t i = at; i < at + run.length; ++i) {
                char16_t c = p.text[std::size_t(i)];
                if (c == kObject) { flush(); if (object < p.objects.size()) put(objectToJson(*p.objects[object++])); }
                else if (c == kLineBreak || c == kPageBreak || c == kColumnBreak) { flush(); Value v = Value::object(); v.set("type", "break"); v.set("kind", c == kLineBreak ? "line" : c == kPageBreak ? "page" : "column"); put(std::move(v)); }
                else text += c;
            }
            flush();
            at += run.length;
            if (run.ruby && run.length) { Value v = Value::object(); v.set("type", "ruby"); v.set("text", toUtf8(run.ruby->text)); if (run.ruby->align) v.set("align", run.ruby->align); v.set("inlines", std::move(parts)); inner.push(std::move(v)); }
            else for (Value& v : parts.items()) inner.push(std::move(v));
            ++r;
        } while (r < p.runs.size() && link && p.runs[r].link == link);
        if (link && inner.size()) {
            static const char* types[] = {"method", "url", "document", "bookmark"};
            Value v = Value::object();
            v.set("type", "hyperlink"); v.set("kind", types[std::clamp(link->type, 0, 3)]); v.set("target", link->target);
            if (link->value) v.set("value", link->value);
            if (link->visited) v.set("visited", true);
            v.set("inlines", std::move(inner));
            out.push(std::move(v));
        } else for (Value& v : inner.items()) out.push(std::move(v));
    }
    return out;
}
Value blocksToJson(const Blocks& b) {
    Value a = Value::array();
    for (const Block& k : b.items) {
        Value v = Value::object();
        if (auto* pp = std::get_if<ParagraphPtr>(&k)) {
            const Paragraph& p = **pp;
            v.set("id", p.id); v.set("type", "paragraph");
            if (!p.props->empty()) v.set("props", propsToJson(*p.props));
            v.set("inlines", inlinesToJson(p));
            if (p.text.empty() && !p.runs.empty() && !p.runs[0].props->empty()) v.set("look", propsToJson(*p.runs[0].props));
            if (!p.bookmarks.empty()) { Value m = Value::array(); for (const Bookmark& x : p.bookmarks) { Value y = Value::object(); y.set("id", x.id); y.set("name", x.name); y.set("first", x.first); y.set("last", x.last); m.push(std::move(y)); } v.set("bookmarks", std::move(m)); }
        } else {
            const Table& t = *std::get<TablePtr>(k);
            static const char* aligns[] = {"left", "center", "right"};
            static const char* rules[] = {"auto", "atLeast", "exact"};
            static const char* sides[] = {"top", "middle", "bottom"};
            v.set("id", t.id); v.set("type", "table");
            Value w = Value::array();
            for (double c : t.columns) w.push(c);
            v.set("columns", std::move(w));
            if (t.headerRows) v.set("headerRows", t.headerRows);
            if (t.align) v.set("align", aligns[std::clamp(t.align, 0, 2)]);
            if (!t.splitRows) v.set("splitRows", false);
            if (t.indent != 0) v.set("indent", t.indent);
            if (!t.title.empty()) v.set("title", t.title);
            if (!t.description.empty()) v.set("description", t.description);
            if (!t.style.empty()) v.set("style", t.style);
            Value rows = Value::array();
            for (const Row& r : t.rows) {
                Value y = Value::object();
                y.set("id", r.id);
                if (r.height > 0) y.set("height", r.height);
                if (r.rule) y.set("heightRule", rules[std::clamp(r.rule, 0, 2)]);
                Value cells = Value::array();
                for (const Cell& c : r.cells) {
                    Value x = Value::object();
                    x.set("id", c.id);
                    if (c.covered) { x.set("covered", true); cells.push(std::move(x)); continue; }
                    if (c.colSpan > 1) x.set("colSpan", c.colSpan);
                    if (c.rowSpan > 1) x.set("rowSpan", c.rowSpan);
                    if (c.vertical) x.set("verticalAlign", sides[std::clamp(c.vertical, 0, 2)]);
                    if (c.shading >= 0) x.set("shading", colorText(c.shading));
                    if (c.borderColor) x.set("borderColor", colorText(c.borderColor));
                    if (c.border != 0.5) x.set("borderWidth", c.border);
                    if (c.margins != std::array<double, 4>{2, 4, 2, 4}) x.set("margins", four(c.margins));
                    x.set("blocks", blocksToJson(c.content));
                    cells.push(std::move(x));
                }
                y.set("cells", std::move(cells));
                rows.push(std::move(y));
            }
            v.set("rows", std::move(rows));
        }
        a.push(std::move(v));
    }
    return a;
}

struct Reader {
    int depth = 0;
    std::string id(const Value& v, char kind) const { return v["id"].isString() && !v["id"].string().empty() && v["id"].string().size() < 200 ? v["id"].string() : newId(kind); }
    ObjectPtr object(const Value& v) {
        auto o = std::make_shared<Object>();
        using K = Object::Kind;
        const std::string& t = v["type"].string();
        o->id = id(v, 'o');
        if (t == "picture") o->kind = K::picture; else if (t == "footnote") o->kind = K::footnote;
        else { bool known = false; for (int i = 0; i < 10; ++i) if (v["kind"].string() == kKinds[i]) { o->kind = K(i); known = true; } if (!known) return nullptr; }
        const Value& f = v["field"];
        o->table = f["table"].integer(); o->field = f["field"].integer(); o->tableName = f["tableName"].string(); o->fieldName = f["fieldName"].string();
        o->source = v["source"].string(); o->format = v["format"].string(); o->cached = v["cached"].string(); o->alt = v["alt"].string(); o->asset = v["asset"].string();
        o->dateFormat = v["dateFormat"].integer(); o->timeFormat = v["timeFormat"].integer(); o->numberFormat = v["numberFormat"].integer();
        o->width = std::clamp(v["width"].number(), 0.0, 1e5); o->height = std::clamp(v["height"].number(), 0.0, 1e5); o->rotation = std::fmod(v["rotation"].number(), 360);
        o->crop = four(v["crop"], {}); o->lockAspect = v["lockAspect"].boolean(true);
        if (o->kind == K::footnote) o->note = std::make_shared<const Blocks>(blocks(v["blocks"]));
        return o;
    }
    void inlines(const Value& a, Paragraph& p, const std::shared_ptr<const Link>& link, const std::shared_ptr<const Ruby>& ruby) {
        if (++depth > 40) throw Bad{Err::limit, "nesting"};
        for (const Value& v : a.items()) {
            const std::string& t = v["type"].string();
            if (t == "hyperlink") {
                const std::string& k = v["kind"].string();
                inlines(v["inlines"], p, std::make_shared<const Link>(Link{k == "method" ? 0 : k == "document" ? 2 : k == "bookmark" ? 3 : 1, v["target"].string(), v["value"].integer(), v["visited"].boolean()}), ruby);
                continue;
            }
            if (t == "ruby") { inlines(v["inlines"], p, link, std::make_shared<const Ruby>(Ruby{toUtf16(v["text"].string()), std::clamp(v["align"].integer(), 0, 3)})); continue; }
            std::u16string s;
            if (t == "text") { for (char16_t c : toUtf16(v["text"].string())) if (c >= 0x20 ? c != kObject : c == u'\t') s += c; }
            else if (t == "break") { const std::string& k = v["kind"].string(); s = k == "page" ? kPageBreak : k == "column" ? kColumnBreak : kLineBreak; }
            else if (t == "reference" || t == "picture" || t == "footnote") { if (auto o = object(v)) { p.objects.push_back(std::move(o)); s = kObject; } }
            if (s.empty()) continue;
            p.runs.push_back({std::int32_t(s.size()), share(propsFromJson(v["props"])), link, ruby});
            p.text += s;
        }
        --depth;
    }
    Blocks blocks(const Value& a) {
        if (++depth > Limits::nesting / 4) throw Bad{Err::limit, "nesting"};
        Blocks b;
        for (const Value& v : a.items()) {
            if (v["type"].string() == "table") {
                Table t;
                t.id = id(v, 't');
                if (v["columns"].size() > Limits::columns) throw Bad{Err::limit, "table columns"};
                if (v["rows"].size() > Limits::rows) throw Bad{Err::limit, "table rows"};
                for (const Value& c : v["columns"].items()) t.columns.push_back(std::clamp(c.number(72), 1.0, 1e5));
                const std::string& al = v["align"].string();
                t.headerRows = v["headerRows"].integer(); t.align = al == "center" ? 1 : al == "right" ? 2 : 0; t.splitRows = v["splitRows"].boolean(true); t.indent = std::clamp(v["indent"].number(), -1e4, 1e4);
                t.title = v["title"].string(); t.description = v["description"].string(); t.style = v["style"].string();
                for (const Value& y : v["rows"].items()) {
                    Row r;
                    r.id = id(y, 'r');
                    const std::string& u = y["heightRule"].string();
                    r.height = std::clamp(y["height"].number(), 0.0, 1e5); r.rule = u == "atLeast" ? 1 : u == "exact" ? 2 : 0;
                    for (const Value& x : y["cells"].items()) {
                        Cell c;
                        c.id = id(x, 'c');
                        const std::string& s = x["verticalAlign"].string();
                        c.colSpan = std::max(1, x["colSpan"].integer(1)); c.rowSpan = std::max(1, x["rowSpan"].integer(1)); c.vertical = s == "middle" ? 1 : s == "bottom" ? 2 : 0;
                        if (x.has("shading")) c.shading = std::int32_t(colorOf(x["shading"]));
                        if (x.has("borderColor")) c.borderColor = std::int32_t(std::max(0.0, colorOf(x["borderColor"])));
                        c.border = std::clamp(x["borderWidth"].number(0.5), 0.0, 100.0); c.margins = four(x["margins"], c.margins);
                        c.content = x.has("blocks") ? blocks(x["blocks"]) : emptyBlocks();
                        r.cells.push_back(std::move(c));
                    }
                    t.rows.push_back(std::move(r));
                }
                if (t.rows.empty() || t.columns.empty()) continue;
                tidy(t);
                b.items.push_back(std::make_shared<const Table>(std::move(t)));
                continue;
            }
            Paragraph p;
            p.id = id(v, 'p');
            p.props = share(propsFromJson(v["props"]));
            inlines(v["inlines"], p, nullptr, nullptr);
            if (p.runs.empty()) p.runs.push_back({0, share(propsFromJson(v["look"])), nullptr, nullptr});
            for (const Value& m : v["bookmarks"].items()) { std::int32_t x = std::clamp(m["first"].integer(), 0, p.length()); p.bookmarks.push_back({id(m, 'b'), m["name"].string(), x, std::clamp(m["last"].integer(), x, p.length())}); }
            normalize(p);
            b.items.push_back(std::make_shared<const Paragraph>(std::move(p)));
        }
        if (b.items.empty() || b.items.back().index() != 0) b.items.push_back(makeParagraph(u""));
        --depth;
        return b;
    }
};

Value pageToJson(const PageSetup& p) {
    Value v = Value::object();
    v.set("width", p.width); v.set("height", p.height); v.set("margins", four(std::array<double, 4>{p.top, p.right, p.bottom, p.left}));
    v.set("header", four(std::array<double, 2>{p.headerTop, p.headerBottom})); v.set("footer", four(std::array<double, 2>{p.footerTop, p.footerBottom}));
    if (p.binding != 0) v.set("binding", p.binding);
    if (p.facing) v.set("facingPages", true);
    if (p.differentFirst) v.set("differentFirstPage", true);
    if (p.differentSides) v.set("differentLeftRight", true);
    v.set("firstPage", four(std::array<double, 6>{p.firstTop, p.firstBottom, p.firstHeaderTop, p.firstHeaderBottom, p.firstFooterTop, p.firstFooterBottom}));
    if (p.dead != std::array<double, 4>{}) v.set("deadMargins", four(p.dead));
    return v;
}
PageSetup pageFromJson(const Value& v) {
    PageSetup p;
    auto n = [](const Value& x, double other) { double d = x.number(other); return std::isfinite(d) ? std::clamp(d, 0.0, 14400.0) : other; };
    p.width = std::max(20.0, n(v["width"], p.width)); p.height = std::max(20.0, n(v["height"], p.height));
    auto m = four(v["margins"], {p.top, p.right, p.bottom, p.left});
    p.top = m[0]; p.right = m[1]; p.bottom = m[2]; p.left = m[3];
    auto pair = [&](const Value& x, double& a, double& b) { if (x.size() == 2) { a = n(x.items()[0], a); b = n(x.items()[1], b); } };
    pair(v["header"], p.headerTop, p.headerBottom); pair(v["footer"], p.footerTop, p.footerBottom);
    p.binding = n(v["binding"], 0); p.facing = v["facingPages"].boolean(); p.differentFirst = v["differentFirstPage"].boolean(); p.differentSides = v["differentLeftRight"].boolean();
    if (const Value& f = v["firstPage"]; f.size() == 6) { double* to[] = {&p.firstTop, &p.firstBottom, &p.firstHeaderTop, &p.firstHeaderBottom, &p.firstFooterTop, &p.firstFooterBottom}; for (std::size_t i = 0; i < 6; ++i) *to[i] = n(f.items()[i], *to[i]); }
    p.dead = four(v["deadMargins"], {});
    return p;
}
const char* const kWriting[] = {"horizontal-tb", "vertical-rl", "vertical-lr"};
const char* const kStarts[] = {"nextPage", "continuous", "evenPage", "oddPage"};
const char* const kFrames[] = {"body", "header", "footer", "leftHeader", "leftFooter", "firstHeader", "firstFooter"};
const char* const kUnits[] = {"cm", "in", "px", "mm", "pt"};

Value listsToJson(const std::vector<List>& all) {
    Value a = Value::array();
    for (const List& l : all) { Value v = Value::object(), levels = Value::array(); v.set("id", l.id); for (const ListLevel& k : l.levels) { Value x = Value::object(); x.set("format", k.format); x.set("text", toUtf8(k.text)); x.set("start", k.start); x.set("indent", k.indent); x.set("hanging", k.hanging); levels.push(std::move(x)); } v.set("levels", std::move(levels)); a.push(std::move(v)); }
    return a;
}
std::vector<List> listsFromJson(const Value& a) {
    std::vector<List> v;
    for (const Value& l : a.items()) { List x; x.id = l["id"].string(); for (const Value& k : l["levels"].items()) if (x.levels.size() < 9) x.levels.push_back({std::clamp(k["format"].integer(), 0, 6), toUtf16(k["text"].string()), k["start"].integer(1), k["indent"].number(), k["hanging"].number(18)}); if (!x.id.empty() && !x.levels.empty()) v.push_back(std::move(x)); }
    return v;
}
Document documentFromJson(const Value& j) {
    if (j["schema"]["major"].integer() > 1) throw Bad{Err::newer, ""};
    if (!j["sections"].isArray()) throw Bad{Err::blob, ""};
    Document d = Document::blank();
    Reader r;
    const Value &i = j["info"], &s = j["settings"];
    d.info = {i["title"].string(), i["subject"].string(), i["author"].string(), i["company"].string(), i["notes"].string(), i["created"].number(), i["modified"].number()};
    Settings& t = d.settings;
    t.firstPage = s["firstPage"].integer(1); t.language = s["languageCode"].integer(1033); t.defaultTab = std::clamp(s["defaultTab"].number(36), 1.0, 14400.0);
    for (int k = 0; k < 5; ++k) if (s["unit"].string() == kUnits[k]) t.unit = k;
    t.widow = s["widowControl"].boolean(true); t.strictKinsoku = s["strictKinsoku"].boolean(true); t.hyphenation = s["hyphenation"].boolean(); t.hanging = s["hangingPunctuation"].boolean(); t.oppositePages = s["oppositePages"].boolean(); t.rightFirst = s["rightFirst"].boolean(true); t.locked = s["locked"].boolean();
    if (s.has("linkColor")) t.linkColor = std::int32_t(colorOf(s["linkColor"]));
    if (s.has("visitedLinkColor")) t.visitedColor = std::int32_t(colorOf(s["visitedLinkColor"]));
    t.pageOrder = s["pageOrder"].integer(-1);
    if (s.has("defaults")) t.defaults = propsFromJson(s["defaults"]);
    if (j["styles"].isArray()) {
        d.styles.clear();
        for (const Value& x : j["styles"].items()) { Style y; y.id = r.id(x, 'y'); y.name = x["name"].string(); y.shortcut = x["shortcut"].string(); y.paragraph = x["type"].string() == "paragraph"; y.reserved = x["reserved"].boolean(); y.props = propsFromJson(x["props"]); d.styles.push_back(std::move(y)); }
    }
    d.lists = listsFromJson(j["lists"]);
    d.fonts.clear();
    for (const Value& f : j["fonts"].items()) if (f.isString()) d.fonts.push_back(f.string());
    d.sections.clear();
    for (const Value& x : j["sections"].items()) {
        auto y = std::make_shared<Section>();
        y->id = r.id(x, 's');
        y->page = pageFromJson(x["page"]);
        y->columns = std::clamp(x["columns"].integer(1), 1, 100); y->columnSpace = std::clamp(x["columnSpacing"].number(18), 0.0, 5000.0); y->separator = x["columnSeparator"].boolean(); y->balance = x["balanceColumns"].boolean();
        for (int k = 0; k < 3; ++k) if (x["writingMode"].string() == kWriting[k]) y->writing = Writing(k);
        for (int k = 0; k < 4; ++k) if (x["start"].string() == kStarts[k]) y->start = k;
        if (x["firstNumber"].isNumber()) y->firstNumber = x["firstNumber"].integer();
        y->numberFormat = std::clamp(x["numberFormat"].integer(), 0, 5); y->grid = std::clamp(x["lineGrid"].number(), 0.0, 1000.0);
        for (int k = 0; k < frameCount; ++k) y->stories[std::size_t(k)] = x.has(kFrames[k]) ? r.blocks(x[kFrames[k]]) : emptyBlocks();
        d.sections.push_back(std::move(y));
    }
    if (d.sections.empty()) throw Bad{Err::blob, ""};
    for (const Value& x : j["pictures"].items()) {
        PagePicture p;
        p.id = r.id(x, 'g'); p.asset = x["asset"].string(); p.alt = x["alt"].string(); p.page = x["page"].integer(1); p.behind = x["behind"].boolean();
        p.x = std::clamp(x["x"].number(), -1e5, 1e5); p.y = std::clamp(x["y"].number(), -1e5, 1e5); p.width = std::clamp(x["width"].number(), 0.0, 1e5); p.height = std::clamp(x["height"].number(), 0.0, 1e5); p.rotation = std::fmod(x["rotation"].number(), 360);
        p.crop = four(x["crop"], {}); p.mode = std::clamp(x["mode"].integer(3), 0, 5); p.wrap = std::clamp(x["wrap"].integer(), 0, 3); p.lockAspect = x["lockAspect"].boolean(true);
        d.pictures.push_back(std::move(p));
    }
    return d;
}
std::string suffixOf(const std::string& mime) { return mime == "image/png" ? "png" : mime == "image/jpeg" ? "jpg" : mime == "image/gif" ? "gif" : mime == "image/webp" ? "webp" : mime == "image/svg+xml" ? "svg" : mime == "application/pdf" ? "pdf" : "bin"; }
std::vector<std::string> usedAssets(const Document& d, const Blocks* only) {
    std::vector<std::string> v;
    auto add = [&](const std::string& a) { if (!a.empty() && d.assets.count(a) && std::find(v.begin(), v.end(), a) == v.end()) v.push_back(a); };
    if (only) { std::function<void(const Blocks&)> walk = [&](const Blocks& b) { Flat f(b); for (const Entry& e : f.entries()) for (const ObjectPtr& o : e.paragraph->objects) { add(o->asset); if (o->note) walk(*o->note); } }; walk(*only); }
    else { eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { add(o->asset); }); for (const PagePicture& p : d.pictures) add(p.asset); }
    std::sort(v.begin(), v.end());
    return v;
}
void readAssets(ZipReader& z, Document& d) {
    for (const std::string& n : z.names()) {
        if (n.rfind("assets/", 0) != 0) continue;
        Bytes b;
        if (!z.read(n, b)) throw Bad{Err::blob, n};
        PictureInfo i = pictureInfo(b);
        if (i.mime.empty()) continue;
        std::string hash = sha256(b);
        if (n.compare(7, 64, hash) != 0) throw Bad{Err::blob, n};
        d.assets[hash] = std::make_shared<const Asset>(Asset{std::move(b), i.mime, i.width, i.height});
    }
}
const std::string& text(const Bytes& b, std::string& hold) { hold.assign(b.begin(), b.end()); return hold; }
}  // namespace

Value documentToJson(const Document& d) {
    Value j = Value::object(), v = Value::object();
    v.set("major", 1); v.set("minor", 0);
    j.set("schema", std::move(v));
    v = Value::object();
    v.set("title", d.info.title); v.set("subject", d.info.subject); v.set("author", d.info.author); v.set("company", d.info.company); v.set("notes", d.info.notes);
    if (d.info.created > 0) v.set("created", d.info.created);
    if (d.info.modified > 0) v.set("modified", d.info.modified);
    j.set("info", std::move(v));
    const Settings& s = d.settings;
    v = Value::object();
    v.set("firstPage", s.firstPage); v.set("unit", kUnits[std::clamp(s.unit, 0, 4)]); v.set("languageCode", s.language); v.set("defaultTab", s.defaultTab); v.set("widowControl", s.widow); v.set("strictKinsoku", s.strictKinsoku); v.set("hyphenation", s.hyphenation);
    if (s.hanging) v.set("hangingPunctuation", true);
    v.set("oppositePages", s.oppositePages); v.set("rightFirst", s.rightFirst); v.set("locked", s.locked); v.set("linkColor", colorText(s.linkColor)); v.set("visitedLinkColor", colorText(s.visitedColor));
    if (s.pageOrder >= 0) v.set("pageOrder", s.pageOrder);
    v.set("defaults", propsToJson(s.defaults));
    j.set("settings", std::move(v));
    Value a = Value::array();
    for (const Style& x : d.styles) { v = Value::object(); v.set("id", x.id); v.set("name", x.name); v.set("type", x.paragraph ? "paragraph" : "character"); if (!x.shortcut.empty()) v.set("shortcut", x.shortcut); if (x.reserved) v.set("reserved", true); v.set("props", propsToJson(x.props)); a.push(std::move(v)); }
    j.set("styles", std::move(a));
    if (!d.lists.empty()) j.set("lists", listsToJson(d.lists));
    a = Value::array();
    for (const std::string& f : d.fonts) a.push(f);
    j.set("fonts", std::move(a));
    a = Value::array();
    for (const SectionPtr& p : d.sections) {
        const Section& x = *p;
        v = Value::object();
        v.set("id", x.id); v.set("page", pageToJson(x.page)); v.set("writingMode", kWriting[int(x.writing)]);
        if (x.columns > 1) { v.set("columns", x.columns); v.set("columnSpacing", x.columnSpace); if (x.separator) v.set("columnSeparator", true); if (x.balance) v.set("balanceColumns", true); }
        if (x.start) v.set("start", kStarts[std::clamp(x.start, 0, 3)]);
        if (x.firstNumber) v.set("firstNumber", *x.firstNumber);
        if (x.numberFormat) v.set("numberFormat", x.numberFormat);
        if (x.grid > 0) v.set("lineGrid", x.grid);
        for (std::size_t k = 0; k < x.stories.size(); ++k) {
            const Blocks& b = x.stories[k];
            bool blank = k && b.items.size() == 1 && b.items[0].index() == 0 && std::get<0>(b.items[0])->text.empty() && std::get<0>(b.items[0])->props->empty() && std::get<0>(b.items[0])->runs[0].props->empty();
            if (!blank) v.set(kFrames[k], blocksToJson(b));
        }
        a.push(std::move(v));
    }
    j.set("sections", std::move(a));
    if (!d.pictures.empty()) {
        a = Value::array();
        for (const PagePicture& p : d.pictures) {
            v = Value::object();
            v.set("id", p.id); v.set("asset", p.asset); v.set("page", p.page); v.set("x", p.x); v.set("y", p.y); v.set("width", p.width); v.set("height", p.height); v.set("mode", p.mode);
            if (p.behind) v.set("behind", true);
            if (p.wrap) v.set("wrap", p.wrap);
            if (p.rotation != 0) v.set("rotation", p.rotation);
            if (p.crop != std::array<double, 4>{}) v.set("crop", four(p.crop));
            if (!p.alt.empty()) v.set("alt", p.alt);
            if (!p.lockAspect) v.set("lockAspect", false);
            a.push(std::move(v));
        }
        j.set("pictures", std::move(a));
    }
    return j;
}
Bytes writeNative(const Document& d, const Value& settings, const Bytes& preview, bool asTemplate) {
    ZipWriter z;
    Value entries = Value::array();
    std::vector<std::pair<std::string, Bytes>> parts;
    std::string doc = documentToJson(d).dump();
    parts.push_back({"document.json", Bytes(doc.begin(), doc.end())});
    for (const std::string& a : usedAssets(d, nullptr)) { const Asset& x = *d.assets.at(a); parts.push_back({"assets/" + a + "." + suffixOf(x.mime), x.bytes}); }
    for (const auto& [n, b] : d.foreign) parts.push_back({"foreign/" + n, b});
    std::string set = (settings.isObject() ? settings : Value::object()).dump();
    parts.push_back({"settings.json", Bytes(set.begin(), set.end())});
    if (!preview.empty()) parts.push_back({"preview.png", preview});
    for (const auto& [n, b] : parts) { Value e = Value::object(); e.set("name", n); e.set("sha256", sha256(b)); entries.push(std::move(e)); }
    Value m = Value::object(), schema = Value::object();
    schema.set("major", 1); schema.set("minor", 0);
    m.set("schema", std::move(schema)); m.set("writer", "4D Write 1.0"); m.set("template", asTemplate); m.set("entries", std::move(entries));
    z.add("mimetype", reinterpret_cast<const std::uint8_t*>(kMime), std::strlen(kMime), false);
    z.add("manifest.json", m.dump());
    for (const auto& [n, b] : parts) z.add(n, b.data(), b.size(), n.rfind("assets/", 0) != 0 || n.ends_with(".svg"));
    return z.finish();
}
Loaded readNative(const Bytes& b) {
    Loaded r;
    try {
        ZipReader z;
        if (z.open(b, {10000, Limits::total}) != ZipReader::Status::ok || !z.has("document.json")) throw Bad{Err::blob, ""};
        std::string error;
        Value manifest, doc;
        Bytes raw;
        if (json::parse(z.text("manifest.json"), manifest)) {
            if (manifest["schema"]["major"].integer() > 1) throw Bad{Err::newer, ""};
            for (const Value& e : manifest["entries"].items()) { Bytes x; if (!z.read(e["name"].string(), x) || sha256(x) != e["sha256"].string()) throw Bad{Err::blob, e["name"].string()}; }
        }
        if (!z.read("document.json", raw)) throw Bad{Err::blob, "document.json"};
        std::string hold;
        if (!json::parse(text(raw, hold), doc, &error)) throw Bad{Err::blob, error};
        r.document = documentFromJson(doc);
        readAssets(z, r.document);
        for (const std::string& n : z.names()) if (n.rfind("foreign/", 0) == 0) { Bytes x; if (z.read(n, x)) r.document.foreign[n.substr(8)] = std::move(x); }
        json::parse(z.text("settings.json"), r.settings);
    } catch (const Bad& e) { r = {}; r.error = e.e; r.text = e.text; }
    return r;
}
Bytes writeFragment(const Document& d, const Blocks& b) {
    Blocks plain = b;                             // style sheets stay behind; the look stays
    std::function<void(Blocks&)> strip = [&](Blocks& x) {
        for (Block& k : x.items) {
            if (auto* p = std::get_if<ParagraphPtr>(&k)) { Paragraph q = **p; auto drop = [](PropsPtr& y) { if (y->has(prop::style)) { Props z = *y; y = share(z.unset(prop::style)); } }; drop(q.props); for (Run& r : q.runs) drop(r.props); k = std::make_shared<const Paragraph>(std::move(q)); }
            else { Table t = *std::get<TablePtr>(k); for (Row& r : t.rows) for (Cell& c : r.cells) strip(c.content); k = std::make_shared<const Table>(std::move(t)); }
        }
    };
    strip(plain);
    Value j = Value::object(), v = Value::object();
    v.set("major", 1); v.set("minor", 0);
    j.set("schema", std::move(v)); j.set("defaults", propsToJson(d.settings.defaults)); j.set("lists", listsToJson(d.lists)); j.set("blocks", blocksToJson(plain));
    ZipWriter z;
    z.add("mimetype", std::string(kMime) + "-fragment");
    z.add("fragment.json", j.dump());
    for (const std::string& a : usedAssets(d, &plain)) { const Asset& x = *d.assets.at(a); z.add("assets/" + a + "." + suffixOf(x.mime), x.bytes.data(), x.bytes.size(), false); }
    return z.finish();
}
Result<Blocks> readFragment(const Bytes& b, Document& into) {
    try {
        ZipReader z;
        if (z.open(b, {10000, Limits::total}) != ZipReader::Status::ok) return {{}, Err::blob};
        if (!z.has("fragment.json")) {            // a document: its text
            Loaded l = readNative(b);
            if (l.error != Err::ok) return {{}, l.error};
            for (auto& [h, a] : l.document.assets) into.assets.emplace(h, a);
            for (const List& x : l.document.lists) if (!into.list(x.id)) into.lists.push_back(x);
            Blocks all;
            for (const SectionPtr& s : l.document.sections) all.items.insert(all.items.end(), s->stories[0].items.begin(), s->stories[0].items.end());
            return {std::move(all), Err::ok};
        }
        Value j;
        if (!json::parse(z.text("fragment.json"), j) || !j["blocks"].isArray()) return {{}, Err::blob};
        if (j["schema"]["major"].integer() > 1) return {{}, Err::newer};
        readAssets(z, into);
        for (List& l : listsFromJson(j["lists"])) if (!into.list(l.id)) into.lists.push_back(std::move(l));
        Reader r;
        Blocks out = r.blocks(j["blocks"]);
        Props from = propsFromJson(j["defaults"]);
        if (!(from == into.settings.defaults)) {  // it looks as it did where it came from
            std::function<void(Blocks&)> fix = [&](Blocks& x) {
                for (Block& k : x.items) {
                    if (auto* p = std::get_if<ParagraphPtr>(&k)) { Paragraph q = **p; for (Run& u : q.runs) { Props y = from.without(into.settings.defaults); y.merge(*u.props); u.props = share(y); } k = std::make_shared<const Paragraph>(std::move(q)); }
                    else { Table t = *std::get<TablePtr>(k); for (Row& w : t.rows) for (Cell& c : w.cells) fix(c.content); k = std::make_shared<const Table>(std::move(t)); }
                }
            };
            fix(out);
        }
        return {std::move(out), Err::ok};
    } catch (const Bad& e) { return {{}, e.e}; }
}

// ---- in a picture -----------------------------------------------------------------------------------------------------------

static std::uint32_t be32(const Bytes& b, std::size_t i) { return std::uint32_t(b[i]) << 24 | std::uint32_t(b[i + 1]) << 16 | std::uint32_t(b[i + 2]) << 8 | b[i + 3]; }
Bytes embedInPng(const Bytes& png, const Bytes& doc) {
    if (png.size() < 33) return png;
    Bytes chunk;
    auto put = [&](Bytes& to, std::uint32_t v) { for (int s = 24; s >= 0; s -= 8) to.push_back(std::uint8_t(v >> s)); };
    for (char c : {'w', 'r', 'D', 'C'}) chunk.push_back(std::uint8_t(c));
    chunk.insert(chunk.end(), doc.begin(), doc.end());
    Bytes out(png.begin(), png.begin() + 33);
    put(out, std::uint32_t(doc.size()));
    out.insert(out.end(), chunk.begin(), chunk.end());
    put(out, crc32(chunk.data(), chunk.size()));
    out.insert(out.end(), png.begin() + 33, png.end());
    return out;
}
Bytes documentInPng(const Bytes& b) {
    if (b.size() < 45 || std::memcmp(b.data(), "\x89PNG\r\n\x1a\n", 8)) return {};
    for (std::size_t i = 8; i + 12 <= b.size();) {
        std::size_t n = be32(b, i);
        if (n > b.size() - i - 12) return {};
        if (!std::memcmp(&b[i + 4], "wrDC", 4)) return crc32(&b[i + 4], n + 4) == be32(b, i + 8 + n) ? Bytes(b.begin() + std::ptrdiff_t(i + 8), b.begin() + std::ptrdiff_t(i + 8 + n)) : Bytes{};
        i += n + 12;
    }
    return {};
}

}  // namespace wr
