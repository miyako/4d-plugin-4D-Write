// A document to one semantic HTML5 file: a class for each style, inline styles for direct formatting only (HTM-2).
#include "Formats.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "render/Render.h"
#include "typography/Typography.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace wr {
namespace {

std::string number(double v) { return json::formatNumber(std::round(v * 1000) / 1000 + 0.0); }
std::string points(double v) { v = std::round(v * 1000) / 1000 + 0.0; return v == 0 ? "0" : json::formatNumber(v) + "pt"; }
std::string hex(double rgb) { char b[16]; std::snprintf(b, sizeof b, "#%06X", unsigned(std::int64_t(rgb)) & 0xFFFFFF); return b; }
std::string escaped(std::string_view s, bool attribute = false) {
    std::string r;
    for (char c : s) {
        if (c == '&') r += "&amp;"; else if (c == '<') r += "&lt;"; else if (c == '>') r += "&gt;"; else if (attribute && c == '"') r += "&quot;"; else if (attribute && c == '\n') r += "&#10;";
        else if (static_cast<unsigned char>(c) >= 0x20 || c == '\n' || c == '\t') r += c;
    }
    return r;
}
std::string quoted(std::string_view s) {          // a CSS string; '<' cannot end the style element
    std::string r = "'";
    for (char c : s) { if (c == '\'' || c == '\\') r += '\\'; if (c == '<') r += "\\3c "; else if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) r += ' '; else r += c; }
    return r + "'";
}
std::string cleanName(std::string_view s) {       // an identifier in CSS and HTML without escapes
    std::string r;
    for (char c : s) r += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-' || (c & 0x80) ? c : '-';
    if (r.empty() || (r[0] >= '0' && r[0] <= '9') || r[0] == '-') r.insert(0, "x");
    for (const char* odd : {"\xC2", "\xE2\x80", "\xE3\x80\x80"}) if (r.find(odd) != std::string::npos) { std::string t; for (char c : r) t += (c & 0x80) ? 'x' : c; return t; }       // spaces and controls beyond ASCII
    return r;
}

struct Css {                                      // declarations, each written when it differs from what holds already
    std::string s;
    void add(const char* name, const std::string& value) { if (!s.empty()) s += ';'; s += name; s += ':'; s += value; }
};
constexpr int kUnder[] = {prop::underline, prop::underlineColor, prop::strike, prop::strikeColor};
constexpr int kInherited[] = {prop::font, prop::fontEast, prop::fontComplex, prop::size, prop::bold, prop::italic, prop::caps, prop::color, prop::colorAlpha, prop::spacing, prop::kerning, prop::ligatures, prop::emphasis, prop::orientation, prop::tateChuYoko, prop::shadow, prop::shadowColor, prop::languageTag,
                              prop::underline, prop::underlineColor, prop::strike, prop::strikeColor};
bool isText(int id) { return id == prop::font || id == prop::fontEast || id == prop::fontComplex || id == prop::languageTag; }
bool same(const Props& a, const Props& b, int id) { return isText(id) ? a.text(id) == b.text(id) : a.get(id) == b.get(id); }
void copy(Props& to, const Props& from, int id) { if (!from.has(id)) to.unset(id); else if (isText(id)) to.set(id, from.text(id)); else to.set(id, from.get(id)); }

struct BoxNumbers { double before = 0, after = 0, left = 0, right = 0, indent = 0, padLeft = 0, pad = 0, line = 0; bool boxed = false; };

class Writer {
public:
    Writer(const Document& d, const WriteOptions& w, Report& r) : d_(d), w_(w), r_(r) {}
    std::string write();
private:
    void characters(Css&, const Props& want, const Props& base, const Props* set = nullptr);
    void decoration(Css&, const Props&);
    BoxNumbers boxOf(const Props&) const;
    void paragraph(Css&, const Props& want, const Props& base, const BoxNumbers& a, const BoxNumbers& b, const Props* set = nullptr);
    void check(const Props& p, bool style);
    void rule(const std::string& selector, const Css& c, const std::string& more = {}) { std::string s = more; if (!c.s.empty()) s += (s.empty() ? "" : ";") + c.s; css_ += selector + "{" + s + "}\n"; }
    std::string unique(std::string name) { std::string s = name; for (int i = 2; !names_.insert(s).second; ++i) s = name + "-" + std::to_string(i); return s; }
    std::string attributes(const std::string& cls, const Css& c, const std::string& lang) const;

    void blocks(const Blocks&, const std::string& last = {});
    void paragraph(const Paragraph&, const std::string& last);
    void inlines(const Paragraph&, const std::vector<Props>& want, const Props& level);
    void piece(const Paragraph&, std::int32_t from, std::int32_t to, std::size_t& object, const Props& want, const Props& level, const std::string& style);
    void object(const Object&);
    void picture(const Object&);
    std::string source(const std::string& asset, double width);
    void table(const Table&);
    void closeLists(std::size_t down) { while (open_.size() > down) { out_ += open_.back().item ? "</li>\n" : ""; out_ += open_.back().tag == 'o' ? "</ol>" : "</ul>"; open_.pop_back(); if (open_.empty()) out_ += '\n'; } }
    std::string listType(const List&, int level);
    void lists(const Props& want, const List*, int level);
    std::string idOf(const std::string& bookmark);

    const Document& d_;
    const WriteOptions& w_;
    Report& r_;
    std::string out_, css_, counters_;
    std::set<std::string> names_{"fnref", "page-break", "column-break", "keep"}, ids_;
    std::map<std::string, std::string> classes_, bookmarks_, listTypes_, sources_;
    struct Open { std::string list; int level; char tag; bool item; double left; int next; };
    std::vector<Open> open_;                      // ol and ul that are not closed
    std::map<std::string, std::array<int, 9>> count_;                // numbers used so far, as the layout counts
    std::vector<std::pair<const Object*, int>> notes_;
    std::set<std::string> done_;                  // bookmarks that are written: an id stands once
    std::string number_, pageName_;
    int footnotes_ = 0, counterStyles_ = 0;
    bool vertical_ = false, inNote_ = false;
};

// ---- formatting -----------------------------------------------------------------------------------------------------------------

