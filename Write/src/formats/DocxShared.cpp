#include "Docx.h"
#include "typography/Typography.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace wr::docx {

// ---- XML ------------------------------------------------------------------------------------------------------------------

std::string_view El::name() const { return t->nodes_[i].name; }
std::string_view El::text() const { return t ? t->nodes_[i].text : std::string_view(); }
char El::space() const { return t->nodes_[i].space; }
El El::first() const { std::uint32_t k = t->nodes_[i].first; return k ? El{t, k} : El{}; }
El El::next() const { std::uint32_t k = t->nodes_[i].next; return k ? El{t, k} : El{}; }
El El::child(std::string_view n, char s) const { if (t) for (El e = first(); e; e = e.next()) if (e.space() == s && e.name() == n) return e; return {}; }
El El::find(std::string_view n) const {
    if (!t) return {};
    for (El e = first(); e; e = e.next()) { if (e.name() == n) return e; if (El f = e.find(n)) return f; }
    return {};
}
std::string_view El::at(std::string_view n, char s) const {
    if (t) for (std::uint32_t k = t->nodes_[i].attributes, end = k + t->nodes_[i].count; k < end; ++k) if (t->attributes_[k].name == n && t->attributes_[k].space == s) return t->attributes_[k].value;
    return {};
}
bool El::has(std::string_view n, char s) const { return at(n, s).data() != nullptr; }

