#include "HtmlCss.h"
#include "core/Text.h"
#include <lexbor/dom/dom.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wr::html {
namespace {

bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
int hex(char c) { return digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
bool nameChar(char c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || (c & 0x80); }
std::string small(std::string_view s) { std::string r(s); for (char& c : r) if (c >= 'A' && c <= 'Z') c = char(c + 32); return r; }
std::string_view trimmed(std::string_view s) { while (!s.empty() && space(s.front())) s.remove_prefix(1); while (!s.empty() && space(s.back())) s.remove_suffix(1); return s; }
// The first of the stop characters outside strings and brackets, or the end.
std::size_t until(std::string_view s, std::size_t i, const char* stops) {
    int depth = 0;
    char quote = 0;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\') { ++i; continue; }
        if (quote) { if (c == quote || c == '\n') quote = 0; continue; }
        if (!depth && std::strchr(stops, c) && c) return i;
        if (c == '"' || c == '\'') quote = c;
        else if (c == '(' || c == '[' || c == '{') ++depth;
        else if ((c == ')' || c == ']' || c == '}') && depth) --depth;
    }
    return s.size();
}
std::string withoutComments(std::string_view s) {
    std::string r;
    r.reserve(s.size());
    char quote = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (!quote && c == '/' && i + 1 < s.size() && s[i + 1] == '*') { std::size_t e = s.find("*/", i + 2); if (e == std::string_view::npos) break; i = e + 1; r += ' '; continue; }
        if (!quote && (s.compare(i, 4, "<!--") == 0 || s.compare(i, 3, "-->") == 0)) { i += c == '<' ? 3 : 2; continue; }
        if (c == '\\' && i + 1 < s.size()) { r += c; r += s[++i]; continue; }
        if (quote) { if (c == quote || c == '\n') quote = 0; } else if (c == '"' || c == '\'') quote = c;
        r += c;
    }
    return r;
}
std::string identifier(std::string_view s, std::size_t& i) {      // with escapes
    std::string r;
    while (i < s.size()) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            if (hex(s[i]) < 0) { r += s[i++]; continue; }
            std::uint32_t c = 0;
            for (int n = 0; n < 6 && i < s.size() && hex(s[i]) >= 0; ++n) c = c * 16 + std::uint32_t(hex(s[i++]));
            if (i < s.size() && space(s[i])) ++i;
            appendUtf8(r, c && c < 0x110000 && (c < 0xD800 || c > 0xDFFF) ? c : 0xFFFD);
        } else if (nameChar(s[i])) r += s[i++];
        else break;
    }
    return r;
}
bool mediaFits(std::string_view query) {                          // the page as a reader sees it, 800 px wide
    std::string all = small(query);
    if (trimmed(all).empty()) return true;
    for (const std::string& one : words(all, ',')) {
        bool ok = true;
        for (const std::string& w : words(one)) {
            if (w == "and" || w == "all" || w == "screen" || w == "only") continue;
            if (w[0] != '(') { ok = false; break; }
            std::string_view f = std::string_view(w).substr(1, w.size() - 2);
            std::size_t colon = f.find(':');
            std::string_view name = trimmed(f.substr(0, colon));
            double at = 0;
            if (colon == std::string_view::npos || !length(trimmed(f.substr(colon + 1)), {}, at)) ok = false;
            else if (name == "min-width") ok = ok && at <= 600;
            else if (name == "max-width") ok = ok && at >= 600;
            else ok = false;
        }
        if (ok) return true;
    }
    return false;
}