void Writer::decoration(Css& c, const Props& p) {
    int style = int(p.get(prop::underline));
    bool strike = p.get(prop::strike) != 0;
    if (!style && !strike) return c.add("text-decoration", "none");
    std::string s = style ? "underline" : "line-through";
    if (style && strike) s += " line-through";
    if (style == 3) s += " double"; else if (style == 4) s += " dashed"; else if (style == 2) r_.add(Report::degraded, "wordUnderline");
    double color = style ? p.get(prop::underlineColor) : p.get(prop::strikeColor);
    if (color >= 0) s += " " + hex(color);
    if (style && strike && (style > 2 || color != p.get(prop::strikeColor))) r_.add(Report::degraded, "strikethroughLook");
    c.add("text-decoration", s);
}
// What is wanted against what the browser has from the surroundings. With set: the rule of a style, so all that is set.
void Writer::characters(Css& c, const Props& want, const Props& base, const Props* set) {
    auto differs = [&](std::initializer_list<int> ids) { for (int i : ids) if (set ? set->has(i) : !same(want, base, i)) return true; return false; };
    auto n = [&](int id) { return want.get(id); };
    if (differs({prop::font, prop::fontEast, prop::fontComplex})) {
        std::string s;
        for (int i : {prop::font, prop::fontEast, prop::fontComplex}) if (std::string f = want.text(i); !f.empty()) s += (s.empty() ? "" : ",") + quoted(f);
        if (!s.empty()) c.add("font-family", s);
    }
    if (differs({prop::size})) c.add("font-size", points(n(prop::size)));
    if (differs({prop::bold})) c.add("font-weight", n(prop::bold) != 0 ? "bold" : "normal");
    if (differs({prop::italic})) c.add("font-style", n(prop::italic) != 0 ? "italic" : "normal");
    if (differs({prop::caps})) {
        if (n(prop::caps) == 1 || base.get(prop::caps) == 1) c.add("text-transform", n(prop::caps) == 1 ? "uppercase" : "none");
        if (n(prop::caps) == 2 || base.get(prop::caps) == 2) c.add("font-variant", n(prop::caps) == 2 ? "small-caps" : "normal");
    }
    if (differs({prop::color, prop::colorAlpha})) {
        double v = n(prop::color), a = n(prop::colorAlpha);
        std::int32_t rgb = std::int32_t(v);
        c.add("color", v < 0 ? "initial" : a < 1 ? "rgba(" + std::to_string(rgb >> 16 & 255) + "," + std::to_string(rgb >> 8 & 255) + "," + std::to_string(rgb & 255) + "," + number(a) + ")" : hex(v));
    }
    if (differs({prop::shadow, prop::shadowColor})) c.add("text-shadow", n(prop::shadow) != 0 ? "1px 1px 1px " + (n(prop::shadowColor) >= 0 ? hex(n(prop::shadowColor)) : std::string("currentColor")) : "none");
    if (differs({prop::spacing})) c.add("letter-spacing", n(prop::spacing) == 0 ? "normal" : points(n(prop::spacing)));
    if (differs({prop::kerning})) c.add("font-kerning", n(prop::kerning) != 0 ? "normal" : "none");
    if (differs({prop::ligatures})) c.add("font-variant-ligatures", n(prop::ligatures) != 0 ? "normal" : "none");
    if (differs({prop::emphasis})) { static const char* s[] = {"none", "filled sesame", "filled dot", "open circle"}; c.add("text-emphasis", s[std::clamp(int(n(prop::emphasis)), 0, 3)]); }
    if (differs({prop::orientation})) { static const char* s[] = {"mixed", "upright", "sideways"}; c.add("text-orientation", s[std::clamp(int(n(prop::orientation)), 0, 2)]); }
    if (differs({prop::tateChuYoko})) c.add("text-combine-upright", n(prop::tateChuYoko) == 1 ? "all" : n(prop::tateChuYoko) == 2 ? "digits 2" : "none");
    if (differs({kUnder[0], kUnder[1], kUnder[2], kUnder[3]})) decoration(c, want);
}
void Writer::check(const Props& p, bool style) {      // what HTML has no place for
    if (p.has(prop::user)) r_.add(Report::stripped, "userProperty");
    if (p.has(prop::tabs)) r_.add(Report::degraded, "tabStops");
    if (p.get(prop::borderInTop) != 0 || p.get(prop::borderInBottom) != 0) r_.add(Report::degraded, "innerBorder");
    if (int s = int(p.get(prop::borderStyle)); (s == 5 || s == 7 || s == 8 || s == 9)) r_.add(Report::degraded, "borderStyle");
    if (p.get(prop::listRestart) != 0) r_.add(Report::degraded, "listRestart");
    if (style) for (int i : {prop::backColor, prop::highlight, prop::script, prop::listId, prop::bullet, prop::outline, prop::rtl, prop::languageTag, prop::language}) if (p.has(i)) r_.add(Report::degraded, "styleProperty");
}
BoxNumbers Writer::boxOf(const Props& p) const {
    BoxNumbers b;
    auto on = [&](int id) { return p.get(id) != 0; };
    bool top = on(prop::borderTop) || on(prop::borderInTop), bottom = on(prop::borderBottom) || on(prop::borderInBottom);
    b.before = std::max(0.0, p.get(prop::spaceBefore)); b.after = std::max(0.0, p.get(prop::spaceAfter));
    b.left = p.get(prop::left); b.right = p.get(prop::right); b.indent = p.get(prop::indent);
    b.boxed = top || bottom || on(prop::borderLeft) || on(prop::borderRight) || p.get(prop::borderBack) >= 0;
    if (b.boxed) {                                // the box is outside the text, and starts where the first line does
        static const double widths[] = {1, 2, 3, 1, 1, 1, 3, 4, 5, 5, 0.5, 0.25};
        b.pad = std::max(0.0, p.get(prop::borderSpace)); b.line = widths[std::clamp(int(p.get(prop::borderStyle)), 0, 11)];
        double hang = std::max(0.0, -b.indent);
        b.padLeft = b.pad + hang;
        b.left -= b.padLeft + (on(prop::borderLeft) ? b.line : 0);
        b.right -= b.pad + (on(prop::borderRight) ? b.line : 0);
    }
    return b;
}
void Writer::paragraph(Css& c, const Props& want, const Props& base, const BoxNumbers& a, const BoxNumbers& b, const Props* set) {
    auto differs = [&](int id) { return set ? set->has(id) : !same(want, base, id); };
    if (differs(prop::align)) { static const char* s[] = {"left", "center", "right", "justify"}; c.add("text-align", s[std::clamp(int(want.get(prop::align)), 0, 3)]); }
    if (differs(prop::lineSpacing) || differs(prop::spacingRule)) {   // a line of a font is about 1.2 times its size
        double v = want.get(prop::lineSpacing);
        int rule = int(want.get(prop::spacingRule));
        c.add("line-height", rule == 1 ? "max(" + points(v) + ",1.2em)" : rule == 2 ? points(v) : v == 1 ? "normal" : number(v * 1.2));
    }
    // In vertical text the sides follow the writing direction. A style has them for horizontal text.
    bool all = vertical_ && !set && (b.left != 0 || b.right != 0 || b.before != 0 || b.after != 0);
    if (all) c.add("margin", "0");
    static const char* flat[] = {"margin-top", "margin-right", "margin-bottom", "margin-left"};
    static const char* tall[] = {"margin-block-start", "margin-inline-end", "margin-block-end", "margin-inline-start"};
    const double x[] = {a.before, a.right, a.after, a.left}, y[] = {b.before, b.right, b.after, b.left};
    for (int i = 0; i < 4; ++i) if (std::fabs(x[i] - (all ? 0 : y[i])) > 0.0005) c.add((vertical_ ? tall : flat)[i], points(x[i]));
    if (std::fabs(a.indent - b.indent) > 0.0005) c.add("text-indent", points(a.indent));
    bool box = false;
    for (int i : {prop::borderBack, prop::borderColor, prop::borderStyle, prop::borderLeft, prop::borderRight, prop::borderTop, prop::borderBottom, prop::borderInTop, prop::borderInBottom, prop::borderSpace}) box = box || differs(i);
    if (box || (a.boxed && (a.padLeft != b.padLeft || vertical_))) {
        if (b.boxed || a.boxed) c.add("background-color", want.get(prop::borderBack) >= 0 ? hex(want.get(prop::borderBack)) : "transparent");
        static const char* styles[] = {"solid", "solid", "solid", "dotted", "dashed", "dashed", "double", "double", "double", "double", "solid", "solid"};
        std::string line = points(a.line) + " " + styles[std::clamp(int(want.get(prop::borderStyle)), 0, 11)] + " " + (want.get(prop::borderColor) >= 0 ? hex(want.get(prop::borderColor)) : "currentColor");
        bool on[] = {want.get(prop::borderTop) != 0 || want.get(prop::borderInTop) != 0, want.get(prop::borderRight) != 0, want.get(prop::borderBottom) != 0 || want.get(prop::borderInBottom) != 0, want.get(prop::borderLeft) != 0};
        static const char* flatBorder[] = {"border-top", "border-right", "border-bottom", "border-left"};
        static const char* tallBorder[] = {"border-block-start", "border-inline-end", "border-block-end", "border-inline-start"};
        if (on[0] && on[1] && on[2] && on[3]) c.add("border", line);
        else { if (b.line > 0) c.add("border", "none"); for (int i = 0; i < 4; ++i) if (on[i]) c.add((vertical_ ? tallBorder : flatBorder)[i], line); }
        if (a.pad > 0 || b.pad > 0 || b.padLeft > 0) c.add("padding", points(a.pad));
        if (a.padLeft != a.pad) c.add(vertical_ ? "padding-inline-start" : "padding-left", points(a.padLeft));
    }
    if (differs(prop::keepNext)) c.add("break-after", want.get(prop::keepNext) != 0 ? "avoid" : "auto");
    if (differs(prop::keepLines)) c.add("break-inside", want.get(prop::keepLines) != 0 ? "avoid" : "auto");
    if (differs(prop::pageBreakBefore)) c.add("break-before", want.get(prop::pageBreakBefore) != 0 ? "page" : "auto");
    if (differs(prop::widow)) { std::string n = want.get(prop::widow) != 0 ? "2" : "1"; c.add("widows", n); c.add("orphans", n); }
}
std::string Writer::attributes(const std::string& cls, const Css& c, const std::string& lang) const {
    std::string s;
    if (!cls.empty()) s += " class=\"" + escaped(cls, true) + "\"";
    if (!lang.empty() && std::all_of(lang.begin(), lang.end(), [](char x) { return (x >= '0' && x <= '9') || ((x | 32) >= 'a' && (x | 32) <= 'z') || x == '-'; })) s += " lang=\"" + lang + "\"";
    if (!c.s.empty()) s += " style=\"" + escaped(c.s, true) + "\"";
    return s;
}