static bool blank(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
std::string_view Tree::decoded(std::string_view s) {
    if (s.find('&') == std::string_view::npos) return s;
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        std::size_t e = s[i] == '&' ? s.substr(i, 14).find(';') : std::string_view::npos;
        if (e == std::string_view::npos) { o += s[i]; continue; }
        std::string n(s.substr(i + 1, e - 1));
        if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "amp") o += '&'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\'';
        else if (n.size() > 1 && n[0] == '#') { unsigned long c = n[1] == 'x' ? std::strtoul(n.c_str() + 2, nullptr, 16) : std::strtoul(n.c_str() + 1, nullptr, 10); appendUtf8(o, !c || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) ? 0xFFFD : std::uint32_t(c)); }
        else { o += '&'; continue; }
        i += e;
    }
    pool_.push_back(std::move(o));
    return pool_.back();
}
static char spaceOf(std::string_view uri) {
    auto has = [&](const char* s) { return uri.find(s) != std::string_view::npos; };
    if (has("officeDocument") && uri.ends_with("/relationships")) return relation;
    if (has("microsoft.com/office/word/") && has("/wordml")) return word14;
    return uri.ends_with("/math") ? math : plain;
}
bool Tree::parse(std::string source) {
    constexpr std::size_t kNodes = 1u << 24;      // about 1.2 GB
    source_ = std::move(source);
    nodes_.clear(); attributes_.clear(); pool_.clear();
    std::string_view s = source_;
    struct Open { std::uint32_t node, last; std::size_t prefixes; std::string_view name; };
    struct Prefix { std::string_view name; char space; };
    std::vector<Open> open;
    std::vector<Prefix> prefixes;
    auto spaceFor = [&](std::string_view p) { for (std::size_t k = prefixes.size(); k--;) if (prefixes[k].name == p) return prefixes[k].space; return char(plain); };
    auto addText = [&](std::string_view t) {
        if (open.empty() || t.empty()) return;
        std::string_view& to = nodes_[open.back().node].text;
        if (to.empty()) { to = t; return; }
        if (std::all_of(t.begin(), t.end(), blank) && std::all_of(to.begin(), to.end(), blank)) return;       // indentation
        pool_.push_back(std::string(to) + std::string(t));
        to = pool_.back();
    };
    std::size_t i = 0;
    bool done = false;
    while (i < s.size()) {
        if (s[i] != '<') { std::size_t e = std::min(s.find('<', i), s.size()); addText(decoded(s.substr(i, e - i))); i = e; continue; }
        auto until = [&](std::string_view open_, const char* close) { if (s.compare(i, open_.size(), open_) != 0) return false; std::size_t e = s.find(close, i + open_.size()); i = e; return true; };
        if (until("<!--", "-->")) { if (i == s.npos) return false; i += 3; continue; }
        if (s.compare(i, 9, "<![CDATA[") == 0) { std::size_t e = s.find("]]>", i); if (e == s.npos) return false; addText(s.substr(i + 9, e - i - 9)); i = e + 3; continue; }
        if (until("<?", "?>")) { if (i == s.npos) return false; i += 2; continue; }
        if (s.compare(i, 2, "<!") == 0 || done) return false;                        // a DTD, or a second root
        bool close = i + 1 < s.size() && s[i + 1] == '/';
        std::size_t k = i + 1 + close, from = k;
        while (k < s.size() && !blank(s[k]) && s[k] != '>' && s[k] != '/') ++k;
        std::string_view full = s.substr(from, k - from);
        if (full.empty()) return false;
        if (close) {
            k = s.find('>', k);
            if (k == s.npos || open.empty() || open.back().name != full) return false;
            prefixes.resize(open.back().prefixes);
            open.pop_back();
            done = open.empty();
            i = k + 1;
            continue;
        }
        if (open.size() >= std::size_t(Limits::nesting)) throw Bad{Err::limit, "nesting"};
        if (nodes_.size() >= kNodes || attributes_.size() >= 2 * kNodes) throw Bad{Err::limit, "XML elements"};
        Node n;
        n.attributes = std::uint32_t(attributes_.size());
        std::size_t outer = prefixes.size();
        bool empty = false;
        for (;;) {
            while (k < s.size() && blank(s[k])) ++k;
            if (k >= s.size()) return false;
            if (s[k] == '>') { ++k; break; }
            if (s[k] == '/') { if (k + 1 >= s.size() || s[k + 1] != '>') return false; k += 2; empty = true; break; }
            std::size_t a = k;
            while (k < s.size() && s[k] != '=' && !blank(s[k]) && s[k] != '>') ++k;
            std::string_view key = s.substr(a, k - a);
            while (k < s.size() && blank(s[k])) ++k;
            if (k >= s.size() || s[k] != '=') return false;
            ++k;
            while (k < s.size() && blank(s[k])) ++k;
            if (k >= s.size() || (s[k] != '"' && s[k] != '\'')) return false;
            std::size_t e = s.find(s[k], k + 1);
            if (e == s.npos) return false;
            std::string_view value = decoded(s.substr(k + 1, e - k - 1));
            if (key == "xmlns") prefixes.push_back({"", spaceOf(value)});
            else if (key.starts_with("xmlns:")) prefixes.push_back({key.substr(6), spaceOf(value)});
            else attributes_.push_back({key, value, plain});
            k = e + 1;
        }
        auto cut = [&](std::string_view& name, char& space, bool element) { std::size_t c = name.find(':'); if (c != name.npos) { space = spaceFor(name.substr(0, c)); name = name.substr(c + 1); } else if (element) space = spaceFor(""); };
        n.name = full;
        cut(n.name, n.space, true);
        for (std::size_t a = n.attributes; a < attributes_.size(); ++a) cut(attributes_[a].name, attributes_[a].space, false);
        n.count = std::uint32_t(attributes_.size() - n.attributes);
        std::uint32_t at = std::uint32_t(nodes_.size());
        if (!open.empty()) { Open& o = open.back(); (o.last ? nodes_[o.last].next : nodes_[o.node].first) = at; o.last = at; }
        nodes_.push_back(n);
        if (empty) { prefixes.resize(outer); done = open.empty(); } else open.push_back({at, 0, outer, full});
        i = k;
    }
    return done;
}