struct ColorName { const char* name; std::uint32_t rgb; };
const ColorName kColors[] = {                                     // sorted
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aqua", 0x00FFFF}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF}, {"beige", 0xF5F5DC}, {"bisque", 0xFFE4C4}, {"black", 0x000000}, {"blanchedalmond", 0xFFEBCD}, {"blue", 0x0000FF}, {"blueviolet", 0x8A2BE2}, {"brown", 0xA52A2A}, {"burlywood", 0xDEB887},
    {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00}, {"chocolate", 0xD2691E}, {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC}, {"crimson", 0xDC143C}, {"cyan", 0x00FFFF}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B}, {"darkgray", 0xA9A9A9}, {"darkgreen", 0x006400}, {"darkgrey", 0xA9A9A9},
    {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B}, {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC}, {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F}, {"darkslateblue", 0x483D8B}, {"darkslategray", 0x2F4F4F}, {"darkslategrey", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3},
    {"deeppink", 0xFF1493}, {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222}, {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22}, {"fuchsia", 0xFF00FF}, {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700}, {"goldenrod", 0xDAA520}, {"gray", 0x808080},
    {"green", 0x008000}, {"greenyellow", 0xADFF2F}, {"grey", 0x808080}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4}, {"indianred", 0xCD5C5C}, {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA}, {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6},
    {"lightcoral", 0xF08080}, {"lightcyan", 0xE0FFFF}, {"lightgoldenrodyellow", 0xFAFAD2}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightgrey", 0xD3D3D3}, {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA}, {"lightslategray", 0x778899}, {"lightslategrey", 0x778899},
    {"lightsteelblue", 0xB0C4DE}, {"lightyellow", 0xFFFFE0}, {"lime", 0x00FF00}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6}, {"magenta", 0xFF00FF}, {"maroon", 0x800000}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3}, {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE},
    {"mediumspringgreen", 0x00FA9A}, {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970}, {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5}, {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"oldlace", 0xFDF5E6}, {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500},
    {"orangered", 0xFF4500}, {"orchid", 0xDA70D6}, {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE}, {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5}, {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD}, {"powderblue", 0xB0E0E6}, {"purple", 0x800080}, {"rebeccapurple", 0x663399},
    {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F}, {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072}, {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE}, {"sienna", 0xA0522D}, {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD}, {"slategray", 0x708090}, {"slategrey", 0x708090},
    {"snow", 0xFFFAFA}, {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C}, {"teal", 0x008080}, {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE}, {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5}, {"yellow", 0xFFFF00}, {"yellowgreen", 0x9ACD32}};

}  // namespace

// ---- values ----------------------------------------------------------------------------------------------------------------