// ---- text -------------------------------------------------------------------------------------------------------------------------

std::string Writer::idOf(const std::string& name) {
    auto [i, isNew] = bookmarks_.try_emplace(name);
    if (isNew) { std::string s = cleanName(name); std::string t = s; for (int k = 2; !ids_.insert(t).second; ++k) t = s + "-" + std::to_string(k); i->second = t; }
    return i->second;
}
std::string Writer::source(const std::string& hash, double width) {
    auto [i, isNew] = sources_.try_emplace(hash);
    if (!isNew) return i->second;
    auto a = d_.assets.find(hash);
    if (a == d_.assets.end()) return {};
    const Asset& x = *a->second;
    if (x.mime == "image/png" || x.mime == "image/jpeg" || x.mime == "image/gif" || x.mime == "image/webp" || x.mime == "image/svg+xml") i->second = "data:" + x.mime + ";base64," + base64(x.bytes);
    else if (Bytes png = rasterize(x, std::clamp(width > 0 && x.width > 0 ? width / x.width * 2 : 2.0, 0.1, 8.0)); !png.empty()) { i->second = "data:image/png;base64," + base64(png); r_.converted(x.mime == "application/pdf" ? "PDF" : x.mime, "PNG"); }
    return i->second;
}
void Writer::picture(const Object& o) {
    std::string from = source(o.asset, o.width);
    if (from.empty()) { r_.add(Report::stripped, "picture"); out_ += escaped(o.alt); return; }
    bool cropped = o.crop != std::array<double, 4>{};
    double w = o.width, h = o.height;
    Css c, frame;
    if (cropped) {                                // a frame that hides what is cut
        double across = 1 - o.crop[1] - o.crop[3], down = 1 - o.crop[0] - o.crop[2];
        if (across > 0.001 && down > 0.001) { w /= across; h /= down; }
        frame.add("display", "inline-block"); frame.add("overflow", "hidden"); frame.add("width", points(o.width)); frame.add("height", points(o.height));
        if (o.rotation != 0) frame.add("transform", "rotate(" + number(o.rotation) + "deg)");
        out_ += "<span" + attributes("", frame, "") + ">";
    }
    if (w > 0) c.add("width", points(w));
    if (h > 0) c.add("height", points(h));
    if (cropped) { c.add("margin-top", points(-o.crop[0] * h)); c.add("margin-left", points(-o.crop[3] * w)); c.add("max-width", "none"); }
    else if (o.rotation != 0) c.add("transform", "rotate(" + number(o.rotation) + "deg)");
    out_ += "<img src=\"" + from + "\" alt=\"" + escaped(o.alt, true) + "\"" + attributes("", c, "") + ">";
    if (cropped) out_ += "</span>";
    if (!o.lockAspect) r_.add(Report::degraded, "aspectLock");
}
void Writer::object(const Object& o) {
    using K = Object::Kind;
    if (o.kind == K::picture) return picture(o);
    if (o.kind == K::html) { out_ += o.source; return; }              // as the developer wrote it (HTM-6)
    if (o.kind == K::rtf) { r_.add(Report::stripped, "rtfExpression"); return; }
    if (o.kind == K::footnote) {
        if (inNote_) { r_.add(Report::stripped, "footnote"); return; }
        int n = ++footnotes_;
        std::string mark = shownValue(o, w_), k = std::to_string(n);
        out_ += "<sup><a href=\"#fn" + k + "\" id=\"fnref" + k + "\" role=\"doc-noteref\">" + escaped(mark.empty() ? k : mark) + "</a></sup>";
        notes_.push_back({&o, n});
        return;
    }
    static const char* const kinds[] = {"field", "expression", "page-number", "page-count", "date-time", "", "", "", "", "contents"};
    std::string s = "<span data-wr-kind=\"" + std::string(kinds[int(o.kind)]) + "\"";
    auto text = [&](const char* name, const std::string& v) { if (!v.empty()) s += std::string(" data-wr-") + name + "=\"" + escaped(v, true) + "\""; };
    auto count = [&](const char* name, int v) { if (v) text(name, std::to_string(v)); };
    count("table", o.table); count("field", o.field); text("table-name", o.tableName); text("field-name", o.fieldName); text("source", o.source); text("format", o.format);
    count("date-format", o.dateFormat); count("time-format", o.timeFormat); count("number-format", o.numberFormat);
    std::string v = escaped(shownValue(o, w_)), shown;
    for (char c : v) if (c == '\n') shown += "<br>"; else shown += c;
    out_ += s + ">" + shown + "</span>";
}
void Writer::piece(const Paragraph& p, std::int32_t from, std::int32_t to, std::size_t& object, const Props& want, const Props& level, const std::string& style) {
    Css c;
    Props base = level;
    std::string cls;
    if (const Style* s = style.empty() ? nullptr : d_.style(style)) { cls = classes_[style]; for (const Props::Item& i : s->props.items()) if (std::find(std::begin(kInherited), std::end(kInherited), i.id) != std::end(kInherited) || i.id == prop::backColor) copy(base, s->props, i.id); }
    characters(c, want, base);
    if (!same(want, base, prop::backColor)) c.add("background-color", want.get(prop::backColor) >= 0 ? hex(want.get(prop::backColor)) : "transparent");
    std::string a = attributes(cls, c, same(want, level, prop::languageTag) ? "" : want.text(prop::languageTag)), close;
    bool bare = to - from == 1 && p.text[std::size_t(from)] == kObject && object < p.objects.size() && p.objects[object]->kind == Object::Kind::html;
    if (bare) a.clear();
    if (!a.empty()) { out_ += "<span" + a + ">"; close = "</span>"; }
    if (double v = want.get(prop::highlight); v >= 0 && !bare) { Css m; if (v != 0xFFFF00) m.add("background-color", hex(v)); out_ += "<mark" + attributes("", m, "") + ">"; close.insert(0, "</mark>"); }
    if (int v = int(want.get(prop::script)); v && !bare) { out_ += v == 1 ? "<sup>" : "<sub>"; close.insert(0, v == 1 ? "</sup>" : "</sub>"); }
    std::u16string text;
    auto flush = [&] { out_ += escaped(toUtf8(text)); text.clear(); };
    for (std::int32_t i = from; i < to; ++i) {
        char16_t x = p.text[std::size_t(i)];
        if (x == kObject) { flush(); if (object < p.objects.size()) this->object(*p.objects[object++]); }
        else if (x == kLineBreak) { flush(); out_ += "<br>"; }
        else if (x == kPageBreak || x == kColumnBreak) { flush(); out_ += x == kPageBreak ? "<span class=\"page-break\"></span>" : "<span class=\"column-break\"></span>"; }
        else text += x;
    }
    flush();
    out_ += close;
}
void Writer::inlines(const Paragraph& p, const std::vector<Props>& want, const Props& level) {
    struct Edge { std::int32_t at; bool end; const Bookmark* mark; };
    std::vector<Edge> edges;
    for (const Bookmark& b : p.bookmarks) { edges.push_back({b.first, false, &b}); if (b.last > b.first) edges.push_back({b.last, true, &b}); }
    std::stable_sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.at < b.at; });
    std::size_t edge = 0, object = 0;
    std::set<std::string> written;
    auto marks = [&](std::int32_t at) {
        for (; edge < edges.size() && edges[edge].at <= at; ++edge) {
            const std::string& name = edges[edge].mark->name;
            if (edges[edge].end) { out_ += "<span data-wr-end=\"" + escaped(name, true) + "\"></span>"; continue; }
            if (!written.insert(name).second || !done_.insert(name).second) { r_.add(Report::stripped, "bookmark"); continue; }
            out_ += "<span id=\"" + escaped(idOf(name), true) + "\" data-wr-bookmark=\"" + escaped(name, true) + "\"></span>";
        }
    };
    std::int32_t at = 0;
    for (std::size_t r = 0; r < p.runs.size();) {
        auto link = p.runs[r].link;
        std::size_t last = r;
        while (last < p.runs.size() && p.runs[last].link == link) ++last;
        std::string close;
        Props inside = level;
        std::vector<Props> looks(want.begin() + std::ptrdiff_t(r), want.begin() + std::ptrdiff_t(last));
        std::int32_t size = 0;
        for (std::size_t i = r; i < last; ++i) size += p.runs[i].length;
        if (link && size) {
            std::string a = "<a", target;
            if (link->type == 0) { a += " data-wr-method=\"" + escaped(link->target, true) + "\""; if (link->value) a += " data-wr-value=\"" + std::to_string(link->value) + "\""; }
            else {
                std::string low = lower(trim(link->target));
                std::string scheme = low.substr(0, low.find(':'));
                if (link->type == 3) target = "#" + idOf(link->target);
                else if (scheme == "javascript" || scheme == "vbscript" || scheme == "data") r_.add(Report::stripped, "scriptLink");
                else target = trim(link->target);
                std::string clean;                // what a URL cannot hold
                for (char ch : target) { if (std::strchr(" \"<>\\^`{|}", ch) || static_cast<unsigned char>(ch) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "%%%02X", unsigned(static_cast<unsigned char>(ch))); clean += b; } else clean += ch; }
                if (!clean.empty()) a += " href=\"" + escaped(clean, true) + "\"";
            }
            // The look of links comes from the rule for "a"; the text has it unless it says otherwise.
            inside.set(prop::color, d_.settings.linkColor).set(prop::underline, 1).unset(prop::underlineColor).unset(prop::colorAlpha);
            for (Props& k : looks) if (!k.has(prop::linkLook) || k.get(prop::linkLook) != 0) { if (k.get(prop::color) < 0) k.set(prop::color, d_.settings.linkColor); if (k.get(prop::underline) == 0) k.set(prop::underline, 1); }
            Css c;
            bool under = true;                    // a line under a link can only be taken away on the link itself
            for (int i : kUnder) under = under && std::all_of(looks.begin(), looks.end(), [&](const Props& k) { return same(k, inside, i); });
            if (!under) { bool alike = true; for (int i : kUnder) alike = alike && std::all_of(looks.begin(), looks.end(), [&](const Props& k) { return same(k, looks[0], i); }); if (alike) for (int i : kUnder) copy(inside, looks[0], i); else for (int i : kUnder) inside.unset(i); decoration(c, inside); }
            out_ += a + attributes("", c, "") + ">";
            close = "</a>";
        }
        for (std::size_t i = r; i < last;) {
            auto ruby = p.runs[i].ruby;
            std::size_t stop = i;
            while (stop < last && p.runs[stop].ruby == ruby) ++stop;
            if (ruby) { static const char* align[] = {"", " style=\"ruby-align:space-between\"", " style=\"ruby-align:start\"", ""}; out_ += "<ruby" + std::string(align[std::clamp(ruby->align, 0, 3)]) + ">"; if (ruby->align == 3) r_.add(Report::degraded, "rubyAlign"); }
            for (; i < stop; ++i) {
                std::int32_t end = at + p.runs[i].length;
                do {
                    marks(at);
                    std::int32_t to = edge < edges.size() ? std::min(end, edges[edge].at) : end;
                    if (to > at) piece(p, at, to, object, looks[i - r], inside, p.runs[i].props->text(prop::style));
                    at = to;
                } while (at < end);
            }
            if (ruby) out_ += "<rt>" + escaped(toUtf8(ruby->text)) + "</rt></ruby>";
        }
        out_ += close;
        r = last;
    }
    marks(p.length() + 1);
}