double number(std::string_view s, double other) {     // the number that the text begins with; the locale of the host does not matter
    auto digit = [&](std::size_t i) { return i < s.size() && s[i] >= '0' && s[i] <= '9'; };
    while (!s.empty() && std::strchr(" \t\r\n", s[0])) s.remove_prefix(1);
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    std::size_t n = !s.empty() && s[0] == '-', first = n;
    while (digit(n)) ++n;
    if (n > first && n < 9 && (n == s.size() || !std::strchr(".eE", s[n]))) {        // nearly always
        int v = 0;
        std::from_chars(s.data(), s.data() + n, v);
        return v;
    }
    if (n < s.size() && s[n] == '.') { ++n; while (digit(n)) ++n; }
    if (n < s.size() && (s[n] == 'e' || s[n] == 'E')) if (std::size_t k = n + 1 + (n + 1 < s.size() && (s[n + 1] == '-' || s[n + 1] == '+')); digit(k)) { while (digit(k)) ++k; n = k; }
    double v = 0;
    return n < 48 && json::parseNumber(s.substr(0, n), v) && std::isfinite(v) ? v : other;
}
double twips(std::string_view s, double other) {
    if (s.empty()) return other;
    static const std::pair<const char*, double> units[] = {{"pt", 1}, {"in", 72}, {"cm", 72 / 2.54}, {"mm", 7.2 / 2.54}, {"pc", 12}, {"pi", 12}};
    for (auto& [u, f] : units) if (s.ends_with(u)) return std::clamp(number(s) * f, -1e5, 1e5);
    double v = number(s, 1e300);
    return v == 1e300 ? other : std::clamp(v / 20, -1e5, 1e5);
}
bool on(El e) { if (!e) return false; std::string_view v = e.val(); return !(v == "0" || v == "false" || v == "off" || v == "none"); }
std::string text(double v) { return json::formatNumber(v); }
std::string fnv(std::string_view s) {
    std::uint64_t h = 0xCBF29CE484222325u;
    for (char c : s) h = (h ^ std::uint8_t(c)) * 0x100000001B3u;
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
    return b;
}

// ---- tables between the two ------------------------------------------------------------------------------------------

namespace {
struct Named { const char* name; std::int32_t rgb; };
const Named kHighlights[] = {{"black", 0}, {"blue", 0x0000FF}, {"cyan", 0x00FFFF}, {"green", 0x00FF00}, {"magenta", 0xFF00FF}, {"red", 0xFF0000}, {"yellow", 0xFFFF00}, {"white", 0xFFFFFF}, {"darkBlue", 0x00008B}, {"darkCyan", 0x008B8B}, {"darkGreen", 0x006400},
    {"darkMagenta", 0x800080}, {"darkRed", 0x8B0000}, {"darkYellow", 0x808000}, {"darkGray", 0xA9A9A9}, {"lightGray", 0xD3D3D3}};
}
const char* highlightName(std::int32_t c) { for (auto& h : kHighlights) if (h.rgb == c) return h.name; return nullptr; }
std::int32_t highlightColor(std::string_view n) { for (auto& h : kHighlights) if (n == h.name) return h.rgb; return -1; }
std::int32_t hexColor(std::string_view s) {
    if (!s.empty() && s[0] == '#') s.remove_prefix(1);
    std::uint32_t v = 0;
    if (s.size() != 6) return -1;
    auto r = std::from_chars(s.data(), s.data() + 6, v, 16);
    return r.ec == std::errc() && r.ptr == s.data() + 6 ? std::int32_t(v) : -1;
}
std::string colorHex(double c) { char b[16]; std::snprintf(b, sizeof b, "%06X", unsigned(std::max(0.0, c)) & 0xFFFFFF); return c < 0 ? "auto" : b; }
const char* const kNumbering[7] = {"bullet", "decimal", "lowerLetter", "upperLetter", "lowerRoman", "upperRoman", "japaneseCounting"};
const char* const kPageNumbers[6] = {"decimal", "lowerLetter", "upperLetter", "lowerRoman", "upperRoman", "japaneseCounting"};
const Line kLines[12] = {{"single", 8}, {"single", 16}, {"single", 24}, {"dotted", 8}, {"dashSmallGap", 8}, {"dashed", 8}, {"double", 8}, {"thickThinSmallGap", 16}, {"triple", 8}, {"thinThickSmallGap", 16}, {"single", 4}, {"single", 2}};