std::vector<std::string> words(std::string_view s, char separator) {
    std::vector<std::string> r;
    const char stops[] = {separator, separator == ' ' ? '\t' : separator, separator == ' ' ? '\n' : separator, separator == ' ' ? '\r' : separator, 0};
    for (std::size_t i = 0; i < s.size();) { std::size_t e = until(s, i, stops); if (auto w = trimmed(s.substr(i, e - i)); !w.empty()) r.emplace_back(w); i = e + 1; }
    return r;
}
std::string unquoted(std::string_view s) {
    s = trimmed(s);
    if (s.size() < 2 || (s[0] != '"' && s[0] != '\'')) return std::string(s);
    char quote = s[0];
    std::string r;
    for (std::size_t i = 1; i < s.size() && s[i] != quote;) {
        if (s[i] != '\\') { r += s[i++]; continue; }
        if (i + 1 < s.size() && s[i + 1] == '\n') { i += 2; continue; }
        std::size_t e = i;
        std::string one = identifier(s.substr(0, std::min(s.size(), i + 8)), e);
        if (e == i) break;
        // identifier() reads on past the escape; that is the same text here.
        r += one;
        i = e;
    }
    return r;
}
std::vector<Declaration> declarations(std::string_view body) {
    std::vector<Declaration> r;
    std::string clean = withoutComments(body);
    std::string_view s = clean;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t e = until(s, i, ";");
        std::string_view one = s.substr(i, e - i);
        i = e + 1;
        std::size_t colon = one.find(':');
        if (colon == std::string_view::npos) continue;
        Declaration d;
        d.name = small(trimmed(one.substr(0, colon)));
        std::string_view v = trimmed(one.substr(colon + 1));
        if (std::size_t bang = v.rfind('!'); bang != std::string_view::npos && small(trimmed(v.substr(bang + 1))) == "important") { d.important = true; v = trimmed(v.substr(0, bang)); }
        if (d.name.empty() || v.empty()) continue;
        d.value = v; d.low = small(v);
        r.push_back(std::move(d));
    }
    return r;
}
bool number(std::string_view s, double& out, std::string_view* unit) {
    std::size_t i = 0;
    bool minus = false, any = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) minus = s[i++] == '-';
    double v = 0;
    for (; i < s.size() && digit(s[i]); ++i) { v = v * 10 + (s[i] - '0'); any = true; }
    if (i + 1 < s.size() && s[i] == '.' && digit(s[i + 1])) { double digits = 0, scale = 1; for (++i; i < s.size() && digit(s[i]); ++i) if (scale < 1e15) { digits = digits * 10 + (s[i] - '0'); scale *= 10; } v += digits / scale; any = true; }
    if (any && i + 1 < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        std::size_t k = i + 1;
        bool down = false;
        if (s[k] == '-' || s[k] == '+') down = s[k++] == '-';
        if (k < s.size() && digit(s[k])) { int e = 0; for (; k < s.size() && digit(s[k]); ++k) e = std::min(400, e * 10 + (s[k] - '0')); v *= std::pow(10, down ? -e : e); i = k; }
    }
    if (!any || !std::isfinite(v)) return false;
    out = minus ? -v : v;
    if (unit) *unit = s.substr(i); else return i == s.size();
    return true;
}
bool length(std::string_view s, const Units& u, double& out) {
    std::string_view unit;
    double v = 0;
    if (!number(trimmed(s), v, &unit)) return false;
    std::string n = small(unit);
    double k = 0;
    if (n.empty() || n == "px") k = 0.75; else if (n == "pt") k = 1; else if (n == "pc") k = 12; else if (n == "in") k = 72; else if (n == "cm") k = 72 / 2.54; else if (n == "mm") k = 72 / 25.4; else if (n == "q") k = 72 / 101.6;
    else if (n == "em") k = u.em; else if (n == "rem") k = u.root; else if (n == "ex" || n == "ch") k = u.em / 2; else if (n == "ic") k = u.em; else if (n == "%") k = u.percent / 100; else if (n == "vw" || n == "vi") k = 6; else if (n == "vh" || n == "vb" || n == "vmin") k = 4.5; else if (n == "vmax") k = 6;
    else return false;
    if (std::fabs(v * k) > 1e6) return false;
    out = v * k;
    return true;
}
bool color(std::string_view text, Color& out) {
    std::string s = small(trimmed(text));
    Color c;
    if (s.empty()) return false;
    if (s[0] == '#') {
        std::uint32_t v = 0;
        std::size_t n = s.size() - 1;
        for (std::size_t i = 1; i < s.size(); ++i) { int h = hex(s[i]); if (h < 0) return false; v = v << 4 | std::uint32_t(h); }
        if (n == 3 || n == 4) { std::uint32_t w = 0; for (std::size_t i = n; i-- > 0;) { std::uint32_t h = v >> (4 * i) & 15; w = w << 8 | h * 17; } v = w; n *= 2; }
        if (n == 8) { c.alpha = (v & 255) / 255.0; v >>= 8; } else if (n != 6) return false;
        c.rgb = std::int32_t(v);
        out = c;
        return true;
    }
    if (std::size_t open = s.find('('); open != std::string::npos) {
        std::string f = s.substr(0, open), in = s.substr(open + 1, s.rfind(')') == std::string::npos ? std::string::npos : s.rfind(')') - open - 1);
        for (char& x : in) if (x == ',' || x == '/') x = ' ';
        auto w = words(in);
        if (w.size() < 3) return false;
        double v[4] = {0, 0, 0, 1};
        bool part[4] = {};
        for (std::size_t i = 0; i < std::min<std::size_t>(4, w.size()); ++i) { std::string_view unit; if (w[i] == "none") continue; if (!number(w[i], v[i], &unit)) return false; part[i] = unit == "%"; if (unit == "turn") v[i] *= 360; else if (unit == "rad") v[i] *= 57.29577951; }
        c.alpha = std::clamp(part[3] ? v[3] / 100 : v[3], 0.0, 1.0);
        double p[3];
        if (f == "rgb" || f == "rgba") for (int i = 0; i < 3; ++i) p[i] = part[i] ? v[i] * 2.55 : v[i];
        else if (f == "hsl" || f == "hsla") {
            double h = std::fmod(v[0], 360) / 30, sat = std::clamp(v[1] / 100, 0.0, 1.0), l = std::clamp(v[2] / 100, 0.0, 1.0), a = sat * std::min(l, 1 - l);
            if (h < 0) h += 12;
            const double shift[3] = {0, 8, 4};
            for (int i = 0; i < 3; ++i) { double k = std::fmod(shift[i] + h, 12); p[i] = 255 * (l - a * std::max(-1.0, std::min({k - 3, 9 - k, 1.0}))); }
        } else return false;
        c.rgb = 0;
        for (double x : p) c.rgb = c.rgb << 8 | std::int32_t(std::lround(std::clamp(x, 0.0, 255.0)));
        out = c;
        return true;
    }
    if (s == "transparent") { c.rgb = 0; c.alpha = 0; }
    else if (s == "currentcolor") c.current = true;
    else if (s != "windowtext" && s != "canvastext" && s != "initial" && s != "auto") {
        if (s == "window" || s == "canvas") s = "white";
        auto i = std::lower_bound(std::begin(kColors), std::end(kColors), s, [](const ColorName& a, const std::string& b) { return b.compare(a.name) > 0; });
        if (i == std::end(kColors) || s != i->name) return false;
        c.rgb = std::int32_t(i->rgb);
    }
    out = c;
    return true;
}