// ---- paragraphs and lists -----------------------------------------------------------------------------------------------------------

std::string Writer::listType(const List& l, int level) {
    std::string key = l.id + '\n' + std::to_string(level);
    if (auto i = listTypes_.find(key); i != listTypes_.end()) return i->second;
    const ListLevel& v = l.levels[std::size_t(level - 1)];
    std::string text = toUtf8(v.text), type;
    if (v.format == 0) type = text == "\xE2\x80\xA2" ? "disc" : text == "\xE2\x97\xA6" ? "circle" : text == "\xE2\x96\xAA" ? "square" : quoted(text + " ");
    else {
        static const char* names[] = {"", "decimal", "lower-alpha", "upper-alpha", "lower-roman", "upper-roman", "japanese-informal"};
        std::string base = names[std::clamp(v.format, 1, 6)], own = "%" + std::to_string(level);
        std::size_t at = text.find(own);
        std::string before = at == std::string::npos ? "" : text.substr(0, at), after = at == std::string::npos ? "." : text.substr(at + own.size());
        if (at == std::string::npos || before.find('%') != std::string::npos || after.find('%') != std::string::npos) { r_.add(Report::degraded, "listNumbering"); before.clear(); after = "."; }
        if (before.empty() && after == (v.format == 6 ? "\xE3\x80\x81" : ".")) type = base;
        else { type = unique("list-" + std::to_string(++counterStyles_)); counters_ += "@counter-style " + type + "{system:extends " + base + (before.empty() ? "" : ";prefix:" + quoted(before)) + ";suffix:" + quoted(after + " ") + "}\n"; }
    }
    return listTypes_[key] = type;
}
// Opens and closes ol, ul and li so that the next item stands at its level.
void Writer::lists(const Props& want, const List* l, int level) {
    auto textLeft = [&](int k) { const ListLevel& v = l->levels[std::size_t(k - 1)]; return v.indent + v.hanging; };
    bool restart = want.get(prop::listRestart) != 0;
    while (!open_.empty() && (open_.back().list != l->id || open_.back().level > level || (restart && open_.back().level == level))) closeLists(open_.size() - 1);
    auto [it, isNew] = count_.try_emplace(l->id);
    auto startOf = [&](std::size_t i) { return i < l->levels.size() ? l->levels[i].start : 1; };
    if (isNew) for (std::size_t i = 0; i < 9; ++i) it->second[i] = startOf(i) - 1;
    std::size_t at = std::size_t(level - 1);
    if (restart) it->second[at] = startOf(at) - 1;
    int n = ++it->second[at];
    for (std::size_t i = at + 1; i < 9; ++i) it->second[i] = startOf(i) - 1;
    for (int k = open_.empty() ? 1 : open_.back().level + 1; k <= level; ++k) {
        const ListLevel& v = l->levels[std::size_t(k - 1)];
        char tag = v.format ? 'o' : 'u';
        double outer = k > 1 ? textLeft(k - 1) : 0;
        if (std::fabs(v.indent - outer) > 0.005) r_.add(Report::degraded, "listIndent");
        if (!open_.empty() && !open_.back().item) { out_ += "<li style=\"list-style-type:none\">"; open_.back().item = true; ++open_.back().next; }      // a level without an item of its own
        int start = k == level ? n : std::max(startOf(std::size_t(k - 1)), it->second[std::size_t(k - 1)]);
        Css c;
        c.add("list-style-type", listType(*l, k));
        c.add(vertical_ ? "padding-inline-start" : "padding-left", points(textLeft(k) - outer));
        out_ += std::string("<") + tag + "l" + (tag == 'o' && start != 1 ? " start=\"" + std::to_string(start) + "\"" : "") + attributes("", c, "") + ">\n";
        open_.push_back({l->id, k, tag, false, textLeft(k), start});
    }
    Open& o = open_.back();
    if (o.item) out_ += "</li>\n";
    o.item = true;
    number_ = o.tag == 'o' && o.next != n ? " value=\"" + std::to_string(n) + "\"" : "";
    o.next = n + 1;
}
void Writer::paragraph(const Paragraph& p, const std::string& last) {
    const Props& defaults = d_.settings.defaults;
    Props want = p.props->over(defaults), base = defaults;
    std::string style = p.props->text(prop::style), cls;
    const Style* s = style.empty() ? nullptr : d_.style(style);
    if (s && s->paragraph) { cls = classes_[style]; for (const Props::Item& i : s->props.items()) if ((prop::ofParagraph(i.id) && i.id != prop::tabs && i.id != prop::listId) || std::find(std::begin(kInherited), std::end(kInherited), i.id) != std::end(kInherited)) copy(base, s->props, i.id); }
    check(*p.props, false);

    // A block of code stands alone, not in a paragraph.
    if (p.text.size() == 1 && p.objects.size() == 1 && p.objects[0]->kind == Object::Kind::html && !p.props->has(prop::listId)) { closeLists(0); out_ += p.objects[0]->source + "\n"; return; }

    // Looks that all runs share go on the paragraph.
    std::vector<Props> looks;
    for (const Run& r : p.runs) {
        Props k = r.props->over(want);
        if (!k.has(prop::languageTag) && k.has(prop::language)) if (std::string t = languageTagOf(std::int32_t(k.get(prop::language))); !t.empty()) k.set(prop::languageTag, t);
        if (r.props->has(prop::user)) r_.add(Report::stripped, "userProperty");
        looks.push_back(std::move(k));
    }
    Props level = base;
    for (int id : kInherited) {
        const Props* first = nullptr;
        bool alike = true;
        for (std::size_t i = 0; i < looks.size(); ++i) { if (p.runs[i].link || (!p.runs[i].length && p.length())) continue; if (!first) first = &looks[i]; else alike = alike && same(*first, looks[i], id); }
        if (first && alike) copy(level, *first, id);
        else if (id == prop::underline || id == prop::strike) level.unset(id).set(id, 0);         // a child cannot take a line away
    }
    if (level.get(prop::underline) == 0) level.unset(prop::underlineColor);
    if (level.get(prop::strike) == 0) level.unset(prop::strikeColor);

    const List* l = want.text(prop::listId).empty() ? nullptr : d_.list(want.text(prop::listId));
    if (l && l->levels.empty()) l = nullptr;
    int outline = std::clamp(int(want.get(prop::outline)), 0, 9);
    BoxNumbers a = boxOf(want), b = boxOf(base);
    std::string close;
    number_.clear();
    List bullet;
    if (int code = int(want.get(prop::bullet)); !l && code) {         // a bullet of its own
        bullet.id = "bullet" + std::to_string(code);
        static const std::pair<int, char16_t> shapes[] = {{108, 0x25CF}, {109, 0x25CB}, {110, 0x25A0}, {111, 0x25A1}, {117, 0x25C6}, {118, 0x2756}, {167, 0x25AA}, {168, 0x25FB}, {183, 0x2022}, {216, 0x27A2}, {252, 0x2713}, {251, 0x2717}, {224, 0x2192}};
        std::string text;
        appendUtf8(text, std::uint32_t(code > 0 && code < 0x110000 ? code : 0x2022));
        for (auto& [k, v] : shapes) if (k == code) text = toUtf8(std::u16string(1, v));
        bullet.levels.push_back({0, toUtf16(text), 1, 0, 18});
        l = &bullet;
        r_.add(Report::degraded, "bullet");
        if (a.indent >= 0) { want.set(prop::left, want.get(prop::left) + 18).set(prop::indent, want.get(prop::indent) - 18); }
        else want.set(prop::left, want.get(prop::left)).set(prop::indent, want.get(prop::indent));
        a = boxOf(want);
    }
    bool item = l != nullptr;
    if (item) {
        int k = std::clamp(int(want.get(prop::listLevel)), 1, std::min(9, int(l->levels.size())));
        lists(want, l, k);
        const ListLevel& v = l->levels[std::size_t(k - 1)];
        Props placed = want;                                          // the marker is outside the text here
        if (!want.has(prop::left)) placed.set(prop::left, v.indent + v.hanging);
        placed.set(prop::indent, (want.has(prop::indent) ? want.get(prop::indent) : -v.hanging) + v.hanging);
        a = boxOf(placed);
        a.left -= v.indent + v.hanging;
    } else closeLists(0);

    Css c;
    paragraph(c, want, base, a, b);
    characters(c, level, base);
    std::string rest = attributes(cls, c, same(level, base, prop::languageTag) ? "" : level.text(prop::languageTag));
    if (want.get(prop::rtl) != 0) rest += " dir=\"rtl\"";
    std::string tag = outline >= 1 && outline <= 6 ? "h" + std::to_string(outline) : "p";
    if (outline > 6) rest += " role=\"heading\" aria-level=\"" + std::to_string(outline) + "\"";
    if (item && !outline) { out_ += "<li" + number_ + rest + ">"; }
    else { if (item) out_ += "<li" + number_ + ">"; out_ += "<" + tag + rest + ">"; close = "</" + tag + ">"; }
    inlines(p, looks, level);
    if (p.text.empty() || p.text.back() == kLineBreak) out_ += "<br>";      // the last line end of a block shows no line
    out_ += last + close;
    if (!item) out_ += "\n";
}
void Writer::blocks(const Blocks& b, const std::string& last) {
    auto outer = std::exchange(open_, {});
    double after = 0;
    for (std::size_t i = 0; i < b.items.size(); ++i) {
        const Block& k = b.items[i];
        if (auto* p = std::get_if<ParagraphPtr>(&k)) {
            double before = (*p)->props->get(prop::spaceBefore);
            if (after > 0 && before > 0) r_.add(Report::degraded, "paragraphSpacing");      // browsers show the larger one, not the sum
            after = (*p)->props->get(prop::spaceAfter);
            paragraph(**p, i + 1 == b.items.size() ? last : "");
        } else { closeLists(0); table(*std::get<TablePtr>(k)); after = 0; }
    }
    closeLists(0);
    open_ = std::move(outer);
}
void Writer::table(const Table& t) {
    std::size_t rows = t.rows.size(), columns = t.columns.size();
    if (!rows || !columns) return;
    // HTML wants a cell to begin in every row and column, and none to cross from the head into the body.
    std::vector<bool> rowUsed(rows), columnUsed(columns);
    for (std::size_t y = 0; y < rows; ++y) for (std::size_t x = 0; x < t.rows[y].cells.size() && x < columns; ++x) if (!t.rows[y].cells[x].covered) rowUsed[y] = columnUsed[x] = true;
    if (std::find(rowUsed.begin(), rowUsed.end(), false) != rowUsed.end() || std::find(columnUsed.begin(), columnUsed.end(), false) != columnUsed.end()) r_.add(Report::degraded, "tableGrid");
    std::size_t head = std::size_t(std::clamp<std::int32_t>(t.headerRows, 0, std::int32_t(rows)));
    for (bool again = true; again && head;) { again = false; for (std::size_t y = 0; y < head && !again; ++y) for (const Cell& c : t.rows[y].cells) if (!c.covered && y + std::size_t(c.rowSpan) > head) { head = y; again = true; break; } }
    if (head != std::size_t(std::max(0, t.headerRows))) r_.add(Report::degraded, "headerRows");
    if (!t.style.empty()) r_.add(Report::stripped, "tableStyle");
    double total = 0;
    for (double w : t.columns) total += w;
    Css c;
    c.add("width", points(total));
    if (t.align) { c.add(vertical_ ? "margin-inline-start" : "margin-left", "auto"); if (t.align == 1) c.add(vertical_ ? "margin-inline-end" : "margin-right", "auto"); }
    else if (t.indent != 0) c.add(vertical_ ? "margin-inline-start" : "margin-left", points(t.indent));
    out_ += "<table" + attributes(t.splitRows ? "" : "keep", c, "") + (t.description.empty() ? "" : " title=\"" + escaped(t.description, true) + "\"") + ">\n";
    if (!t.title.empty()) out_ += "<caption>" + escaped(t.title) + "</caption>\n";
    out_ += "<colgroup>";
    double carry = 0;
    std::vector<double> widths(columns);
    for (std::size_t x = columns; x-- > 0;) { if (!columnUsed[x]) { carry += t.columns[x]; continue; } widths[x] = t.columns[x] + carry; carry = 0; }
    for (std::size_t x = 0; x < columns; ++x) if (columnUsed[x]) out_ += "<col style=\"width:" + points(widths[x]) + "\">";
    out_ += "</colgroup>\n";
    for (std::size_t y = 0; y < rows; ++y) {
        const Row& r = t.rows[y];
        if (y == 0 && head) out_ += "<thead>\n";
        if (y == head) out_ += "<tbody>\n";
        if (rowUsed[y]) {
            Css h;
            if (r.height > 0 && r.rule) h.add("height", points(r.height));
            if (r.rule == 2 || (r.height > 0 && !r.rule)) r_.add(Report::degraded, "rowHeight");
            out_ += "<tr" + attributes("", h, "") + ">\n";
            for (std::size_t x = 0; x < columns && x < r.cells.size(); ++x) {
                const Cell& k = r.cells[x];
                if (k.covered) continue;
                int across = 0, down = 0;
                for (std::size_t i = x; i < std::min(columns, x + std::size_t(k.colSpan)); ++i) across += columnUsed[i];
                for (std::size_t i = y; i < std::min(rows, y + std::size_t(k.rowSpan)); ++i) down += rowUsed[i];
                Css s;
                if (k.shading >= 0) s.add("background-color", hex(k.shading));
                if (k.border <= 0) s.add("border", "none"); else if (k.border != 0.5 || k.borderColor != 0) s.add("border", points(k.border) + " solid " + hex(std::max(0, k.borderColor)));
                if (k.margins != std::array<double, 4>{2, 4, 2, 4}) s.add("padding", points(k.margins[0]) + " " + points(k.margins[1]) + " " + points(k.margins[2]) + " " + points(k.margins[3]));
                if (k.vertical) s.add("vertical-align", k.vertical == 1 ? "middle" : "bottom");
                const char* tag = y < head ? "th" : "td";
                out_ += std::string("<") + tag + (y < head ? " scope=\"col\"" : "") + (across > 1 ? " colspan=\"" + std::to_string(across) + "\"" : "") + (down > 1 ? " rowspan=\"" + std::to_string(down) + "\"" : "") + attributes("", s, "") + ">";
                blocks(k.content);
                while (!out_.empty() && out_.back() == '\n') out_.pop_back();
                out_ += std::string("</") + tag + ">\n";
            }
            out_ += "</tr>\n";
        }
        if (head && y + 1 == head) out_ += "</thead>\n";
        if (y >= head && y + 1 == rows) out_ += "</tbody>\n";
    }
    out_ += "</table>\n";
}