static const char* const kDates[2][8] = {{"", "M/d/yyyy", "ddd, MMM d, yyyy", "dddd, MMMM d, yyyy", "MM/dd/yy", "MMMM d, yyyy", "MMM d, yyyy", "MM/dd/yyyy"},
    {"", "yyyy/MM/dd", "yyyy/MM/dd (ddd)", "yyyy'\xE5\xB9\xB4'M'\xE6\x9C\x88'd'\xE6\x97\xA5' dddd", "yy/MM/dd", "yyyy'\xE5\xB9\xB4'M'\xE6\x9C\x88'd'\xE6\x97\xA5'", "yyyy/M/d", "yyyy-MM-dd"}};
static const char* const kTimes[6] = {"", "HH:mm:ss", "HH:mm", "H 'h' m 'min' s 's'", "H 'h' m 'min'", "h:mm am/pm"};
std::string datePicture(std::int32_t d, std::int32_t t, std::int32_t language) {
    std::string s = kDates[language == 1041][std::clamp(d, 0, 7)], u = kTimes[std::clamp(t, 0, 5)];
    return s.empty() ? u : u.empty() ? s : s + " " + u;
}
bool readDatePicture(std::string_view p, std::int32_t& date, std::int32_t& time) {
    for (int l = 0; l < 2; ++l) for (int d = 0; d < 8; ++d) for (int t = 0; t < 6; ++t) if ((d || t) && datePicture(d, t, l ? 1041 : 1033) == p) { date = d; time = t; return true; }
    auto has = [&](const char* s) { return p.find(s) != p.npos; };
    std::size_t clock = p.find_first_of("hH");
    std::string_view day = p.substr(0, clock);
    date = day.find_first_of("dMy") == day.npos ? 0 : has("dddd") ? 3 : has("MMMM") ? 5 : has("MMM") ? 6 : has("yyyy'") ? 5 : 1;
    time = clock == p.npos ? 0 : has("am") || has("AM") ? 5 : has("ss") ? 1 : 2;
    if (!date && !time) date = 1;
    return false;
}

bool isToggle(int id) { return id == prop::bold || id == prop::italic || id == prop::strike || id == prop::shadow || id == prop::caps; }
Props styleLook(const Props& defaults, const Props* table, const Props* paragraph, const Props* character) {
    Props p = defaults;
    if (table) p.merge(*table);
    if (paragraph) p.merge(*paragraph);
    if (!character) return p;
    Props q = p;
    q.merge(*character);
    for (int id : {prop::bold, prop::italic, prop::strike, prop::shadow, prop::caps}) if (character->has(id) && paragraph && paragraph->has(id)) {
        double a = paragraph->get(id), b = character->get(id);
        q.set(id, a != 0 && b != 0 ? 0.0 : a + b);
    }
    return q;
}
Props turned(Props p) {
    if (p.get(prop::rtl) == 0) return p;
    auto l = p.find(prop::left) ? std::optional(p.get(prop::left)) : std::nullopt, r = p.find(prop::right) ? std::optional(p.get(prop::right)) : std::nullopt;
    if (r) p.set(prop::left, *r); else p.unset(prop::left);
    if (l) p.set(prop::right, *l); else p.unset(prop::right);
    if (double a = p.get(prop::align); a == 0 || a == 2) p.set(prop::align, 2 - a);
    return p;
}
bool sameValue(int id, const Props& a, const Props& b) {
    auto *x = a.find(id), *y = b.find(id);
    if (x && y) return *x == *y;
    if (!x && !y) return true;
    const Props::Item& i = x ? *x : *y;
    return i.s.empty() && i.tabs.empty() && i.n == ((id >= prop::font && id <= prop::languageTag) || id == prop::listId ? 0 : prop::fallback(id));
}

LayoutPtr quickLayout(const Document& d, bool references, const std::function<bool()>& stop) {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    return Layout::of(d, references, nullptr, [&] { return std::chrono::steady_clock::now() > end || (stop && stop()); });
}

// ---- the 4D part --------------------------------------------------------------------------------------------------------