// ---- the tree -----------------------------------------------------------------------------------------------------------------

std::string_view tagOf(const lxb_dom_node* n) {
    if (!n || n->type != LXB_DOM_NODE_TYPE_ELEMENT) return {};
    std::size_t size = 0;
    auto* s = lxb_dom_element_local_name(const_cast<lxb_dom_element_t*>(reinterpret_cast<const lxb_dom_element_t*>(n)), &size);
    return s ? std::string_view(reinterpret_cast<const char*>(s), size) : std::string_view();
}
std::string_view attribute(const lxb_dom_node* n, const char* name, bool* has) {
    if (has) *has = false;
    if (!n || n->type != LXB_DOM_NODE_TYPE_ELEMENT) return {};
    std::string_view want(name);
    for (lxb_dom_attr_t* a = reinterpret_cast<const lxb_dom_element_t*>(n)->first_attr; a; a = a->next) {
        std::size_t size = 0;
        auto* s = lxb_dom_attr_local_name(a, &size);
        if (!s || std::string_view(reinterpret_cast<const char*>(s), size) != want) continue;
        if (has) *has = true;
        auto* v = lxb_dom_attr_value(a, &size);
        return v ? std::string_view(reinterpret_cast<const char*>(v), size) : std::string_view();
    }
    return {};
}

// ---- rules --------------------------------------------------------------------------------------------------------------------