// ---- the page -----------------------------------------------------------------------------------------------------------------------

std::string Writer::write() {
    const Props& defaults = d_.settings.defaults;
    const Settings& set = d_.settings;
    // The styles first: their classes are used below.
    for (const Style& s : d_.styles) {
        std::string cls = classes_[s.id] = unique(cleanName(s.name));
        check(s.props, true);
        Props want = s.props.over(defaults);
        Css c;
        if (s.paragraph) paragraph(c, want, defaults, boxOf(want), boxOf(defaults), &s.props);
        characters(c, want, defaults, &s.props);
        if (!s.paragraph && s.props.has(prop::backColor)) c.add("background-color", want.get(prop::backColor) >= 0 ? hex(want.get(prop::backColor)) : "transparent");
        rule((s.paragraph ? "." : "span.") + cls, c, "--wr-name:" + quoted(s.name) + (s.shortcut.empty() ? "" : ";--wr-shortcut:" + quoted(s.shortcut)));
    }
    std::string styles, sections;
    std::swap(styles, css_);

    for (std::size_t i = 0; i < d_.sections.size(); ++i) {
        const Section& s = *d_.sections[i];
        const PageSetup& p = s.page;
        std::string name = unique("section-" + std::to_string(i + 1));
        // A section that goes on the same page shares the page's name.
        bool goesOn = i && s.start == 1 && p == d_.sections[i - 1]->page;
        if (!goesOn) { pageName_ = name; sections += "@page " + name + "{size:" + points(p.width) + " " + points(p.height) + ";margin:" + points(p.top) + " " + points(p.right) + " " + points(p.bottom) + " " + points(p.left) + "}\n"; }
        if (i && s.start == 1 && !goesOn) r_.add(Report::degraded, "sectionStart");
        Css c;
        c.add("page", pageName_);
        if (i) { if (!goesOn) c.add("break-before", s.start == 2 ? "left" : s.start == 3 ? "right" : "page"); }
        if (s.writing != Writing::horizontal) c.add("writing-mode", s.writing == Writing::verticalRl ? "vertical-rl" : "vertical-lr");
        if (s.columns > 1) c.add("column-count", std::to_string(s.columns));
        if (s.columns > 1 || s.columnSpace != 18) c.add("column-gap", points(s.columnSpace));
        if (s.separator) c.add("column-rule", "0.5pt solid");
        if (s.firstNumber) c.add("counter-reset", "page " + std::to_string(*s.firstNumber));
        sections += "." + name + "{" + c.s + "}\n";
        // What the page rule does not say.
        PageSetup back;
        back.width = p.width; back.height = p.height; back.top = back.firstTop = p.top; back.bottom = back.firstBottom = p.bottom; back.left = p.left; back.right = p.right;
        back.headerTop = back.firstHeaderTop = std::min(36.0, p.top / 2); back.headerBottom = back.firstHeaderBottom = std::max(back.headerTop, p.top - 8);
        back.footerBottom = back.firstFooterBottom = std::min(36.0, p.bottom / 2); back.footerTop = back.firstFooterTop = std::max(back.footerBottom, p.bottom - 8);
        back.differentFirst = p.differentFirst; back.differentSides = p.differentSides;
        if (!(back == p)) r_.add(Report::degraded, "pageSetup");
        if (s.grid != 0) r_.add(Report::degraded, "lineGrid");
        if (s.numberFormat) r_.add(Report::degraded, "pageNumberFormat");
        if (s.balance) r_.add(Report::degraded, "columnBalance");

        vertical_ = s.writing != Writing::horizontal;
        out_ += "<div class=\"" + name + "\">\n";
        // Headers and footers: the ones of the first page show, the others are kept without being shown.
        auto frame = [&](int at, const char* kind, bool shown) {
            const Blocks& b = s.stories[std::size_t(at)];
            bool empty = b.items.empty() || (b.items.size() == 1 && b.items[0].index() == 0 && std::get<ParagraphPtr>(b.items[0])->text.empty());
            bool first = at == frameFirstHeader || at == frameFirstFooter, left = at == frameLeftHeader || at == frameLeftFooter;
            if (empty && !(first ? p.differentFirst : left ? p.differentSides : false)) return;
            if (empty) shown = false;
            const char* tag = at == frameRightFooter || at == frameLeftFooter || at == frameFirstFooter ? "footer" : "header";
            out_ += std::string("<") + tag + " data-wr-frame=\"" + kind + "\"" + (shown ? "" : " hidden") + (vertical_ ? " style=\"writing-mode:horizontal-tb\"" : "") + ">\n";      // these are never vertical
            if (!shown && !empty) r_.add(Report::preserved, tag);
            bool was = std::exchange(vertical_, false);
            blocks(b);
            vertical_ = was;
            out_ += std::string("</") + tag + ">\n";
        };
        bool first = i == 0, end = i + 1 == d_.sections.size();
        frame(frameFirstHeader, "first", first && p.differentFirst); frame(frameRightHeader, "right", first && !p.differentFirst); frame(frameLeftHeader, "left", false);
        blocks(s.stories[0]);
        if (end) {
            for (const PagePicture& g : d_.pictures) {               // no pages here: after the text
                r_.add(Report::degraded, "pagePicture");
                Object o;
                o.kind = Object::Kind::picture; o.asset = g.asset; o.alt = g.alt; o.width = g.width; o.height = g.height; o.rotation = g.rotation; o.crop = g.crop;
                out_ += "<p>"; picture(o); out_ += "</p>\n";
            }
            if (!notes_.empty()) {
                out_ += "<section role=\"doc-endnotes\">\n<ol>\n";
                inNote_ = true;
                for (std::size_t k = 0; k < notes_.size(); ++k) {
                    std::string n = std::to_string(notes_[k].second), back = " <a href=\"#fnref" + n + "\" role=\"doc-backlink\">\xE2\x86\xA9\xEF\xB8\x8E</a>";
                    out_ += "<li id=\"fn" + n + "\">";
                    if (const Blocks* b = notes_[k].first->note.get(); b && !b->items.empty()) blocks(*b, back); else out_ += "<p>" + back + "</p>";
                    out_ += "</li>\n";
                }
                inNote_ = false;
                out_ += "</ol>\n</section>\n";
            }
        }
        frame(frameFirstFooter, "first", end && p.differentFirst && d_.sections.size() == 1); frame(frameRightFooter, "right", end && !(p.differentFirst && d_.sections.size() == 1)); frame(frameLeftFooter, "left", false);
        out_ += "</div>\n";
    }

    Css body;
    body.add("margin", "0");
    body.add("text-align", "left");
    Props full = defaults;
    if (!full.has(prop::font)) full.set(prop::font, std::string("Arial"));
    if (!full.has(prop::size)) full.set(prop::size, 12);
    characters(body, full, Props().set(prop::size, -1));
    body.add("tab-size", points(set.defaultTab));
    if (set.strictKinsoku) body.add("line-break", "strict");
    if (set.hyphenation) body.add("hyphens", "auto");
    if (set.hanging) body.add("hanging-punctuation", "allow-end");
    if (!set.widow) { body.add("widows", "1"); body.add("orphans", "1"); }
    if (set.firstPage != 1) body.add("counter-reset", "page " + std::to_string(set.firstPage));
    Css block;
    for (const Props::Item& i : defaults.items()) if (prop::ofParagraph(i.id)) { r_.add(Report::degraded, "paragraphDefaults"); break; }
    paragraph(block, defaults, {}, boxOf(defaults), {});
    css_ = "body{" + body.s + "}\n"
           "p,h1,h2,h3,h4,h5,h6,ol,ul{margin:0;padding:0}\nh1,h2,h3,h4,h5,h6{font-size:inherit;font-weight:inherit}\np,h1,h2,h3,h4,h5,h6,li{white-space:pre-wrap}\nol,ul,li[id]{white-space:normal}\n";
    if (!block.s.empty()) css_ += "p,h1,h2,h3,h4,h5,h6,li{" + block.s + "}\n";
    css_ += "a{color:" + hex(set.linkColor) + ";text-decoration:underline}\na:visited{color:" + hex(set.visitedColor) + "}\n"
            "sup{vertical-align:super;font-size:65%;line-height:0}\nsub{vertical-align:sub;font-size:65%;line-height:0}\nmark{background-color:#FFFF00;color:inherit}\n"
            "table{border-collapse:collapse;table-layout:fixed}\nth,td{border:0.5pt solid #000000;padding:2pt 4pt;vertical-align:top;text-align:inherit;font-weight:inherit}\n.keep tr{break-inside:avoid}\n"
            ".page-break{display:block;break-after:page}\n.column-break{display:block;break-after:column}\n";
    if (!notes_.empty()) css_ += "section[role=doc-endnotes] ol{padding-left:18pt}\n";

    // What has no place at all.
    if (set.unit || set.oppositePages || !set.rightFirst || set.locked || set.pageOrder != -1) r_.add(Report::degraded, "documentSettings");
    if (!d_.foreign.empty()) r_.add(Report::stripped, "foreignParts", int(d_.foreign.size()));
    for (const List& l : d_.lists) { std::size_t used = 0; for (std::size_t k = 1; k <= l.levels.size(); ++k) used += listTypes_.count(l.id + '\n' + std::to_string(k)); if (used < l.levels.size()) r_.add(Report::degraded, "listDefinition"); }

    std::string title = trim(d_.info.title), s = "<!DOCTYPE html>\n<html lang=\"" + escaped(languageTagOf(set.language).empty() ? "en" : languageTagOf(set.language), true) + "\">\n<head>\n<meta charset=\"utf-8\">\n";
    if (title.empty()) title = "Untitled";                       // a page must have one
    s += "<title>" + escaped(title) + "</title>\n<meta name=\"generator\" content=\"4D Write\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    auto meta = [&](const char* name, const std::string& v) { if (!v.empty()) s += std::string("<meta name=\"") + name + "\" content=\"" + escaped(v, true) + "\">\n"; };
    auto time = [](double v) -> std::string {
        if (!(v > 0) || v > 2e11) return {};
        std::int64_t all = std::int64_t(v), days = all / 86400, rest = all % 86400, z = days + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        int day = int(doy - (153 * mp + 2) / 5 + 1), month = int(mp < 10 ? mp + 3 : mp - 9);
        char b[64];
        std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d", int(yoe + era * 400 + (month <= 2)), month, day, int(rest / 3600), int(rest / 60 % 60), int(rest % 60));
        return b;
    };
    meta("author", d_.info.author); meta("description", d_.info.notes); meta("dcterms.subject", d_.info.subject); meta("dcterms.publisher", d_.info.company); meta("dcterms.created", time(d_.info.created)); meta("dcterms.modified", time(d_.info.modified));
    return s + "<style>\n" + css_ + counters_ + sections + styles + "</style>\n</head>\n<body>\n" + out_ + "</body>\n</html>\n";
}

}  // namespace

Bytes writeHtml(const Document& d, const WriteOptions& w, Report& r) {
    r.source = "HTML";
    std::string s = Writer(d, w, r).write();
    return {s.begin(), s.end()};
}
}  // namespace wr