std::string attribute(const char* name, std::string_view value) { return std::string(" ") + name + "=\"" + xmlEscape(value) + "\""; }
std::string pack(const std::vector<double>& v) { std::string s; for (double d : v) { if (!s.empty()) s += ' '; s += text(d); } return s; }
std::vector<double> unpack(std::string_view s, std::size_t count) {
    std::vector<double> v;
    while (!s.empty() && v.size() <= count) {
        std::size_t e = std::min(s.find(' '), s.size());
        double d = number(s.substr(0, e), 1e300);
        if (d == 1e300 || std::fabs(d) > 1e12) return {};
        v.push_back(d);
        s.remove_prefix(std::min(e + 1, s.size()));
    }
    if (v.size() != count) v.clear();
    return v;
}
static bool isText(int id) { return (id >= prop::font && id <= prop::languageTag) || id == prop::style || id == prop::listId; }
static std::string named(int id, const std::string& s, const Names& n) { return id == prop::style && n.style ? n.style(s) : id == prop::listId && n.list ? n.list(s) : s; }
std::string packProps(const Props& p, const Names& names) {
    std::string o;
    for (const Props::Item& i : p.items()) {
        o += "<wr:set" + attribute("id", std::to_string(i.id));
        if (isText(i.id)) o += attribute("s", named(i.id, i.s, names)); else if (i.id != prop::tabs) o += attribute("n", text(i.n));
        if (i.id != prop::tabs) { o += "/>"; continue; }
        o += '>';
        for (const Tab& t : i.tabs) o += "<wr:tab" + attribute("at", text(t.at)) + attribute("align", std::to_string(t.align)) + attribute("leader", toUtf8(t.leader)) + "/>";
        o += "</wr:set>";
    }
    return o;
}
Props unpackProps(El e, const Names& names) {
    Props p;
    for (El s : e) {
        if (!s.is("set")) continue;
        int id = int(number(s.at("id"), -1));
        if (id == prop::tabs) {
            std::vector<Tab> t;
            for (El x : s) if (t.size() < 256) t.push_back({std::clamp(number(x.at("at")), -14400.0, 14400.0), std::clamp(int(number(x.at("align"), 1)), 1, 5), toUtf16(x.at("leader")).substr(0, 2)});
            p.setTabs(std::move(t));
        } else if (isText(id)) { std::string v = named(id, std::string(s.at("s")), names); if (!v.empty() && v.size() < 1000) p.set(id, std::move(v)); }
        else if (double n = number(s.at("n"), 1e300); n != 1e300) {
            bool known = prop::known(id) && id != prop::lineSpacing ? prop::valid(id, n) : id == prop::lineSpacing ? n > 0 && n <= 14400 : id == prop::colorAlpha ? n >= 0 && n <= 1 : id >= prop::spacingRule && id <= prop::listFormat && n >= 0 && n <= 100;
            if (known) p.set(id, n);
        }
    }
    return p;
}