bool Sheets::parse(std::string_view s, Rule& r) {
    s = trimmed(s);
    Part p;
    bool some = false;
    auto close = [&](char relation) { if (!some) return false; r.parts.push_back(std::move(p)); p = {}; p.relation = relation; some = false; return r.parts.size() < 64; };
    for (std::size_t i = 0; i < s.size();) {
        char c = s[i];
        if (space(c) || c == '>' || c == '+' || c == '~') {
            char relation = ' ';
            for (; i < s.size() && (space(s[i]) || s[i] == '>' || s[i] == '+' || s[i] == '~'); ++i) if (!space(s[i])) { if (relation != ' ') return false; relation = s[i]; }
            if (!close(relation)) return false;
            continue;
        }
        if (c == '*') ++i;
        else if (c == '#') { p.id = identifier(s, ++i); if (p.id.empty()) return false; r.weight += 0x10000; }
        else if (c == '.') { p.classes.push_back(identifier(s, ++i)); if (p.classes.back().empty()) return false; r.weight += 0x100; }
        else if (c == '[') {
            std::size_t e = until(s, i + 1, "]");
            std::string_view in = trimmed(s.substr(i + 1, e - i - 1));
            i = e + 1;
            std::size_t k = 0;
            Test t;
            t.name = small(identifier(in, k));
            in = trimmed(in.substr(k));
            if (t.name.empty()) return false;
            if (!in.empty()) {
                if (in[0] == '=') { t.op = '='; in.remove_prefix(1); } else if (in.size() > 1 && in[1] == '=') { t.op = in[0]; in.remove_prefix(2); } else return false;
                in = trimmed(in);
                if (in.size() > 2 && in[in.size() - 2] == ' ' && (in.back() == 'i' || in.back() == 's')) in.remove_suffix(2);
                t.value = unquoted(in);
            }
            p.tests.push_back(std::move(t));
            r.weight += 0x100;
        } else if (c == ':') {
            std::string n = small(identifier(s, ++i));
            if (i < s.size() && s[i] == '(') return false;
            if (n == "link" || n == "any-link") p.link = true; else if (n == "first-child") p.first = true; else if (n == "last-child") p.last = true; else if (n == "root") p.root = true; else return false;
            r.weight += 0x100;
        } else {
            if (some) return false;
            p.tag = small(identifier(s, i));
            if (p.tag.empty()) return false;
            if (i < s.size() && s[i] == '|') return false;
            r.weight += 1;
        }
        some = true;
    }
    return some && close(0);
}
void Sheets::add(std::string_view css, Origin o) { std::string clean = withoutComments(css); block(clean, o, 0); }
void Sheets::block(std::string_view s, Origin origin, int depth) {
    for (std::size_t i = 0; i < s.size();) {
        if (space(s[i]) || s[i] == '}' || s[i] == ';') { ++i; continue; }
        std::size_t e = until(s, i, "{;}");
        std::string_view head = trimmed(s.substr(i, e - i)), body;
        i = e + 1;
        if (e < s.size() && s[e] == '{') { std::size_t end = until(s, e + 1, "}"); body = s.substr(e + 1, end - e - 1); i = end + 1; }
        else if (head.empty() || head[0] != '@') continue;
        if (head[0] == '@') {
            std::size_t k = 1;
            std::string name = small(identifier(head, k));
            std::string_view rest = trimmed(head.substr(k));
            if ((name == "media" && mediaFits(rest)) || name == "layer") { if (depth < 8) block(body, origin, depth + 1); }
            else if (name == "page") { auto d = declarations(body); auto& at = pages[std::string(rest)]; at.insert(at.end(), d.begin(), d.end()); }
            else if (name == "counter-style") counters[std::string(rest)] = declarations(body);
            else if (name == "list") lists[std::string(rest)] = declarations(body);
            else if (name == "import") imports.push_back(std::string(rest));
            continue;
        }
        auto shared = std::make_shared<const std::vector<Declaration>>(declarations(body));
        if (shared->empty()) continue;
        for (const std::string& one : words(head, ',')) {
            std::string low = small(one);
            if (low.find(":before") != std::string::npos || low.find(":after") != std::string::npos) { for (auto& d : *shared) if (d.name == "content" && unquoted(d.value).size() && d.low != "none" && d.low != "normal" && d.low.size() > 2) generated = true; continue; }
            Color c;
            if (origin == author && (low == "a:visited" || low == "a" || low == "a:link")) for (auto& d : *shared) if (d.name == "color" && color(d.value, c) && c.rgb >= 0) (low == "a:visited" ? visited : link) = c.rgb;
            Rule r;
            if (!parse(one, r)) continue;
            if (origin == author && r.parts.size() == 1 && r.parts[0].classes.size() == 1) {      // a style of a document: ours or Word's
                const std::string& cls = r.parts[0].classes[0];
                std::string name;
                for (auto& d : *shared) if (d.name == "--wr-name") name = unquoted(d.value); else if (d.name == "mso-style-name") { name = unquoted(d.value); name = name.substr(0, name.find(',')); }      // Word: then come other names
                if (!name.empty() || cls.compare(0, 3, "Mso") == 0) named.push_back({r.parts[0].tag + '\n' + cls + '\n' + (name.empty() ? cls.substr(3) : name), *shared});
            }
            r.body = shared; r.origin = origin; r.order = std::uint32_t(rules_.size());
            const Part& p = r.parts.back();
            by_[!p.id.empty() ? '#' + p.id : !p.classes.empty() ? '.' + p.classes[0] : !p.tag.empty() ? p.tag : "*"].push_back(r.order);
            rules_.push_back(std::move(r));
        }
    }
}
bool Sheets::fits(const Part& p, const lxb_dom_node* n) const {
    ++steps_;
    if (n->type != LXB_DOM_NODE_TYPE_ELEMENT) return false;
    if (!p.tag.empty() && p.tag != tagOf(n)) return false;
    if (!p.id.empty() && p.id != attribute(n, "id")) return false;
    auto sibling = [&](bool before) { for (auto* k = before ? n->prev : n->next; k; k = before ? k->prev : k->next) if (k->type == LXB_DOM_NODE_TYPE_ELEMENT) return true; return false; };
    if ((p.first && sibling(true)) || (p.last && sibling(false)) || (p.root && tagOf(n) != "html")) return false;
    bool has = false;
    if (p.link) { attribute(n, "href", &has); if (!has || tagOf(n) != "a") return false; }
    auto holds = [&](std::string_view all, const std::string& one) {
        steps_ += all.size() / 64;
        for (std::size_t at = all.find(one); at != std::string_view::npos && !one.empty(); at = all.find(one, at + 1)) if ((!at || space(all[at - 1])) && (at + one.size() == all.size() || space(all[at + one.size()]))) return true;
        return false;
    };
    if (!p.classes.empty()) { std::string_view all = attribute(n, "class"); for (const std::string& c : p.classes) if (!holds(all, c)) return false; }
    for (const Test& t : p.tests) {
        std::string_view v = attribute(n, t.name.c_str(), &has);
        const std::string& w = t.value;
        if (!has) return false;
        bool ok = true;
        switch (t.op) {
            case 0: break;
            case '=': ok = v == w; break;
            case '~': ok = holds(v, w); break;
            case '|': ok = v == w || (v.size() > w.size() && v.compare(0, w.size(), w) == 0 && v[w.size()] == '-'); break;
            case '^': ok = !w.empty() && v.compare(0, w.size(), w) == 0; break;
            case '$': ok = !w.empty() && v.size() >= w.size() && v.substr(v.size() - w.size()) == w; break;
            case '*': ok = !w.empty() && v.find(w) != std::string_view::npos; break;
            default: ok = false;
        }
        if (!ok) return false;
    }
    return true;
}
// 1: fits; 0: not with this element; 2: no other ancestor can help either, which keeps "a b c d" from trying every combination.
int Sheets::fitsFrom(const Rule& r, std::size_t i, const lxb_dom_node* n) const {
    if (exhausted() || !fits(r.parts[i], n)) return 0;
    if (!i) return 1;
    switch (r.parts[i].relation) {
        case '>': return n->parent ? fitsFrom(r, i - 1, n->parent) : 0;
        case '+': for (n = n->prev; n && n->type != LXB_DOM_NODE_TYPE_ELEMENT; n = n->prev) {} return n ? fitsFrom(r, i - 1, n) : 0;
        case '~': for (n = n->prev; n && !exhausted(); n = n->prev) if (int k = fitsFrom(r, i - 1, n)) return k; return 0;
        default: for (n = n->parent; n && !exhausted(); n = n->parent) if (int k = fitsFrom(r, i - 1, n)) return k; return 2;
    }
}
void Sheets::match(const lxb_dom_node* n, std::vector<Hit>& out) const {
    auto bucket = [&](const std::string& k) {
        auto b = by_.find(k);
        if (b == by_.end()) return;
        for (std::uint32_t i : b->second) { const Rule& r = rules_[i]; if (exhausted()) return; if (fitsFrom(r, r.parts.size() - 1, n) == 1) for (const Declaration& d : *r.body) { steps_ += 8; out.push_back({key(r.origin, r.weight, r.order, d.important), &d}); } }
    };
    bucket("*");
    bucket(std::string(tagOf(n)));
    if (auto id = attribute(n, "id"); !id.empty()) bucket('#' + std::string(id));
    std::string_view all = attribute(n, "class");
    std::vector<std::string_view> seen;
    for (std::size_t i = 0; i < all.size() && seen.size() < 200;) {
        while (i < all.size() && space(all[i])) ++i;
        std::size_t e = i;
        while (e < all.size() && !space(all[e])) ++e;
        std::string_view c = all.substr(i, e - i);
        if (!c.empty() && std::find(seen.begin(), seen.end(), c) == seen.end()) { seen.push_back(c); bucket('.' + std::string(c)); }
        i = e;
    }
}

}  // namespace wr::html