std::vector<double> sectionNumbers(const Section& s) {
    const PageSetup& p = s.page;
    return {p.width, p.height, p.top, p.bottom, p.left, p.right, p.headerTop, p.headerBottom, p.footerTop, p.footerBottom, p.binding, double(p.facing), double(p.differentFirst), double(p.differentSides), p.firstTop, p.firstBottom, p.firstHeaderTop,
        p.firstHeaderBottom, p.firstFooterTop, p.firstFooterBottom, p.dead[0], p.dead[1], p.dead[2], p.dead[3], double(s.columns), s.columnSpace, double(s.separator), double(s.balance), double(int(s.writing)), double(s.start), double(s.firstNumber.has_value()),
        double(s.firstNumber.value_or(0)), double(s.numberFormat), s.grid, 0, 0};
}
void setSection(Section& s, const std::vector<double>& v) {
    if (v.size() != kSectionNumbers) return;
    auto length = [&](std::size_t i, double low = 0) { return std::clamp(v[i], low, 14400.0); };
    PageSetup& p = s.page;
    p.width = length(0, 20); p.height = length(1, 20); p.top = length(2); p.bottom = length(3); p.left = length(4); p.right = length(5); p.headerTop = length(6); p.headerBottom = length(7); p.footerTop = length(8); p.footerBottom = length(9); p.binding = length(10);
    p.facing = v[11] != 0; p.differentFirst = v[12] != 0; p.differentSides = v[13] != 0;
    p.firstTop = length(14); p.firstBottom = length(15); p.firstHeaderTop = length(16); p.firstHeaderBottom = length(17); p.firstFooterTop = length(18); p.firstFooterBottom = length(19);
    for (std::size_t i = 0; i < 4; ++i) p.dead[i] = length(20 + i);
    s.columns = std::int32_t(std::clamp(v[24], 1.0, 100.0)); s.columnSpace = std::clamp(v[25], 0.0, 5000.0); s.separator = v[26] != 0; s.balance = v[27] != 0;
    s.writing = Writing(int(std::clamp(v[28], 0.0, 2.0))); s.start = std::int32_t(std::clamp(v[29], 0.0, 3.0));
    s.firstNumber = v[30] != 0 ? std::optional(std::int32_t(std::clamp(v[31], -1e9, 1e9))) : std::nullopt;
    s.numberFormat = std::int32_t(std::clamp(v[32], 0.0, 5.0)); s.grid = std::clamp(v[33], 0.0, 1000.0);
}
std::string markOf(const Props& p, const Names& n) {
    std::string s;
    for (const Props::Item& i : p.items()) {
        std::string v = isText(i.id) ? named(i.id, i.s, n) : text(i.n);
        if (i.id == prop::style && i.s == "Normal") continue;                       // Word leaves it out
        s += std::to_string(i.id) + '=' + v;
        for (const Tab& t : i.tabs) s += ',' + text(t.at) + '/' + std::to_string(t.align) + toUtf8(t.leader);
        s += ';';
    }
    return fnv(s);
}
std::string markOf(const Table& t) {
    std::string s = pack(t.columns) + '|' + pack({double(t.headerRows), double(t.align), double(t.splitRows), t.indent}) + '|' + t.title + '|' + t.description;
    for (const Row& r : t.rows) {
        s += '\n' + pack({r.height, double(r.rule)});
        for (const Cell& c : r.cells) if (!c.covered) s += '|' + pack({double(c.colSpan), double(c.rowSpan), double(c.vertical), double(c.shading), double(c.borderColor), c.border, c.margins[0], c.margins[1], c.margins[2], c.margins[3]});
    }
    return fnv(s);
}
std::string markOf(const Section& s) { return fnv(pack(sectionNumbers(s))); }
std::string markOf(const PagePicture& p) { return fnv(p.asset + '|' + p.alt + '|' + pack({double(p.behind), p.x, p.y, p.width, p.height, p.rotation, p.crop[0], p.crop[1], p.crop[2], p.crop[3], double(p.wrap), double(p.lockAspect)})); }
std::string markOf(const Settings& s, const Info& i) { return fnv(pack({double(s.firstPage), s.defaultTab, double(s.language), i.created}) + '|' + markOf(s.defaults, {})); }
std::string markOf(const List& l) { std::string s; for (const ListLevel& k : l.levels) s += pack({double(k.format), double(k.start), k.indent, k.hanging}) + toUtf8(k.text) + '\n'; return fnv(s); }
std::string markOfRuns(const Paragraph& p, const Names& n) {
    std::string s = toUtf8(p.text);
    const Link* last = nullptr;
    for (const Run& r : p.runs) {
        s += '\n' + std::to_string(r.length) + ' ' + markOf(*r.props, n);
        if (r.link) s += (r.link.get() == last ? " ^" : " >") + std::to_string(r.link->type) + r.link->target;
        last = r.link.get();
        if (r.ruby) s += " ~" + std::to_string(r.ruby->align) + toUtf8(r.ruby->text);
    }
    for (const ObjectPtr& o : p.objects) s += '#' + std::to_string(int(o->kind));
    return fnv(s);
}
std::string markOfObjects(const Paragraph& p) {
    std::string s;
    for (const ObjectPtr& o : p.objects) s += std::to_string(int(o->kind)) + ' ' + pack({o->width, o->height, o->rotation, o->crop[0], o->crop[1], o->crop[2], o->crop[3], double(o->lockAspect), double(o->numberFormat), double(o->dateFormat), double(o->timeFormat)}) + o->alt + '|' + o->cached + '\n';
    return fnv(s);
}

}  // namespace wr::docx
