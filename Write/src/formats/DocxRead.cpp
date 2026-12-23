// DOCX to a document (12.2 of DESIGN.md), as Word, LibreOffice, Google Docs, Pages and this plug-in write it.
#include "Docx.h"
#include "Zip.h"
#include "core/Edit.h"
#include "render/Render.h"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace wr {
using namespace docx;
namespace {

using K = Object::Kind;
constexpr double kEmu = 12700;
std::string str(std::string_view s) { return std::string(s); }
bool isLinkName(std::string_view n) { std::string l = lower(n); return l == "hyperlink" || l == "followedhyperlink"; }
bool isCjk(std::string_view tag) { return tag.starts_with("ja") || tag.starts_with("zh") || tag.starts_with("ko"); }
std::int32_t whole(std::string_view s, std::int32_t other = 0) { return std::int32_t(std::clamp(number(s, other), -2e9, 2e9)); }
double localTime(std::string_view iso) {          // seconds since 1970; 0 when it is not a date
    int y = 0, m = 0, d = 0, h = 0, n = 0, s = 0;
    if (std::sscanf(str(iso.substr(0, 40)).c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &y, &m, &d, &h, &n, &s) < 3 || y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
    auto seconds = [](std::int64_t year, int month, int day, int hour, int minute, int second) {
        year -= month <= 2;
        std::int64_t era = year / 400, yoe = year - era * 400, doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
        return double((era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + hour * 3600 + minute * 60 + second);
    };
    double utc = seconds(y, m, d, h, n, s), local = utc;
    if (!iso.ends_with("Z")) return utc;
    for (int k = 0; k < 2; ++k) {                 // the local time that is this moment
        std::tm t{};
        t.tm_year = 70; t.tm_mday = 1; t.tm_isdst = -1;
        std::int64_t days = std::int64_t(local) / 86400;
        t.tm_mday += int(days); t.tm_sec = int(std::int64_t(local) - days * 86400);
        std::time_t z = std::mktime(&t);
        if (z == std::time_t(-1)) return utc;
        local += utc - double(z);
    }
    return local;
}
char32_t symbolOf(std::string_view font, char32_t c) {        // the characters of the symbol fonts that lists and texts use
    if (c >= 0xF000 && c < 0xF100) c -= 0xF000;
    std::string f = lower(font);
    if (f == "symbol") {
        static const char16_t greek[] = u"\u0391\u0392\u03A7\u0394\u0395\u03A6\u0393\u0397\u0399\u03D1\u039A\u039B\u039C\u039D\u039F\u03A0\u0398\u03A1\u03A3\u03A4\u03A5\u03C2\u03A9\u039E\u03A8\u0396", small[] = u"\u03B1\u03B2\u03C7\u03B4\u03B5\u03C6\u03B3\u03B7\u03B9\u03D5\u03BA\u03BB\u03BC\u03BD\u03BF\u03C0\u03B8\u03C1\u03C3\u03C4\u03C5\u03D6\u03C9\u03BE\u03C8\u03B6";
        if (c >= 'A' && c <= 'Z') return greek[c - 'A'];
        if (c >= 'a' && c <= 'z') return small[c - 'a'];
        switch (c) { case 0xB7: return 0x2022; case 0xA8: return 0x2666; case 0xAE: return 0x2192; case 0xAC: return 0x2190; case 0xB0: return 0xB0; case 0xB1: return 0xB1; case 0xB4: return 0xD7; case 0xB8: return 0xF7; case 0xB9: return 0x2260; case 0xA3: return 0x2264; case 0xB3: return 0x2265; case 0xA5: return 0x221E; case 0xD6: return 0x221A; default: return c; }
    }
    if (f == "wingdings") switch (c) {
        case 0x6C: return 0x25CF; case 0x6E: return 0x25A0; case 0x6F: return 0x25A1; case 0x71: return 0x2751; case 0x75: return 0x25C6; case 0x76: return 0x2756; case 0x9F: return 0x2022; case 0xA7: return 0x25AA; case 0xA8: return 0x25FB;
        case 0xD8: return 0x27A2; case 0xE0: return 0x2192; case 0xDF: return 0x2190; case 0xF0: return 0x21E8; case 0xFB: return 0x2717; case 0xFC: return 0x2713; case 0xFD: return 0x2612; case 0xFE: return 0x2611; case 0x4A: return 0x263A; default: return 0x2022;
    }
    return c;
}
std::u16string utf16(char32_t c) { std::string s; appendUtf8(s, std::uint32_t(c)); return toUtf16(s); }

// ---- the 4D part ------------------------------------------------------------------------------------------------------------

struct Stored : Exact {
    Tree tree;
    std::map<std::string, El> items;              // by kind and key
    std::set<std::string> used;
    int changed = 0;
    std::function<std::string(const std::string&)> styleId;
    std::map<std::string, Definition> definitions;

    bool load(std::string xml) {
        if (!tree.parse(std::move(xml))) return false;
        for (El e : tree.root()) {
            std::string kind = str(e.name());
            if (kind == "reference") {
                Definition& x = definitions[str(e.at("tag"))];
                Object& o = x.object;
                std::string_view k = e.at("kind");
                o.kind = k == "expression" ? K::expression : k == "html" ? K::html : k == "rtf" ? K::rtf : K::field;
                o.table = whole(e.at("table")); o.field = whole(e.at("field")); o.tableName = e.at("tableName"); o.fieldName = e.at("fieldName"); o.source = e.at("source"); o.format = e.at("format"); o.cached = e.at("cached");
                if (auto v = unpack(e.at("formats"), 3); v.size()) { o.dateFormat = std::int32_t(std::clamp(v[0], 0.0, 7.0)); o.timeFormat = std::int32_t(std::clamp(v[1], 0.0, 5.0)); o.numberFormat = std::int32_t(std::clamp(v[2], 0.0, 5.0)); }
                x.shown = e.has("shown") ? str(e.at("shown")) : o.cached;
            } else if (kind == "link") definitions[str(e.at("tag"))].link = link(e);
            else if (kind == "font" || kind == "settings") items[kind + (kind == "font" ? str(e.at("name")) : "")] = e;
            else items[kind + ' ' + str(e.at(e.has("id") ? "id" : "name"))] = e;
        }
        return true;
    }
    static std::shared_ptr<const Link> link(El e) { return std::make_shared<const Link>(Link{std::clamp(whole(e.at("type"), 1), 0, 3), str(e.at("target")), whole(e.at("value")), e.at("visited") == "1"}); }
    El take(const std::string& key) { auto i = items.find(key); if (i == items.end()) return {}; used.insert(key); return i->second; }
    bool same(std::string_view a, const std::string& b) { if (a == b) return true; ++changed; return false; }
    int leftOver() const { int n = changed; for (auto& i : items) n += i.second.name() != "font" && !used.count(i.first); return n; }

    void paragraph(const std::string& key, Paragraph& p, const Names& n) override {
        El e = take("paragraph " + key);
        if (!e) return;
        Names back;
        back.style = styleId;
        std::string runs = markOfRuns(p, n), objects = markOfObjects(p);
        if (e.has("look") && same(e.at("look"), markOf(*p.props, n))) p.props = share(unpackProps(e.child("props"), back));
        if (e.has("runs") && same(e.at("runs"), runs)) {
            std::vector<std::shared_ptr<const Link>> links;
            std::vector<Run> v;
            std::vector<Bookmark> marks;
            std::int64_t sum = 0;
            for (El x : e) {
                if (x.is("link")) links.push_back(link(x));
                else if (x.is("run")) {
                    Run r;
                    r.length = std::clamp(whole(x.at("length")), 0, p.length());
                    sum += r.length;
                    r.props = share(unpackProps(x, back));
                    if (std::size_t k = std::size_t(std::max(0, whole(x.at("link")))); k && k <= links.size()) r.link = links[k - 1];
                    if (x.has("ruby")) r.ruby = std::make_shared<const Ruby>(Ruby{toUtf16(x.at("ruby")), std::clamp(whole(x.at("align")), 0, 3)});
                    v.push_back(std::move(r));
                } else if (x.is("bookmark")) { std::int32_t a = std::clamp(whole(x.at("first")), 0, p.length()); marks.push_back({newId('b'), str(x.at("name")), a, std::clamp(whole(x.at("last")), a, p.length())}); }
            }
            if (sum == p.length() && !v.empty()) { p.runs = std::move(v); p.bookmarks = std::move(marks); }
        }
        if (e.has("objects") && same(e.at("objects"), objects)) {
            std::size_t k = 0;
            for (El x : e) if (x.is("object") && k < p.objects.size()) {
                ObjectPtr& to = p.objects[k++];
                auto v = unpack(x.at("v"), 8), f = unpack(x.at("formats"), 3);
                if (f.empty()) continue;
                Object o = *to;
                if (v.size()) { o.width = std::clamp(v[0], 0.0, 1e5); o.height = std::clamp(v[1], 0.0, 1e5); o.rotation = std::fmod(v[2], 360); for (std::size_t i = 0; i < 4; ++i) o.crop[i] = std::clamp(v[3 + i], -10.0, 1.0); o.lockAspect = v[7] != 0; }
                o.numberFormat = std::int32_t(std::clamp(f[0], 0.0, 5.0)); o.dateFormat = std::int32_t(std::clamp(f[1], 0.0, 7.0)); o.timeFormat = std::int32_t(std::clamp(f[2], 0.0, 5.0));
                o.format = x.at("format"); o.alt = x.at("alt"); o.cached = x.at("cached");
                to = std::make_shared<const Object>(std::move(o));
            }
        }
    }
    void table(const std::string& key, Table& t) override {
        El e = take("table " + key);
        if (!e || !same(e.at("seen"), markOf(t))) return;
        if (auto c = unpack(e.at("columns"), t.columns.size()); c.size()) for (std::size_t i = 0; i < c.size(); ++i) t.columns[i] = std::clamp(c[i], 1.0, 1e5);
        if (auto v = unpack(e.at("v"), 4); v.size()) { t.headerRows = std::int32_t(std::clamp(v[0], 0.0, 1e5)); t.align = std::int32_t(std::clamp(v[1], 0.0, 2.0)); t.splitRows = v[2] != 0; t.indent = std::clamp(v[3], -1e4, 1e4); }
        t.title = e.at("title"); t.description = e.at("description"); t.style = e.at("style");
        std::size_t y = 0;
        for (El r : e) if (r.is("row") && y < t.rows.size()) {
            Row& row = t.rows[y++];
            if (auto v = unpack(r.at("v"), 2); v.size()) { row.height = std::clamp(v[0], 0.0, 1e5); row.rule = std::int32_t(std::clamp(v[1], 0.0, 2.0)); }
            std::size_t x = 0;
            for (El c : r) {
                while (x < row.cells.size() && row.cells[x].covered) ++x;
                if (x >= row.cells.size()) break;
                Cell& cell = row.cells[x++];
                auto v = unpack(c.at("v"), 8);
                if (v.empty()) continue;
                cell.vertical = std::int32_t(std::clamp(v[0], 0.0, 2.0)); cell.shading = std::int32_t(std::clamp(v[1], -1.0, 16777215.0)); cell.borderColor = std::int32_t(std::clamp(v[2], -1.0, 16777215.0)); cell.border = std::clamp(v[3], 0.0, 100.0);
                for (std::size_t i = 0; i < 4; ++i) cell.margins[i] = std::clamp(v[4 + i], 0.0, 1000.0);
            }
        }
    }
    void section(const std::string& key, Section& s) override { if (El e = take("section " + key)) if (same(e.at("seen"), markOf(s))) setSection(s, unpack(e.at("v"), kSectionNumbers)); }
    void style(const std::string& name, Style& s, const Names& n) override {
        El e = take("style " + name);
        if (!e) return;
        if (e.has("original")) s.name = e.at("original");
        s.shortcut = e.at("shortcut");
        s.reserved = e.at("reserved") == "1";
        if (e.has("seen") && same(e.at("seen"), markOf(s.props, n))) s.props = unpackProps(e, {});
    }
    bool keepsList(const std::string& key) override { return items.count("list " + key) != 0; }
    void list(const std::string& key, List& l) override {
        El e = take("list " + key);
        if (!e || !e.has("seen") || !same(e.at("seen"), markOf(l))) return;
        std::vector<ListLevel> levels;
        for (El x : e) if (auto v = unpack(x.at("v"), 4); v.size() && levels.size() < 9) levels.push_back({std::int32_t(std::clamp(v[0], 0.0, 6.0)), toUtf16(x.at("text")), std::int32_t(std::clamp(v[1], -1e6, 1e6)), std::clamp(v[2], -14400.0, 14400.0), std::clamp(v[3], -14400.0, 14400.0)});
        if (!levels.empty()) l.levels = std::move(levels);
    }
    void settings(Document& d, const Names&) override {
        El e = take("settings");
        if (!e) return;
        Settings& s = d.settings;
        if (auto v = unpack(e.at("always"), 8); v.size()) {
            s.unit = std::int32_t(std::clamp(v[0], 0.0, 4.0)); s.widow = v[1] != 0; s.oppositePages = v[2] != 0; s.rightFirst = v[3] != 0; s.locked = v[4] != 0;
            s.linkColor = std::int32_t(std::clamp(v[5], -1.0, 16777215.0)); s.visitedColor = std::int32_t(std::clamp(v[6], -1.0, 16777215.0)); s.pageOrder = std::int32_t(std::clamp(v[7], -1.0, 1.0));
        }
        if (e.has("seen") && same(e.at("seen"), markOf(s, d.info))) {
            if (auto v = unpack(e.at("v"), 5); v.size()) {
                s.firstPage = std::int32_t(std::clamp(v[0], -1e6, 1e6)); s.defaultTab = std::clamp(v[1], 1.0, 14400.0); s.language = std::int32_t(std::clamp(v[2], 0.0, 1e6)); d.info.created = v[3];
                if (std::floor(v[4]) == d.info.modified) d.info.modified = v[4];
            }
            s.defaults = unpackProps(e, {});
        }
        d.fonts.clear();
        for (El f : tree.root()) if (f.is("font") && d.fonts.size() < 10000) d.fonts.push_back(str(f.at("name")));
    }
    bool picture(const std::string& name, const std::string& anchor, PagePicture& p) override {
        El e = take("pagePicture " + name);
        if (!e || !same(e.at("seen"), markOf(p))) return false;
        auto v = unpack(e.at("v"), 14);
        if (v.empty()) return false;
        auto length = [&](std::size_t i, double low) { return std::clamp(v[i], low, 1e5); };
        p.alt = e.at("alt"); p.behind = v[1] != 0; p.x = length(2, -1e5); p.y = length(3, -1e5); p.width = length(4, 0); p.height = length(5, 0); p.rotation = std::fmod(v[6], 360);
        for (std::size_t i = 0; i < 4; ++i) p.crop[i] = std::clamp(v[7 + i], -10.0, 1.0);
        p.mode = std::int32_t(std::clamp(v[11], 0.0, 5.0)); p.wrap = std::int32_t(std::clamp(v[12], 0.0, 3.0)); p.lockAspect = v[13] != 0;
        if (e.at("anchor") != anchor) return false;
        p.page = std::int32_t(std::clamp(v[0], -12.0, 1e6));
        return true;
    }
};

// ---- the reader -------------------------------------------------------------------------------------------------------------

struct Rel { std::string type, target; bool external = false; };
struct Part { std::string name; Tree tree; std::map<std::string, Rel, std::less<>> rels; };
struct Sheet {                                    // a style of the file, with what it inherits
    std::string type, id, name;                   // id: in the model
    El e;
    bool resolved = false, hidden = false;
    Props props;                                  // left and right are the start and the end of the line
    std::string number, level;                    // its list
    std::vector<const Sheet*> chain;              // tables: the basic one first
};
struct Side { bool set = false; double width = 0; std::int32_t color = 0; bool operator==(const Side&) const = default; };
struct CellLook { std::array<Side, 6> sides; std::int32_t shade = -1; std::array<double, 4> margins{0, 5.4, 0, 5.4}; Props props; };       // top, left, bottom, right, insideH, insideV
struct Field { std::string code; bool result = false; std::size_t items = 0; std::int32_t at = 0; std::shared_ptr<const Link> link; PropsPtr look; };
struct Item { Paragraph p; TablePtr table; std::string key, sheet, border; bool contextual = false, between = false; };
enum class Where { body, header, note };
struct Story { std::vector<Item> items; std::vector<Field> fields; Item now; bool open = false; };        // open: its mark was deleted, the next paragraph joins it
struct Context { Part* part; Where where = Where::body; int frame = 0, depth = 0; const Props* table = nullptr; bool sections = false; };
struct Line {                                     // the paragraph being read
    Context& c;
    Story& s;
    const Sheet* sheet;
    std::shared_ptr<const Link> link;
    std::vector<El>& boxes;                       // text boxes, for after it
};
struct Anchor { std::string paragraph, name, key, fromH, fromV, alignH, alignV; std::int32_t at = 0; int section = 0, frame = 0; PagePicture picture; };
struct Level { ListLevel look; bool own = false; std::string sheet; };
struct Abstract { std::string sign, link; std::vector<Level> levels; bool used = false; std::string list; };
struct Num { std::string abstract, list; std::map<int, int> starts; std::set<int> begun; bool own = false; std::vector<Level> levels; };

class Reader {
public:
    Reader(const Source& s, const ReadOptions& o, Report& report, Exact* x, std::map<std::string, Definition>* defs) : source(s), options(o), r(report), exact(x), definitions(defs) {}
    Document run();
private:
    const Source& source;
    const ReadOptions& options;
    Report& r;
    Exact* exact;
    std::map<std::string, Definition>* definitions;
    Stored stored;
    Document d;
    std::deque<Part> kept;
    Part* document = nullptr;
    Part *footnotes = nullptr, *endnotes = nullptr;
    std::map<std::string, Sheet, std::less<>> sheets;
    std::map<std::string, std::string> sheetNames, sheetIds;  // the name in the file by the model's ID, and back
    Sheet* usual = nullptr;                       // the default paragraph style
    std::map<std::string, Abstract, std::less<>> abstracts;
    std::map<std::string, Num, std::less<>> nums;
    std::map<std::string, std::string, std::less<>> themeFonts, themeColors, assets;
    std::set<std::string> ids, lists, bookmarks, usedSheets, notesUsed;
    std::vector<Anchor> anchors, headerAnchors;
    std::vector<std::pair<std::string, std::string>> pendingBookmarks;
    std::map<std::string, Blocks> headers;
    std::array<Blocks, frameCount> inherited;
    std::int64_t copied = 0;
    bool evenAndOdd = false, mirror = false, oldIndents = false;
    std::optional<std::int32_t> firstNumber;      // of the first section, as it stands in the file
    int paragraphs = 0;
    Names names;
    Story body;

    void lost(const char* kind) { r.add(Report::degraded, kind); }
    void dropped(const char* kind) { r.add(Report::stripped, kind); }
    void check() { if (options.stop && options.stop()) throw Bad{Err::cancelled, ""}; }

    // ---- parts ------------------------------------------------------------------------------------------------------------------
    static std::string resolved(const std::string& base, std::string target) {          // "" when it leaves the package
        if (target.empty()) return {};
        std::vector<std::string> v;
        auto split = [&](const std::string& s) {
            for (std::size_t i = 0; i <= s.size();) {
                std::size_t e = std::min(s.find('/', i), s.size());
                std::string x = s.substr(i, e - i);
                if (x == "..") { if (v.empty()) return false; v.pop_back(); } else if (!x.empty() && x != ".") v.push_back(x);
                i = e + 1;
            }
            return true;
        };
        if (target[0] != '/') { auto cut = base.rfind('/'); split(cut == base.npos ? "" : base.substr(0, cut)); }
        if (!split(target)) return {};
        std::string s;
        for (auto& x : v) s += (s.empty() ? "" : "/") + x;
        return s;
    }
    bool parse(const std::string& name, Tree& t) { Bytes b; if (name.empty() || !source.part(name, b)) return false; return t.parse(decodeText(b)); }
    Part* open(const std::string& name) {
        for (Part& p : kept) if (p.name == name) return &p;
        kept.emplace_back();
        Part& p = kept.back();
        if (!parse(name, p.tree)) { kept.pop_back(); return nullptr; }
        p.name = name;
        Tree t;
        auto cut = name.rfind('/');
        std::string folder = cut == name.npos ? "" : name.substr(0, cut + 1), file = cut == name.npos ? name : name.substr(cut + 1);
        if (parse(folder + "_rels/" + file + ".rels", t)) for (El e : t.root()) {
            std::string type = str(e.at("Type"));
            bool out = e.at("TargetMode") == "External";
            p.rels[str(e.at("Id"))] = {type.substr(type.rfind('/') + 1), out ? str(e.at("Target")) : resolved(name, str(e.at("Target"))), out};
        }
        return &p;
    }
    std::string related(const Part& p, std::string_view type) { for (auto& [id, x] : p.rels) if (x.type == type && !x.external) return x.target; return {}; }
    const Rel* rel(const Part& p, std::string_view id) { auto i = p.rels.find(id); return i == p.rels.end() ? nullptr : &i->second; }
    // The hash of a picture; "" when there is none that can be shown.
    std::string asset(const Part& p, std::string_view id) {
        const Rel* x = id.empty() ? nullptr : rel(p, id);
        if (!x) return {};
        if (auto i = assets.find(x->target); i != assets.end()) return i->second;
        std::string& hash = assets[x->target];
        if (source.asset) return hash = source.asset(x->target);
        Bytes b;
        if (x->external) { if (options.fetch) b = options.fetch(x->target); if (b.empty()) { dropped("externalPicture"); return {}; } }
        else if (!source.part(x->target, b)) return {};
        std::string mime = pictureInfo(b).mime;
        AssetPtr a = makeAsset(std::move(b));
        if (!a) return {};
        if (a->mime != mime) r.converted(mime == "image/bmp" ? "BMP" : "TIFF", "PNG");
        return hash = d.addAsset(std::move(a));
    }

    // ---- look ---------------------------------------------------------------------------------------------------------------------
    std::string font(El e, const char* name, const char* theme) {
        if (std::string_view t = e.at(theme); !t.empty()) if (auto i = themeFonts.find(t); i != themeFonts.end() && !i->second.empty()) return i->second;
        std::string f = str(e.at(name));
        return f.size() < 200 ? f : std::string();
    }
    std::int32_t color(El e, const char* value = "val", const char* theme = "themeColor", const char* tint = "themeTint", const char* shade = "themeShade") {
        std::int32_t plain_ = hexColor(e.at(value));
        auto t = themeColors.find(e.at(theme));
        std::int32_t c = t == themeColors.end() ? -1 : hexColor(t->second);
        if (c < 0) return plain_;
        auto part = [&](const char* n) { return e.has(n) ? std::strtoul(str(e.at(n)).c_str(), nullptr, 16) / 255.0 : -1; };
        double up = part(tint), down = part(shade), v[3] = {(c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0};
        double high = std::max({v[0], v[1], v[2]}), low = std::min({v[0], v[1], v[2]}), l = (high + low) / 2, m = l;
        if (down >= 0) m *= std::min(1.0, down);
        if (up >= 0) m = m * std::min(1.0, up) + 1 - std::min(1.0, up);
        std::int32_t out = 0;
        for (double x : v) {                      // another lightness, the same hue and saturation
            double s = high > low ? (high - low) / (1 - std::fabs(2 * l - 1)) : 0, k = high > low ? (x - l) / (high - low) : 0;
            out = out << 8 | std::int32_t(std::lround(std::clamp(m + k * s * (1 - std::fabs(2 * m - 1)), 0.0, 1.0) * 255));
        }
        if (plain_ >= 0 && std::abs((plain_ >> 16) - (out >> 16)) < 5 && std::abs((plain_ >> 8 & 255) - (out >> 8 & 255)) < 5 && std::abs((plain_ & 255) - (out & 255)) < 5) return plain_;       // rounded by Word
        return out;
    }
    std::int32_t shade(El e) {                    // -1: none
        std::string_view v = e.val();
        std::int32_t fill = color(e, "fill", "themeFill", "themeFillTint", "themeFillShade"), ink = color(e);
        if (v == "solid") return ink < 0 ? 0 : ink;
        double part = v.starts_with("pct") ? number(v.substr(3)) / 100 : v.empty() || v == "clear" || v == "nil" ? 0 : 0.5;
        if (part <= 0 || part > 1) return fill;
        std::int32_t a = std::max(ink, 0), b = fill < 0 ? 0xFFFFFF : fill, out = 0;
        for (int k = 16; k >= 0; k -= 8) out = out << 8 | std::int32_t(std::lround((a >> k & 255) * part + (b >> k & 255) * (1 - part)));
        return out;
    }
    void characters(El e, Props& p, bool tell = false) {      // w:rPr over what is there
        int caps = p.has(prop::caps) ? int(p.get(prop::caps)) : -1;
        bool struck = false;                      // by one of strike and dstrike: the other may say off
        auto note = [&](const char* kind, bool really = true) { if (tell && really) lost(kind); };
        for (El x : e) {
            if (x.space() == word14) { if (x.name() == "ligatures") { if (x.val() == "none") p.set(prop::ligatures, 0); else p.set(prop::ligatures, 1); } else if (tell && (x.name() == "glow" || x.name() == "reflection" || x.name() == "textOutline")) lost("textEffect"); continue; }
            std::string_view n = x.name();
            auto flag = [&](int id) { p.set(id, on(x) ? 1 : 0); };
            if (n == "rFonts") {
                std::string f = font(x, "ascii", "asciiTheme"), c = font(x, "cs", "cstheme"), a = font(x, "eastAsia", "eastAsiaTheme");
                if (f.empty()) f = font(x, "hAnsi", "hAnsiTheme");
                if (!f.empty()) p.set(prop::font, f);
                if (!a.empty()) p.set(prop::fontEast, a);
                if (!c.empty()) p.set(prop::fontComplex, c);
            } else if (n == "b") flag(prop::bold); else if (n == "i") flag(prop::italic); else if (n == "shadow") flag(prop::shadow); else if (n == "strike" || n == "dstrike") { struck = struck || on(x); p.set(prop::strike, struck ? 1 : 0); note("doubleStrikethrough", n == "dstrike" && on(x)); }
            else if (n == "caps") { if (on(x)) caps = 1; else if (caps != 2) caps = 0; }
            else if (n == "smallCaps") { if (on(x)) caps = 2; else if (caps != 1) caps = 0; }
            else if (n == "color") p.set(prop::color, color(x));
            else if (n == "spacing") p.set(prop::spacing, twips(x.val()));
            else if (n == "kern") p.set(prop::kerning, number(x.val()) > 0 ? 1 : 0);
            else if (n == "sz") { if (double z = number(x.val()) / 2; z > 0) p.set(prop::size, std::min(z, 4000.0)); }
            else if (n == "highlight") p.set(prop::highlight, highlightColor(x.val()));
            else if (n == "u") {
                std::string_view v = x.val();
                int k = v == "none" ? 0 : v.empty() || v == "single" || v == "thick" || v == "wave" || v == "wavyHeavy" ? 1 : v == "words" ? 2 : v == "double" || v == "wavyDouble" ? 3 : 4;
                note("underline", k == 4 || v == "thick" || v.starts_with("wav"));
                if (!v.empty() || !x.has("color")) p.set(prop::underline, k);      // Pages writes a color alone where nothing is underlined
                if (x.has("color") || x.has("themeColor")) p.set(prop::underlineColor, color(x, "color"));
            } else if (n == "shd") p.set(prop::backColor, shade(x));
            else if (n == "vertAlign") p.set(prop::script, x.val() == "superscript" ? 1 : x.val() == "subscript" ? 2 : 0);
            else if (n == "em") { std::string_view v = x.val(); p.set(prop::emphasis, v == "comma" ? 1 : v == "dot" || v == "underDot" ? 2 : v == "circle" ? 3 : 0); }
            else if (n == "lang") {
                std::string_view v = x.val(), a = x.at("eastAsia");
                bool east = isCjk(languageTagOf(d.settings.language));
                if (east ? !a.empty() : v.empty() && !a.empty()) p.set(prop::languageTag, str(a)); else if (!v.empty() && !(east && v == "en-US") && v.size() < 40) p.set(prop::languageTag, str(v));
            } else if (n == "eastAsianLayout") { if (x.has("vert")) { std::string_view v = x.at("vert"); p.set(prop::tateChuYoko, v == "0" || v == "false" || v == "off" ? 0 : 1); } note("twoLinesInOne", x.has("combine")); }
            else if (tell) {
                if (n == "w") { if (number(x.val(), 100) != 100) lost("characterScale"); }
                else if (n == "position") { if (number(x.val()) != 0) lost("textPosition"); }
                else if ((n == "outline" || n == "emboss" || n == "imprint") && on(x)) lost("textEffect");
                else if (n == "effect" && x.val() != "none") lost("textEffect");
                else if (n == "bdr" && x.val() != "none" && x.val() != "nil") lost("characterBorder");
                else if (n == "fitText") lost("fitText");
                else if (n == "rPrChange") dropped("revision");
            }
        }
        if (caps >= 0) p.set(prop::caps, caps);
    }
    static int lineStyle(El e) {                  // the nearest of ours
        std::string_view v = e.val();
        double w = number(e.at("sz"), 4);
        for (int i = 3; i <= 9; ++i) if (v == kLines[i].name) return i;
        if (v.starts_with("dash") || v.starts_with("dotD")) return 5;
        if (v == "double" || v == "wave" || v == "doubleWave") return 6;
        if (v.starts_with("thickThin")) return 7;
        if (v.starts_with("thinThick")) return 9;
        return w <= 3 ? 11 : w < 7 ? 10 : w < 12 ? 0 : w < 20 ? 1 : 2;
    }
    void paragraph(El e, Props& p, std::string* number_, std::string* level, bool tell = false) {     // w:pPr over what is there
        if (El n = e.child("numPr"); n && (n.child("numId") || n.child("ilvl"))) {
            if (El x = n.child("numId")) *number_ = str(x.val());
            if (El x = n.child("ilvl")) *level = str(x.val());
            if (n.child("numId")) p.unset(prop::left).unset(prop::indent);           // those of the list count
        }
        for (El x : e) {
            std::string_view n = x.name();
            if (x.space()) continue;
            auto flag = [&](int id) { p.set(id, on(x) ? 1 : 0); };
            if (n == "keepNext") flag(prop::keepNext); else if (n == "keepLines") flag(prop::keepLines); else if (n == "pageBreakBefore") flag(prop::pageBreakBefore); else if (n == "widowControl") flag(prop::widow); else if (n == "bidi") flag(prop::rtl);
            else if (n == "pBdr") {
                Side seen;
                std::string kind;
                bool mixed = false;
                static const std::pair<const char*, int> sides[] = {{"top", prop::borderTop}, {"left", prop::borderLeft}, {"start", prop::borderLeft}, {"bottom", prop::borderBottom}, {"right", prop::borderRight}, {"end", prop::borderRight}};
                for (auto& [side, id] : sides) if (El b = x.child(side)) {
                    bool shown = b.val() != "nil" && b.val() != "none" && !b.val().empty();
                    p.set(id, shown ? 1 : 0);
                    if (!shown) continue;
                    int style = lineStyle(b);
                    std::int32_t c = color(b, "color");
                    if (seen.set) { mixed |= seen.width != style || seen.color != c; continue; }
                    seen = {true, double(style), c};
                    p.set(prop::borderStyle, style).set(prop::borderColor, c).set(prop::borderSpace, std::clamp(number(b.at("space")), 0.0, 100.0));
                }
                if (mixed && tell) lost("paragraphBorder");
                if (x.child("bar") && tell) lost("paragraphBorder");
            } else if (n == "shd") p.set(prop::borderBack, shade(x));
            else if (n == "tabs") {
                std::vector<Tab> t = p.tabs();
                for (El y : x) {
                    if (!y.is("tab")) continue;
                    double at = twips(y.at("pos"));
                    std::string_view v = y.val(), l = y.at("leader");
                    std::erase_if(t, [&](const Tab& o) { return std::fabs(o.at - at) < 0.03; });
                    if (v == "clear" || t.size() >= 256) continue;
                    t.push_back({at, v == "center" ? 2 : v == "right" || v == "end" ? 3 : v == "decimal" ? 4 : v == "bar" ? 5 : 1, l == "dot" ? u"." : l == "hyphen" ? u"-" : l == "underscore" || l == "heavy" ? u"_" : l == "middleDot" ? u"\u00B7" : u""});
                }
                p.setTabs(std::move(t));
            } else if (n == "spacing") {
                auto space = [&](const char* exactly, const char* lines, const char* automatic, int id) {
                    std::string_view a = x.at(automatic);
                    if (!a.empty() && a != "0" && a != "false" && a != "off") p.set(id, 14);
                    else if (x.has(exactly)) p.set(id, std::max(0.0, twips(x.at(exactly)))); else if (x.has(lines)) p.set(id, std::max(0.0, number(x.at(lines)) * 0.12));
                };
                space("before", "beforeLines", "beforeAutospacing", prop::spaceBefore);
                space("after", "afterLines", "afterAutospacing", prop::spaceAfter);
                if (x.has("line")) {
                    std::string_view rule = x.at("lineRule");
                    double v = std::fabs(twips(x.at("line")));
                    if (rule == "exact" || rule == "atLeast") p.set(prop::lineSpacing, std::max(0.1, v)).set(prop::spacingRule, rule == "exact" ? 2 : 1); else p.set(prop::lineSpacing, v > 0 ? std::clamp(v / 12, 0.05, 132.0) : 1).set(prop::spacingRule, 0);
                }
            } else if (n == "ind") {
                auto side = [&](const char* a, const char* b, const char* chars, int id, double sign) {
                    if (x.has(a)) p.set(id, sign * twips(x.at(a))); else if (x.has(b)) p.set(id, sign * twips(x.at(b))); else if (x.has(chars) && number(x.at(chars)) != 0) p.set(id, sign * number(x.at(chars)) / 100 * 10.5);
                };
                side("left", "start", "leftChars", prop::left, 1);
                side("right", "end", "rightChars", prop::right, 1);
                side("firstLine", "firstLine", "firstLineChars", prop::indent, 1);
                side("hanging", "hanging", "hangingChars", prop::indent, -1);
            } else if (n == "jc") {
                std::string_view v = x.val();
                p.set(prop::align, v == "center" ? 1 : v == "right" || v == "end" ? 2 : v == "both" || v == "distribute" || v == "thaiDistribute" || v.ends_with("Kashida") ? 3 : 0);
                if (tell && v == "distribute") lost("distributedText");
            } else if (n == "outlineLvl") { double v = number(x.val(), 9); p.set(prop::outline, v >= 0 && v < 9 ? std::floor(v) + 1 : 0); }
            else if (tell) {
                if (n == "framePr") lost("textFrame"); else if (n == "snapToGrid" && !on(x)) lost("lineGrid"); else if (n == "pPrChange") dropped("revision");
                else if (n == "textAlignment" && x.val() != "auto" && x.val() != "baseline") lost("textAlignment");
            }
        }
    }
    // What differs from the defaults, for characters or for paragraphs.
    Props reduced(const Props& look, bool ofParagraph, bool listed = false) {
        Props p;
        for (const Props::Item& i : look.items()) {
            if (prop::ofParagraph(i.id) != ofParagraph) continue;
            if (sameValue(i.id, look, d.settings.defaults) && !(listed && (i.id == prop::left || i.id == prop::indent))) continue;
            if ((i.id == prop::fontEast || i.id == prop::fontComplex) && !d.settings.defaults.has(i.id) && i.s == look.text(prop::font)) continue;
            if (i.id == prop::languageTag && !d.settings.defaults.has(i.id) && sameName(i.s, languageTagOf(d.settings.language))) continue;
            if (i.id == prop::tabs) p.setTabs(i.tabs); else if (i.s.empty()) p.set(i.id, i.n); else p.set(i.id, i.s);
        }
        for (const Props::Item& i : d.settings.defaults.items()) if (i.id == prop::tabs && !ofParagraph) break; else if (prop::ofParagraph(i.id) == ofParagraph && i.id == prop::tabs && !look.has(i.id)) p.set(i.id, 0.0);
        return p;
    }

    void loadTheme(const std::string& name, const std::string& east);
    void loadStyles(const std::string& name);
    void resolve(Sheet&);
    void loadNumbering(const std::string& name);
    Level level(El);
    std::string listFor(const std::string& number, int level, bool& restart);
    void loadSettings(const std::string& name, std::string& eastTheme, El& root, Tree& t);
    void loadInfo(const Part& root);
    void loadOwn();

    // ---- characters of a paragraph -----------------------------------------------------------------------------------------
    void put(Story& s, std::u16string_view t, const PropsPtr& look, const std::shared_ptr<const Link>& link, const std::shared_ptr<const Ruby>& ruby = nullptr) {
        for (std::size_t k = s.fields.size(); k--;) if (!s.fields[k].result) { if (s.fields[k].code.size() < 100000) s.fields[k].code += toUtf8(t); return; }
        std::shared_ptr<const Link> l = link;
        for (std::size_t k = s.fields.size(); k-- && !l;) l = s.fields[k].link;
        Paragraph& p = s.now.p;
        if (p.text.size() + t.size() > (1u << 30)) throw Bad{Err::limit, "paragraph length"};
        std::size_t n = p.text.size();
        for (char16_t c : t) if (c >= 0x20 ? c != kObject : c == '\t' || c == kLineBreak || c == kPageBreak || c == kColumnBreak) p.text += c;
        n = p.text.size() - n;
        if (!n) return;
        Run x{std::int32_t(n), look, l, ruby};
        if (!p.runs.empty() && p.runs.back().sameLook(x)) p.runs.back().length += x.length; else p.runs.push_back(std::move(x));
    }
    void put(Story& s, Object o, const PropsPtr& look, const std::shared_ptr<const Link>& link) {
        for (const Field& f : s.fields) if (!f.result) return;
        std::shared_ptr<const Link> l = link;
        for (std::size_t k = s.fields.size(); k-- && !l;) l = s.fields[k].link;
        if (o.id.empty()) o.id = newId('o');
        Paragraph& p = s.now.p;
        p.text += kObject;
        p.objects.push_back(std::make_shared<const Object>(std::move(o)));
        Run x{1, look, l, nullptr};
        if (!p.runs.empty() && p.runs.back().sameLook(x)) ++p.runs.back().length; else p.runs.push_back(std::move(x));
    }
    static PropsPtr cut(Paragraph& p, std::int32_t at) {      // the end of a paragraph away; the look of what was there first
        PropsPtr look;
        while (p.length() > at && !p.runs.empty()) {
            Run& x = p.runs.back();
            std::int32_t n = std::min(x.length, p.length() - at);
            look = x.props;
            for (std::int32_t k = 0; k < n; ++k) { if (p.text.back() == kObject && !p.objects.empty()) p.objects.pop_back(); p.text.pop_back(); }
            if ((x.length -= n) <= 0) p.runs.pop_back();
        }
        for (Bookmark& b : p.bookmarks) { b.first = std::min(b.first, at); b.last = std::min(b.last, at); }
        return look;
    }
    PropsPtr look(El rPr, const Line& l, bool* hidden = nullptr, bool tell = false) {
        const Sheet* s = nullptr;
        if (El e = rPr.child("rStyle")) if (auto i = sheets.find(e.val()); i != sheets.end() && i->second.type == "character") s = &i->second;
        std::shared_ptr<const Link> link = l.link;
        for (std::size_t k = l.s.fields.size(); k-- && !link;) link = l.s.fields[k].link;
        bool linkSheet = s && isLinkName(s->name), automatic = linkSheet && link && link->type != 3;
        Props p = styleLook(d.settings.defaults, l.c.table, l.sheet ? &l.sheet->props : nullptr, s && !automatic ? &s->props : nullptr);
        characters(rPr, p, tell);
        if (hidden) { El v = rPr.child("vanish"); *hidden = v ? on(v) : (s && s->hidden) || (l.sheet && l.sheet->hidden); }
        bool plainLink = link && link->type != 3 && !automatic && (p.get(prop::color) < 0 || p.get(prop::underline) == 0);
        Props q = reduced(p, false);
        if (s && !linkSheet) { q.set(prop::style, s->id); usedSheets.insert(s->id); }
        if (plainLink) q.set(prop::linkLook, 0);
        return share(std::move(q));
    }
    static std::vector<std::string> words(const std::string& code) {
        std::vector<std::string> v;
        for (std::size_t i = 0; i < code.size() && v.size() < 200;) {
            if (code[i] == ' ' || code[i] == '\t' || code[i] == '\n' || code[i] == '\r') { ++i; continue; }
            std::string w;
            if (code[i] == '"') { for (++i; i < code.size() && code[i] != '"'; ++i) { if (code[i] == '\\' && i + 1 < code.size() && (code[i + 1] == '"' || code[i + 1] == '\\')) ++i; w += code[i]; } ++i; }
            else while (i < code.size() && code[i] != ' ' && code[i] != '\t' && code[i] != '\n' && code[i] != '\r') w += code[i++];
            v.push_back(std::move(w));
        }
        return v;
    }
    std::shared_ptr<const Link> linkTo(std::string target, const std::string& anchor, bool file = false) {
        std::string head = lower(trim(target).substr(0, 32));
        Link x;
        if (target.empty()) { if (anchor.empty()) return nullptr; x.type = 3; x.target = anchor; return std::make_shared<const Link>(std::move(x)); }
        std::size_t colon = head.find(':'), slash = head.find_first_of("/?#");
        std::string scheme = colon == head.npos || colon < 2 || (slash != head.npos && slash < colon) ? "" : head.substr(0, colon);
        for (char c : scheme) if (static_cast<unsigned char>(c) <= 32) scheme = "javascript";                               // hides one
        if (scheme == "javascript" || scheme == "vbscript" || scheme == "data") { dropped("unsafeLink"); return nullptr; }
        if (scheme.empty() || scheme == "file" || file) {
            x.type = 2;
            for (std::size_t i = 0; i < target.size(); ++i) {
                if (target[i] == '%' && i + 2 < target.size() && std::isxdigit(static_cast<unsigned char>(target[i + 1])) && std::isxdigit(static_cast<unsigned char>(target[i + 2]))) { x.target += char(std::strtoul(target.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
                else x.target += target[i];
            }
            if (lower(x.target.substr(0, 8)) == "file:///") x.target.erase(0, x.target.size() > 9 && x.target[9] == ':' ? 8 : 7); else if (lower(x.target.substr(0, 5)) == "file:") x.target.erase(0, 5);
            if (!validUtf8(x.target)) x.target = target;
        } else x.target = target;
        if (!anchor.empty()) x.target += "#" + anchor;
        return std::make_shared<const Link>(std::move(x));
    }
    void closeField(Line&);
    void ruby(El, const PropsPtr&, Line&);
    void run(El, Line&);
    void inlines(El, Line&);
    void control(El, Line&);
    void drawing(El, const PropsPtr&, Line&);
    void vector(El, const PropsPtr&, Line&);
    void picture(El blip, El shape, El host, double width, double height, const PropsPtr&, Line&);
    void bookmark(El, Line*);
    El alternative(El);

    // ---- blocks -------------------------------------------------------------------------------------------------------------------
    void paragraph(El, Context&, Story&);
    void blocks(El, Context&, Story&);
    void table(El, Context&, Story&);
    CellLook cellLook(const std::vector<const Sheet*>&, El tblPr, unsigned mask);
    void border(Side&, El);
    Blocks settled(Story&);
    Blocks story(const std::string& name, int frame);
    void section(El, const std::string& key);
    void pages();
    void leftovers();
};

// ---- settings, styles, lists -------------------------------------------------------------------------------------------

void Reader::loadTheme(const std::string& name, const std::string& east) {
    Part* p = open(name);
    if (!p) return;
    El parts = p->tree.root().child("themeElements");
    static const std::pair<const char*, const char*> scripts[] = {{"ja", "Jpan"}, {"ko", "Hang"}, {"zh-TW", "Hant"}, {"zh-HK", "Hant"}, {"zh", "Hans"}};
    for (auto& [kind, prefix] : {std::pair{"majorFont", "major"}, {"minorFont", "minor"}}) {
        El f = parts.child("fontScheme").child(kind);
        std::string latin = str(f.child("latin").at("typeface")), a = str(f.child("ea").at("typeface")), c = str(f.child("cs").at("typeface"));
        if (a.empty()) for (auto& [tag, script] : scripts) if (a.empty() && east.starts_with(tag)) for (El x : f) if (x.is("font") && x.at("script") == script) a = x.at("typeface");
        std::string s = prefix;
        themeFonts[s + "Ascii"] = themeFonts[s + "HAnsi"] = latin;
        themeFonts[s + "EastAsia"] = a;
        themeFonts[s + "Bidi"] = c;
    }
    for (El x : parts.child("clrScheme")) if (El v = x.first()) themeColors[str(x.name())] = str(v.name() == "sysClr" ? v.at("lastClr") : v.val());
    static const std::pair<const char*, const char*> same[] = {{"dark1", "dk1"}, {"text1", "dk1"}, {"light1", "lt1"}, {"background1", "lt1"}, {"dark2", "dk2"}, {"text2", "dk2"}, {"light2", "lt2"}, {"background2", "lt2"}, {"hyperlink", "hlink"}, {"followedHyperlink", "folHlink"}};
    for (auto& [a, b] : same) if (auto i = themeColors.find(b); i != themeColors.end()) themeColors[a] = i->second;
}
void Reader::resolve(Sheet& s) {
    if (s.resolved) return;
    std::vector<Sheet*> chain;
    for (Sheet* x = &s; x && chain.size() < 100;) {
        chain.push_back(x);
        if (x->resolved) break;
        auto i = sheets.find(x->e.child("basedOn").val());
        x = i == sheets.end() || i->second.type != s.type || std::find(chain.begin(), chain.end(), &i->second) != chain.end() ? nullptr : &i->second;
    }
    for (std::size_t k = chain.size(); k--;) {
        Sheet& x = *chain[k];
        if (x.resolved) continue;
        if (k + 1 < chain.size()) { const Sheet& b = *chain[k + 1]; x.props = b.props; x.number = b.number; x.level = b.level; x.chain = b.chain; x.hidden = b.hidden; }
        if (x.type != "character") paragraph(x.e.child("pPr"), x.props, &x.number, &x.level);
        El look = x.e.child("rPr");
        characters(look, x.props);
        if (El v = look.child("vanish")) x.hidden = on(v);
        if (x.type == "table") x.chain.push_back(&x);
        x.resolved = true;
    }
}
void Reader::loadStyles(const std::string& name) {
    Part* p = open(name);
    El root = p ? p->tree.root() : El{};
    El defaults = root.child("docDefaults"), text_ = defaults.child("rPrDefault").child("rPr");
    Settings& t = d.settings;
    if (El l = text_.child("lang")) {
        std::string_view a = l.at("eastAsia"), v = l.val();
        std::string head;
        if (Bytes b; isCjk(a) && !isCjk(v) && source.part(document->name, b)) {              // the text tells which of the two counts
            for (std::size_t i = 0; i + 2 < b.size(); ++i) if ((b[i] >= 0xE4 && b[i] <= 0xE9) || (b[i] == 0xE3 && b[i + 1] >= 0x81 && b[i + 1] <= 0x83) || (b[i] >= 0xEA && b[i] <= 0xED)) { head = str(a); break; }
        }
        if (std::int32_t id = lcidOf(head.empty() ? str(v) : head)) t.language = id;
    }
    t.defaults = Props().set(prop::font, std::string("Times New Roman")).set(prop::size, 10.0);
    characters(text_, t.defaults);
    std::string none;
    paragraph(defaults.child("pPrDefault").child("pPr"), t.defaults, &none, &none);
    const El hang = defaults.child("pPrDefault").child("pPr").child("overflowPunct");
    d.settings.hanging = !hang || on(hang);       // on unless a document turns it off
    t.defaults.unset(prop::languageTag);
    for (int id : {prop::fontEast, prop::fontComplex}) if (t.defaults.text(id) == t.defaults.text(prop::font)) t.defaults.unset(id);
    {   // what only repeats how it is without
        Props q;
        for (const Props::Item& i : t.defaults.items()) if (!sameValue(i.id, t.defaults, {}) || i.id == prop::size) { if (i.id == prop::tabs) q.setTabs(i.tabs); else if (i.s.empty()) q.set(i.id, i.n); else q.set(i.id, i.s); }
        t.defaults = turned(std::move(q));
    }
    std::vector<Sheet*> order;
    std::set<std::string> taken;
    for (El e : root) {
        if (!e.is("style")) continue;
        std::string id = str(e.at("styleId"));
        if (id.empty() || sheets.count(id) || sheets.size() > 20000) continue;
        Sheet& s = sheets[id];
        s.e = e;
        s.type = e.has("type") ? str(e.at("type")) : "paragraph";
        s.name = str(e.child("name").val());
        if (s.name.empty()) s.name = id;
        std::string_view def = e.at("default");
        if (def == "1" || def == "true" || def == "on") { if (s.type == "paragraph" && !usual) usual = &s; else if (s.type == "character") s.type = "none"; }
        order.push_back(&s);
    }
    for (Sheet* s : order) {
        std::string id;
        for (auto& [k, v] : sheets) if (&v == s) { id = k; break; }
        if (s == usual) id = "Normal"; else if (id == "Normal" || taken.count(id)) id += "-2";
        s->id = id;
        taken.insert(id);
        resolve(*s);
        if (isLinkName(s->name) && s->type == "character") { if (s->props.has(prop::color)) (lower(s->name) == "hyperlink" ? t.linkColor : t.visitedColor) = std::int32_t(s->props.get(prop::color)); continue; }
        if (s->type != "paragraph" && s->type != "character") continue;
        sheetNames[s->id] = s->name;
        sheetIds.emplace(s->name, s->id);
        if (id == "WrNormal") continue;
        Style y;
        y.id = s->id; y.name = s->name; y.paragraph = s->type == "paragraph"; y.reserved = s == usual || id == "DefaultText";
        y.props = turned(s->props);
        d.styles.push_back(std::move(y));
    }
}
Level Reader::level(El e) {
    Level l;
    l.own = true;
    std::string_view f = e.child("numFmt").val();
    if (El a = e.child("AlternateContent"); f.empty() && a) f = alternative(a).child("numFmt").val();
    int format = 1;
    bool known = f.empty() || f == "none" || f == "decimalFullWidth";
    for (int k = 0; k < 7; ++k) if (f == kNumbering[k]) { format = k; known = true; }
    if (f.starts_with("chineseCount") || f.starts_with("ideographDigital") || f.starts_with("japaneseDigital") || f.starts_with("taiwaneseCount") || f.starts_with("koreanDigital")) { format = 6; known = true; }
    if (!known) lost("numberFormat");
    std::string font_ = font(e.child("rPr").child("rFonts"), "ascii", "asciiTheme");
    std::u16string t = toUtf16(e.child("lvlText").val());
    if (t.size() > 100) t.resize(100);
    if (format == 0) {
        std::u16string u;
        for (char16_t c : t) u += utf16(symbolOf(c >= 0xF000 && c < 0xF100 && font_ != "Symbol" ? "Wingdings" : font_, c));
        t = u == u"o" && font_.starts_with("Courier") ? u"\u25CB" : u;
        if (e.child("lvlPicBulletId")) { lost("pictureBullet"); t = u"\u2022"; }
    } else if (f == "none") {
        std::u16string own = u"%" + std::u16string(1, char16_t(u'1' + std::clamp(whole(e.at("ilvl")), 0, 8)));
        if (std::size_t k = t.find(own); k != t.npos) t.erase(k, 2);
    }
    if (on(e.child("isLgl"))) lost("legalNumbering");
    Props p;
    std::string none;
    paragraph(e.child("pPr"), p, &none, &none);
    l.look = {format, t, whole(e.child("start").val(), 1), p.get(prop::left) + p.get(prop::indent), -p.get(prop::indent)};
    l.look.start = std::clamp(l.look.start, 0, 1000000);
    l.sheet = str(e.child("pStyle").val());
    return l;
}
void Reader::loadNumbering(const std::string& name) {
    Part* p = open(name);
    if (!p) return;
    std::set<std::string> signs;
    std::vector<std::string> order;
    for (El e : p->tree.root()) {
        if (e.is("abstractNum")) {
            Abstract& a = abstracts[str(e.at("abstractNumId"))];
            a.sign = str(e.child("nsid").val());
            if (a.sign.size() != 8 || !signs.insert(a.sign).second) a.sign.clear();
            a.link = str(e.child("numStyleLink").val());
            a.levels.clear();
            for (El x : e) if (x.is("lvl")) {
                std::size_t k = std::size_t(std::clamp(whole(x.at("ilvl")), 0, 8));
                if (a.levels.size() <= k) a.levels.resize(k + 1);
                a.levels[k] = level(x);
            }
            order.push_back(str(e.at("abstractNumId")));
        } else if (e.is("num")) {
            Num& n = nums[str(e.at("numId"))];
            n.abstract = str(e.child("abstractNumId").val());
            for (El x : e) if (x.is("lvlOverride")) {
                int k = std::clamp(whole(x.at("ilvl")), 0, 8);
                if (El s = x.child("startOverride")) n.starts[k] = std::clamp(whole(s.val(), 1), 0, 1000000);
                if (El l = x.child("lvl")) { n.own = true; if (n.levels.size() <= std::size_t(k)) n.levels.resize(std::size_t(k) + 1); n.levels[std::size_t(k)] = level(l); }
            }
        }
    }
    for (auto& [id, a] : abstracts) if (!a.link.empty() && a.levels.empty()) {               // its levels are those of a list style
        auto s = sheets.find(a.link);
        if (s == sheets.end()) continue;
        auto n = nums.find(s->second.number);
        auto o = n == nums.end() ? abstracts.end() : abstracts.find(n->second.abstract);
        if (o != abstracts.end()) a.levels = o->second.levels;
    }
    for (const std::string& id : order) {         // our own lists stay, also when nothing uses them
        Abstract& a = abstracts[id];
        if (a.sign.empty() || a.levels.empty() || !exact->keepsList("l" + a.sign)) continue;
        List l{"l" + a.sign, {}};
        for (const Level& v : a.levels) l.levels.push_back(v.look);
        exact->list(l.id, l);
        a.list = l.id;
        lists.insert(l.id);
        d.lists.push_back(std::move(l));
    }
}
// The list for a paragraph with this number; "" for none. restart: it counts anew here.
std::string Reader::listFor(const std::string& id, int at, bool& restart) {
    auto i = nums.find(id);
    if (i == nums.end()) return {};
    Num& n = i->second;
    auto j = abstracts.find(n.abstract);
    if (j == abstracts.end() || j->second.levels.empty()) return {};
    Abstract& a = j->second;
    auto start = n.starts.find(at);
    bool first = n.begun.insert(at).second;
    if (n.list.empty()) {
        bool own = n.own;
        for (auto& [k, v] : n.starts) own |= std::size_t(k) >= a.levels.size() || v != a.levels[std::size_t(k)].look.start;
        if (!own && !a.list.empty()) n.list = a.list;
        else {
            List l;
            l.id = a.sign.empty() ? newId('l') : "l" + a.sign + (own ? "-" + id : "");
            std::vector<Level> v = a.levels;
            if (n.levels.size() > v.size()) v.resize(n.levels.size());
            for (std::size_t k = 0; k < n.levels.size(); ++k) if (n.levels[k].own) v[k] = n.levels[k];
            for (auto& [k, s] : n.starts) if (std::size_t(k) < v.size()) v[std::size_t(k)].look.start = s;
            for (const Level& x : v) l.levels.push_back(x.look);
            n.list = l.id;
            if (!own) a.list = l.id;
            if (d.lists.size() > 100000) throw Bad{Err::limit, "lists"};
            d.lists.push_back(std::move(l));
        }
    }
    restart = first && start != n.starts.end() && n.list == a.list && a.used;
    a.used = true;
    return n.list;
}
void Reader::loadInfo(const Part& root) {
    Tree t;
    if (parse(related(root, "core-properties"), t)) for (El e : t.root()) {
        std::string_view n = e.name();
        std::string v = str(e.text());
        if (n == "title") d.info.title = v; else if (n == "subject") d.info.subject = v; else if (n == "creator") d.info.author = v; else if (n == "description") d.info.notes = v; else if (n == "created") d.info.created = localTime(trim(v)); else if (n == "modified") d.info.modified = localTime(trim(v));
    }
    Tree u;
    if (parse(related(root, "extended-properties"), u)) d.info.company = str(u.root().child("Company").text());
}
void Reader::loadOwn() {
    if (exact) return;
    exact = &stored;
    definitions = &stored.definitions;
    stored.styleId = [this](const std::string& n) { auto i = sheetIds.find(n); return i == sheetIds.end() ? std::string() : i->second; };
    for (const std::string& n : source.names) {
        if (!n.starts_with("customXml/item") || !n.ends_with(".xml") || n.starts_with("customXml/itemProps")) continue;
        Bytes b;
        if (!source.part(n, b)) continue;
        std::string x = decodeText(b);
        if (x.find(kNamespace) == x.npos || x.substr(0, 1000).find("document") == x.npos) { dropped("customXml"); continue; }
        if (!stored.load(std::move(x))) { stored.items.clear(); stored.definitions.clear(); r.add(Report::warnings, "damaged4DData"); }
    }
}

// ---- inside a paragraph ------------------------------------------------------------------------------------------------------

El Reader::alternative(El e) {                    // of mc:AlternateContent: the branch that can be read
    El other = e.child("Fallback"), first;
    for (El c : e) if (c.is("Choice")) {
        if (!first) first = c;
        if (c.find("blip") || c.find("txbxContent") || !c.find("drawing")) return c;
    }
    return other && other.first() ? other : first;
}
void Reader::closeField(Line& l) {
    Story& s = l.s;
    if (s.fields.empty()) return;
    Field f = std::move(s.fields.back());
    s.fields.pop_back();
    if (std::any_of(s.fields.begin(), s.fields.end(), [](const Field& x) { return !x.result; })) return;            // inside the code of another one
    std::vector<std::string> w = words(f.code);
    std::string kind = w.empty() ? "" : w[0];
    for (char& c : kind) c = char(std::toupper(static_cast<unsigned char>(c)));
    if (kind.empty() || kind == "HYPERLINK") return;
    const bool here = f.items == s.items.size();
    auto shown = [&] { return here && f.at <= s.now.p.length() ? toUtf8(s.now.p.text.substr(std::size_t(f.at))) : std::string(); };
    auto replace = [&](Object o) { PropsPtr look = cut(s.now.p, f.at); put(s, std::move(o), look ? look : f.look, l.link); };
    Object o;
    if ((kind == "PAGE" || kind == "NUMPAGES" || kind == "SECTIONPAGES" || kind == "DATE" || kind == "TIME") && here) {
        o.kind = kind == "PAGE" ? K::pageNumber : kind == "DATE" || kind == "TIME" ? K::dateTime : K::pageCount;
        if (kind == "SECTIONPAGES") lost("sectionPages");
        std::string format, picture;
        for (std::size_t i = 1; i + 1 < w.size(); ++i) { if (w[i] == "\\*" && lower(w[i + 1]) != "mergeformat") format = w[i + 1]; if (w[i] == "\\@") picture = w[i + 1]; }
        if (o.kind == K::dateTime) {
            if (picture.empty()) (kind == "DATE" ? o.dateFormat : o.timeFormat) = kind == "DATE" ? 1 : 2;
            else if (!readDatePicture(picture, o.dateFormat, o.timeFormat)) lost("dateFormat");
            o.cached = shown();
        } else {
            std::string low = lower(format);
            bool capital = !format.empty() && format[0] >= 'A' && format[0] <= 'Z' && format != "Arabic";
            o.numberFormat = low == "alphabetic" ? (capital ? 2 : 1) : low == "roman" ? (capital ? 4 : 3) : low.starts_with("dbnum") || low.starts_with("kanjinum") || low.starts_with("chinesenum") ? 5 : 0;
        }
        replace(std::move(o));
    } else if (kind == "TOC") {
        o.kind = K::toc;
        if (!here) {                              // the paragraphs of its result become one
            if (f.items >= s.items.size() || s.items[f.items].table) { r.add(Report::unresolvedFields, kind); return; }
            std::u16string all = s.items[f.items].p.text.substr(std::size_t(std::min(f.at, s.items[f.items].p.length())));
            for (std::size_t k = f.items + 1; k < s.items.size(); ++k) if (!s.items[k].table) all += u"\n" + s.items[k].p.text;
            if (!s.now.p.text.empty()) all += u"\n" + s.now.p.text;
            std::erase(all, kObject);
            Item head = std::move(s.items[f.items]);
            s.items.resize(f.items);
            if (PropsPtr look = cut(head.p, f.at)) f.look = look;
            o.cached = toUtf8(all);
            s.now = std::move(head);
            put(s, std::move(o), f.look, nullptr);
        } else { o.cached = shown(); replace(std::move(o)); }
    } else if (kind == "EQ") {                    // ruby, as older versions of Word write it
        std::size_t up = f.code.find("\\up"), a = up == f.code.npos ? up : f.code.find('(', up), b = a == f.code.npos ? a : f.code.find(')', a), c = b == f.code.npos ? b : f.code.find_first_of(",;", b), e = f.code.rfind(')');
        if (e != f.code.npos && c != f.code.npos && c + 1 < e && here) {
            cut(s.now.p, f.at);
            put(s, toUtf16(std::string_view(f.code).substr(c + 1, e - c - 1)), f.look, l.link, std::make_shared<const Ruby>(Ruby{toUtf16(std::string_view(f.code).substr(a + 1, b - a - 1)), 1}));
        } else r.add(Report::unresolvedFields, kind);
    } else if (kind == "SYMBOL" && w.size() > 1) {
        std::string family;
        for (std::size_t i = 2; i + 1 < w.size(); ++i) if (w[i] == "\\f") family = w[i + 1];
        double c = w[1].starts_with("0x") ? double(std::strtoul(w[1].c_str(), nullptr, 16)) : number(w[1]);
        if (here && c >= 32 && c < 0x10000) { cut(s.now.p, f.at); put(s, utf16(symbolOf(family, char32_t(c))), f.look, l.link); }
    } else if (kind == "FORMTEXT" || kind == "FORMCHECKBOX" || kind == "FORMDROPDOWN") lost("formField");
    else r.add(Report::unresolvedFields, kind);   // its last result stays as text
}
void Reader::ruby(El e, const PropsPtr& look_, Line& l) {
    auto collect = [&](El host, PropsPtr* first) {
        Story s;
        s.now.p.runs.clear();
        std::vector<El> none;
        Line in{l.c, s, l.sheet, nullptr, none};
        inlines(host, in);
        std::u16string t;
        for (char16_t c : s.now.p.text) if (c >= 0x20 && c != kObject) t += c;
        if (first && !s.now.p.runs.empty()) *first = s.now.p.runs[0].props;
        return t;
    };
    PropsPtr look = look_;
    std::u16string base = collect(e.child("rubyBase"), &look), over = collect(e.child("rt"), nullptr);
    std::string_view a = e.child("rubyPr").child("rubyAlign").val();
    if (base.empty()) return;
    put(l.s, base, look, l.link, over.empty() ? nullptr : std::make_shared<const Ruby>(Ruby{over, a == "center" || a.empty() ? 0 : a == "left" ? 2 : a == "right" ? 3 : 1}));
}
void Reader::run(El e, Line& l) {
    El rPr = e.child("rPr");
    bool hidden = false;
    PropsPtr shown = look(rPr, l, &hidden, true);
    if (rPr.child("del")) return;
    auto say = [&](std::u16string_view t) { put(l.s, t, shown, l.link); };
    for (El x : e) {
        if (x.space()) continue;
        std::string_view n = x.name();
        if (n == "fldChar") {
            std::string_view t = x.at("fldCharType");
            if (t == "begin") { if (l.s.fields.size() >= 100) throw Bad{Err::limit, "nested fields"}; Field f; f.items = l.s.items.size(); f.at = l.s.now.p.length(); f.look = shown; l.s.fields.push_back(std::move(f)); }
            else if (t == "separate" && !l.s.fields.empty()) {
                Field& f = l.s.fields.back();
                f.result = true;
                std::vector<std::string> w = words(f.code);
                if (w.size() > 1 && lower(w[0]) == "hyperlink") {
                    std::string target, anchor;
                    for (std::size_t i = 1; i < w.size(); ++i) { if (w[i] == "\\l" && i + 1 < w.size()) anchor = w[++i]; else if ((w[i] == "\\o" || w[i] == "\\t") && i + 1 < w.size()) ++i; else if (!w[i].starts_with("\\")) target = w[i]; }
                    f.link = linkTo(target, anchor);
                }
            } else if (t == "end") closeField(l);
            continue;
        }
        if (n == "instrText") { if (!l.s.fields.empty() && !l.s.fields.back().result && l.s.fields.back().code.size() < 100000) l.s.fields.back().code += x.text(); continue; }
        if (n == "rPr" || n == "lastRenderedPageBreak" || n == "annotationRef" || n == "footnoteRef" || n == "endnoteRef" || n == "separator" || n == "continuationSeparator" || n == "delInstrText") continue;
        if (n == "delText") continue;
        if (n == "commentReference") { dropped("comment"); continue; }
        if (hidden) { if (n == "t" && !x.text().empty()) dropped("hiddenText"); continue; }
        if (n == "t") { std::u16string t = toUtf16(x.text()); for (char16_t& c : t) if (c == '\n' || c == '\r') c = ' '; say(t); }
        else if (n == "tab" || n == "ptab") say(u"\t");
        else if (n == "br") { std::string_view t = x.at("type"); say(t == "page" ? std::u16string(1, kPageBreak) : t == "column" ? std::u16string(1, kColumnBreak) : u"\n"); }
        else if (n == "cr") say(u"\n");
        else if (n == "noBreakHyphen") say(u"\u2011");
        else if (n == "softHyphen") say(u"\u00AD");
        else if (n == "sym") say(utf16(symbolOf(x.at("font"), char32_t(std::strtoul(str(x.at("char")).c_str(), nullptr, 16) & 0xFFFF))));
        else if (n == "pgNum") { Object o; o.kind = K::pageNumber; put(l.s, std::move(o), shown, l.link); }
        else if (n == "footnoteReference" || n == "endnoteReference") {
            Part* p = n == "footnoteReference" ? footnotes : endnotes;
            std::string id = str(x.at("id"));
            El note;
            if (p && l.c.where == Where::body && notesUsed.insert(str(n) + id).second) for (El y : p->tree.root()) if (y.at("id") == id) note = y;
            if (!note) { dropped("footnote"); continue; }
            if (n == "endnoteReference") lost("endnote");
            Context c{p, Where::note, 0, 0, nullptr, false};
            Story s;
            blocks(note, c, s);
            for (Item& i : s.items) {             // the mark has its own space before the text
                if (i.table) break;
                Paragraph& q = i.p;
                if (!q.text.empty() && (q.text[0] == ' ' || q.text[0] == '\t')) { Paragraph rest = slice(q, 1, q.length()); rest.id = q.id; q = std::move(rest); }
                break;
            }
            Object o;
            o.kind = K::footnote;
            o.note = std::make_shared<const Blocks>(settled(s));
            Props q = *shown;
            if (q.get(prop::script) == 1) q.unset(prop::script);
            put(l.s, std::move(o), share(std::move(q)), l.link);
        } else if (n == "drawing") drawing(x, shown, l);
        else if (n == "pict") vector(x, shown, l);
        else if (n == "object") { dropped("embeddedObject"); vector(x, shown, l); }
        else if (n == "ruby") ruby(x, shown, l);
        else if (n == "AlternateContent") {
            for (El y : alternative(x)) { if (y.is("drawing")) drawing(y, shown, l); else if (y.is("pict")) vector(y, shown, l); else if (y.is("t")) say(toUtf16(y.text())); else if (y.is("sym")) say(utf16(symbolOf(y.at("font"), char32_t(std::strtoul(str(y.at("char")).c_str(), nullptr, 16) & 0xFFFF)))); }
        } else if (n == "contentPart") dropped("ink");
    }
}
void Reader::control(El e, Line& l) {             // an inline content control
    std::string tag = str(e.child("sdtPr").child("tag").val());
    El content = e.child("sdtContent");
    auto i = definitions->find(tag);
    if (!tag.starts_with("wr:") || i == definitions->end()) {
        if (tag.starts_with("wr:")) dropped("orphanedReference"); else if (!e.child("sdtPr").child("docPartObj")) lost("contentControl");
        inlines(content, l);
        return;
    }
    Definition& x = i->second;
    x.used = true;
    if (x.link) { auto before = l.link; l.link = x.link; inlines(content, l); l.link = before; return; }
    std::int32_t at = l.s.now.p.length();
    std::size_t items = l.s.items.size();
    PropsPtr first = look(content.child("r").child("rPr"), l);
    inlines(content, l);
    if (items != l.s.items.size()) return;
    auto plain_ = [](std::string s) { std::erase(s, '\r'); std::erase(s, '\n'); return s; };
    std::string shown = toUtf8(l.s.now.p.text.substr(std::size_t(at)));
    if (plain_(shown) != plain_(x.shown)) { dropped("changedReference"); return; }           // DOC-3: what is visible counts
    cut(l.s.now.p, at);
    Object o = x.object;
    o.id.clear();
    put(l.s, std::move(o), first, l.link);
}
void Reader::inlines(El parent, Line& l) {
    for (El e : parent) {
        std::string_view n = e.name();
        if (e.space() == math) {                  // a formula: its characters in a row
            if (n != "oMath" && n != "oMathPara") continue;
            std::string t;
            std::function<void(El)> walk = [&](El x) { for (El y : x) { if (y.space() == math && y.name() == "t") t += y.text(); else walk(y); } };
            walk(e);
            lost("equation");
            put(l.s, toUtf16(t), look({}, l), l.link);
            continue;
        }
        if (e.space()) continue;
        if (n == "r") run(e, l);
        else if (n == "hyperlink") {
            std::string target;
            if (const Rel* x = rel(*l.c.part, e.at("id", relation))) target = x->target;
            auto link = linkTo(target, str(e.at("anchor"))), before = l.link;
            if (link) l.link = link;
            inlines(e, l);
            l.link = before;
        } else if (n == "ins" || n == "moveTo") { dropped("revision"); inlines(e, l); }
        else if (n == "del" || n == "moveFrom") dropped("revision");
        else if (n == "smartTag" || n == "customXml" || n == "bdo" || n == "dir") inlines(e, l);
        else if (n == "sdt") control(e, l);
        else if (n == "fldSimple") {
            Field f;
            f.code = str(e.at("instr")); f.result = true; f.items = l.s.items.size(); f.at = l.s.now.p.length(); f.look = look(e.child("r").child("rPr"), l);
            if (std::vector<std::string> w = words(f.code); w.size() > 1 && lower(w[0]) == "hyperlink") f.link = w[1] == "\\l" && w.size() > 2 ? linkTo("", w[2]) : linkTo(w[1], "");
            if (l.s.fields.size() >= 100) throw Bad{Err::limit, "nested fields"};
            l.s.fields.push_back(std::move(f));
            inlines(e, l);
            closeField(l);
        } else if (n == "bookmarkStart" || n == "bookmarkEnd") bookmark(e, &l);
        else if (n == "AlternateContent") inlines(alternative(e), l);
        else if (n == "subDoc") dropped("subdocument");
    }
}
void Reader::bookmark(El e, Line* l) {
    std::string id = str(e.at("id"));
    if (e.is("bookmarkStart")) {
        std::string name = str(e.at("name"));
        if (name.empty() || name == "_GoBack" || bookmarks.size() > 100000 || !bookmarks.insert(name).second) return;
        if (!l) { pendingBookmarks.push_back({id, name}); return; }
        std::int32_t at = l->s.now.p.length();
        l->s.now.p.bookmarks.push_back({id, name, at, -1});                              // open until its end, or the paragraph's
        return;
    }
    if (l) for (Bookmark& b : l->s.now.p.bookmarks) if (b.id == id && b.last < 0) b.last = l->s.now.p.length();
}

// ---- pictures ---------------------------------------------------------------------------------------------------------------

void Reader::picture(El blip, El shape, El host, double width, double height, const PropsPtr& look, Line& l) {
    const bool drawn = bool(blip);
    std::string hash;
    if (drawn) {
        if (El v = blip.find("svgBlip")) hash = asset(*l.c.part, v.at("embed", relation));
        if (hash.empty()) hash = asset(*l.c.part, blip.at(blip.has("embed", relation) ? "embed" : "link", relation));
    } else hash = asset(*l.c.part, shape.at("id", relation));
    if (hash.empty()) { dropped("picture"); return; }
    if (width <= 0 || height <= 0) if (auto a = d.assets.find(hash); a != d.assets.end()) { width = a->second->width; height = a->second->height; }
    Object o;
    o.kind = K::picture;
    o.asset = hash; o.width = std::clamp(width, 0.0, 1e5); o.height = std::clamp(height, 0.0, 1e5);
    if (drawn) {
        El doc = host.child("docPr"), fill;
        o.alt = str(doc.has("descr") ? doc.at("descr") : doc.at("title"));
        std::string_view keep = host.child("cNvGraphicFramePr").child("graphicFrameLocks").at("noChangeAspect");
        o.lockAspect = keep == "1" || keep == "true";
        for (El x : shape) if (x.is("blipFill")) fill = x;
        if (El c = fill.child("srcRect")) { auto part = [&](const char* n) { return std::clamp(number(c.at(n)) / 100000, -10.0, 1.0); }; o.crop = {part("t"), part("r"), part("b"), part("l")}; }
        o.rotation = std::fmod(number(shape.child("spPr").child("xfrm").at("rot")) / 60000, 360);
        if (El x = shape.child("spPr").child("xfrm"); x.at("flipH") == "1" || x.at("flipV") == "1") lost("mirroredPicture");
        if (El x = blip; x.child("grayscl") || x.child("duotone") || x.child("lum") || x.child("alphaModFix")) lost("pictureEffect");
    }
    put(l.s, std::move(o), look, l.link);
}
void Reader::drawing(El e, const PropsPtr& look, Line& l) {
    for (El host : e) {
        const bool anchored = host.is("anchor");
        if (!anchored && !host.is("inline")) continue;
        El data = host.child("graphic").child("graphicData");
        std::string_view uri = data.at("uri");
        double width = number(host.child("extent").at("cx")) / kEmu, height = number(host.child("extent").at("cy")) / kEmu;
        if (std::string_view h = host.child("docPr").at("hidden"); h == "1" || h == "true") { dropped("hiddenPicture"); continue; }
        El pic = data.child("pic");
        if (!pic) {
            bool any = false;
            std::function<void(El)> walk = [&](El x) {
                for (El y : x) {
                    if (y.is("txbxContent")) { l.boxes.push_back(y); lost("textBox"); any = true; }
                    else if (y.is("pic")) { El size = y.child("spPr").child("xfrm").child("ext"); picture(y.child("blipFill").child("blip"), y, host, number(size.at("cx")) / kEmu, number(size.at("cy")) / kEmu, look, l); lost("pictureGroup"); any = true; }
                    else if (y.is("AlternateContent")) walk(alternative(y)); else walk(y);
                }
            };
            walk(data);
            if (!any) dropped(uri.ends_with("/chart") || uri.ends_with("/chartex") ? "chart" : uri.ends_with("/diagram") ? "smartArt" : "shape");
            continue;
        }
        El blip = pic.child("blipFill").child("blip");
        if (!anchored || l.c.where == Where::note || std::any_of(l.s.fields.begin(), l.s.fields.end(), [](const Field& f) { return !f.result; })) { if (anchored) lost("floatingPicture"); picture(blip, pic, host, width, height, look, l); continue; }
        Paragraph before;                         // made as one in the text, then taken out
        std::swap(before, l.s.now.p);
        picture(blip, pic, host, width, height, look, l);
        std::swap(before, l.s.now.p);
        if (before.objects.empty()) continue;
        const Object& o = *before.objects[0];
        Anchor a;
        PagePicture& p = a.picture;
        p.id = newId('g'); p.asset = o.asset; p.alt = o.alt; p.width = o.width; p.height = o.height; p.rotation = o.rotation; p.crop = o.crop; p.lockAspect = o.lockAspect;
        std::string_view behind = host.at("behindDoc");
        p.behind = behind == "1" || behind == "true";
        p.wrap = host.child("wrapSquare") ? 1 : host.child("wrapTight") || host.child("wrapThrough") ? 2 : host.child("wrapTopAndBottom") ? 3 : 0;
        El h = host.child("positionH"), v = host.child("positionV");
        std::string_view simple = host.at("simplePos");
        if (simple == "1" || simple == "true") { a.fromH = a.fromV = "page"; p.x = number(host.child("simplePos").at("x")) / kEmu; p.y = number(host.child("simplePos").at("y")) / kEmu; }
        else {
            a.fromH = str(h.at("relativeFrom")); a.fromV = str(v.at("relativeFrom"));
            a.alignH = trim(h.child("align").text()); a.alignV = trim(v.child("align").text());
            p.x = number(trim(h.child("posOffset").text())) / kEmu; p.y = number(trim(v.child("posOffset").text())) / kEmu;
        }
        p.x = std::clamp(p.x, -1e5, 1e5); p.y = std::clamp(p.y, -1e5, 1e5);
        a.name = str(host.child("docPr").at("name"));
        a.paragraph = l.s.now.p.id; a.key = l.s.now.key; a.at = l.s.now.p.length(); a.frame = l.c.frame; a.section = int(d.sections.size());
        (l.c.where == Where::header ? headerAnchors : anchors).push_back(std::move(a));
    }
}
void Reader::vector(El e, const PropsPtr& look, Line& l) {    // VML: pictures and text boxes
    bool any = false;
    std::function<void(El, std::string)> walk = [&](El x, std::string style) {
        for (El y : x) {
            std::string css = y.has("style") && !y.is("textbox") ? str(y.at("style")) : style;
            if (y.is("txbxContent")) { l.boxes.push_back(y); lost("textBox"); any = true; }
            else if (y.is("imagedata")) {
                auto length = [&](std::string name) {
                    std::string c = ";" + lower(css);
                    std::erase(c, ' ');
                    std::size_t k = c.find(";" + name + ":");
                    if (k == c.npos) return 0.0;
                    std::string v = c.substr(k + name.size() + 2, c.find(';', k + 1) - k - name.size() - 2);
                    double f = v.ends_with("in") ? 72 : v.ends_with("cm") ? 72 / 2.54 : v.ends_with("mm") ? 7.2 / 2.54 : v.ends_with("px") ? 0.75 : 1;
                    return std::clamp(number(v.substr(0, v.find_first_not_of("0123456789.-"))) * f, -1e5, 1e5);
                };
                picture({}, y, y, length("width"), length("height"), look, l);
                if (css.find("absolute") != css.npos) lost("floatingPicture");
                any = true;
            } else if (y.is("AlternateContent")) walk(alternative(y), css); else walk(y, css);
        }
    };
    walk(e, "");
    if (any || e.is("object")) return;
    El rect = e.child("rect");
    dropped(rect && (rect.at("hr") == "t" || rect.at("hr") == "true") ? "horizontalRule" : "shape");
}

// ---- blocks --------------------------------------------------------------------------------------------------------------------

void Reader::paragraph(El e, Context& c, Story& s) {
    if (++paragraphs % 64 == 0) check();
    El pPr = e.child("pPr");
    const Sheet* sheet = usual;
    if (El x = pPr.child("pStyle")) if (auto i = sheets.find(x.val()); i != sheets.end() && i->second.type == "paragraph") sheet = &i->second;
    const bool joined = s.open;
    s.open = false;
    if (!joined) {
        s.now = Item{};
        std::string key = str(e.at("paraId", word14));
        if (key.size() == 8 && ids.insert(key).second) { s.now.key = key; s.now.p.id = "p" + key; } else s.now.p.id = newId('p');
    }
    Paragraph& p = s.now.p;

    Props look_ = styleLook(d.settings.defaults, c.table, sheet ? &sheet->props : nullptr, nullptr);
    std::string number_ = sheet ? sheet->number : "", level_ = sheet ? sheet->level : "";
    paragraph(pPr, look_, &number_, &level_, true);
    std::string list;
    bool restart = false;
    int at = std::clamp(whole(level_), 0, 8);
    if (!number_.empty() && number_ != "0") {
        if (level_.empty() && sheet) if (auto n = nums.find(number_); n != nums.end()) if (auto a = abstracts.find(n->second.abstract); a != abstracts.end())
            for (std::size_t k = 0; k < a->second.levels.size(); ++k) if (auto i = sheets.find(a->second.levels[k].sheet); i != sheets.end() && &i->second == sheet) at = int(k);
        list = listFor(number_, at, restart);
    }
    if (const List* l = list.empty() ? nullptr : d.list(list)) {
        const ListLevel& v = l->levels[std::min<std::size_t>(std::size_t(at), l->levels.size() - 1)];
        if (look_.get(prop::rtl) != 0) { if (!look_.has(prop::left)) look_.set(prop::left, v.indent + v.hanging); if (!look_.has(prop::indent)) look_.set(prop::indent, -v.hanging); }
        else {
            if (look_.has(prop::left) && std::fabs(look_.get(prop::left) - v.indent - v.hanging) < 0.051) look_.unset(prop::left);
            if (look_.has(prop::indent) && std::fabs(look_.get(prop::indent) + v.hanging) < 0.051) look_.unset(prop::indent);
        }
        look_.set(prop::listId, list).set(prop::listLevel, at + 1);
        if (restart) look_.set(prop::listRestart, 1);
    }
    look_ = turned(std::move(look_));
    Props own = reduced(look_, true, !list.empty());
    if (pPr.child("pStyle") && sheet && sheet->id != "WrNormal") { own.set(prop::style, sheet->id); usedSheets.insert(sheet->id); }
    p.props = share(std::move(own));
    s.now.sheet = sheet ? sheet->id : "";
    if (El x = pPr.child("contextualSpacing")) s.now.contextual = on(x);
    else if (int depth = 0; sheet) for (const Sheet* q = sheet; q;) { if (El y = q->e.child("pPr").child("contextualSpacing")) { s.now.contextual = on(y); break; } auto i = sheets.find(q->e.child("basedOn").val()); q = i == sheets.end() || ++depth > 100 ? nullptr : &i->second; }
    El box = pPr.child("pBdr");
    if (!box && sheet) box = sheet->e.child("pPr").child("pBdr");
    s.now.border.clear();
    s.now.between = false;
    if (box) {
        s.now.between = bool(box.child("between")) && box.child("between").val() != "nil" && box.child("between").val() != "none";
        for (int id : {prop::borderTop, prop::borderBottom, prop::borderLeft, prop::borderRight, prop::borderStyle, prop::borderColor, prop::borderSpace, prop::left, prop::right}) s.now.border += text(p.props->get(id)) + ' ';
    }

    for (auto& [id, name] : pendingBookmarks) p.bookmarks.push_back({id, name, p.length(), -1});
    pendingBookmarks.clear();
    std::vector<El> boxes;
    Line l{c, s, sheet, nullptr, boxes};
    inlines(e, l);
    El mark = pPr.child("rPr");
    if (mark.child("ins") || mark.child("del") || mark.child("moveFrom") || mark.child("moveTo")) dropped("revision");
    if (p.text.empty() && p.runs.empty()) p.runs.push_back({0, look(mark, l), nullptr, nullptr});
    if (mark.child("del") || mark.child("moveFrom")) { s.open = true; return; }
    El sect = pPr.child("sectPr");
    std::string key = s.now.key;
    s.items.push_back(std::move(s.now));
    s.now = Item{};
    for (El b : boxes) { std::vector<Field> fields; std::swap(fields, s.fields); Context in = c; in.sections = false; blocks(b, in, s); std::swap(fields, s.fields); }
    if (sect && c.sections) section(sect, key);
}
void Reader::blocks(El parent, Context& c, Story& s) {
    for (El e : parent) {
        if (e.space() == math) { if (e.name() == "oMathPara") lost("equation"); continue; }
        if (e.space()) continue;
        std::string_view n = e.name();
        if (n == "p") paragraph(e, c, s);
        else if (n == "tbl") table(e, c, s);
        else if (n == "sdt") {
            El p = e.child("sdtPr");
            if (!p.child("docPartObj")) lost("contentControl");
            blocks(e.child("sdtContent"), c, s);
        } else if (n == "ins" || n == "moveTo") { dropped("revision"); blocks(e, c, s); }
        else if (n == "del" || n == "moveFrom") dropped("revision");
        else if (n == "customXml" || n == "smartTag") blocks(e, c, s);
        else if (n == "AlternateContent") blocks(alternative(e), c, s);
        else if (n == "bookmarkStart" || n == "bookmarkEnd") bookmark(e, nullptr);
        else if (n == "altChunk") dropped("altChunk");
    }
    if (s.open && parent.name() != "sdtContent" && parent.name() != "ins") { s.open = false; s.items.push_back(std::move(s.now)); s.now = Item{}; }
}
void Reader::border(Side& s, El e) {
    if (!e) return;
    std::string_view v = e.val();
    s.set = true;
    if (v.empty() || v == "nil" || v == "none") { s.width = 0; s.color = 0; return; }
    s.width = std::clamp(number(e.at("sz"), 4) / 8, 0.25, 12.0);
    s.color = std::max(0, color(e, "color"));
}
// What the table style says for a cell. mask: which parts of the table it is in, and which edges it has.
CellLook Reader::cellLook(const std::vector<const Sheet*>& chain, El tblPr, unsigned mask) {
    enum { top = 1, bottom = 2, left = 4, right = 8 };
    CellLook k;
    auto sides = [&](El b, bool rows, bool columns) {         // rows, columns: the area is a whole table, a row, a column or one cell
        if (!b) return;
        auto side = [&](const char* n, const char* other) { El x = b.child(n); return x ? x : b.child(other); };
        El h = b.child("insideH"), v = b.child("insideV");
        border(k.sides[0], !columns || mask & top ? side("top", "top") : h);
        border(k.sides[2], !columns || mask & bottom ? side("bottom", "bottom") : h);
        border(k.sides[1], !rows || mask & left ? side("left", "start") : v);
        border(k.sides[3], !rows || mask & right ? side("right", "end") : v);
    };
    auto margin = [&](El m) {
        static const std::tuple<const char*, const char*, std::size_t> list[] = {{"top", "top", 0}, {"right", "end", 1}, {"bottom", "bottom", 2}, {"left", "start", 3}};
        for (auto& [a, b, i] : list) if (El x = m.child(a) ? m.child(a) : m.child(b)) k.margins[i] = x.at("type") == "nil" ? 0 : std::clamp(twips(x.at("w")), 0.0, 1000.0);
    };
    auto apply = [&](El e, bool rows, bool columns, bool whole_) {
        if (!e) return;
        if (!whole_) { std::string none; paragraph(e.child("pPr"), k.props, &none, &none); characters(e.child("rPr"), k.props); }
        sides(e.child("tblPr").child("tblBorders"), rows, columns);
        margin(e.child("tblPr").child("tblCellMar"));
        El cell = e.child("tcPr");
        sides(cell.child("tcBorders"), rows, columns);
        if (El x = cell.child("shd")) k.shade = shade(x);
    };
    if (!chain.empty()) k.props = chain.back()->props;
    for (const Sheet* s : chain) apply(s->e, true, true, true);
    static const struct { const char* name; bool rows, columns; } areas[] = {{"band1Vert", false, true}, {"band2Vert", false, true}, {"band1Horz", true, false}, {"band2Horz", true, false}, {"firstCol", false, true}, {"lastCol", false, true}, {"firstRow", true, false}, {"lastRow", true, false}, {"nwCell", false, false}, {"neCell", false, false}, {"swCell", false, false}, {"seCell", false, false}};
    for (unsigned a = 0; a < 12; ++a) if (mask & 16u << a) for (const Sheet* s : chain) for (El x : s->e) if (x.is("tblStylePr") && x.at("type") == areas[a].name) apply(x, areas[a].rows, areas[a].columns, false);
    sides(tblPr.child("tblBorders"), true, true);
    margin(tblPr.child("tblCellMar"));
    if (El x = tblPr.child("shd")) if (k.shade < 0) k.shade = shade(x);
    return k;
}
void Reader::table(El e, Context& c, Story& s) {
    check();
    if (c.depth >= Limits::nesting / 4) throw Bad{Err::limit, "nesting"};
    El tblPr = e.child("tblPr");
    auto collect = [](El host, const char* name, auto& self, std::vector<El>& to) -> void { for (El x : host) { if (x.is(name)) to.push_back(x); else if (x.is("sdt")) self(x.child("sdtContent"), name, self, to); else if (x.is("customXml") || x.is("ins") || x.is("moveTo")) self(x, name, self, to); } };
    std::vector<El> rows;
    collect(e, "tr", collect, rows);
    std::erase_if(rows, [&](El x) { El p = x.child("trPr"); if (p.child("ins")) dropped("revision"); if (!p.child("del")) return false; dropped("revision"); return true; });
    if (rows.empty()) return;
    if (rows.size() > std::size_t(Limits::rows)) throw Bad{Err::limit, "table rows"};
    Table t;
    t.id = newId('t');
    for (El g : e.child("tblGrid")) if (g.is("gridCol")) t.columns.push_back(std::clamp(twips(g.at("w")), 0.0, 1e4));
    // How many columns the rows really take.
    struct Place { El e; std::size_t x, span; };
    std::vector<std::vector<Place>> grid(rows.size());
    std::size_t count = 1;
    for (std::size_t y = 0; y < rows.size(); ++y) {
        std::vector<El> list;
        collect(rows[y], "tc", collect, list);
        std::size_t x = std::size_t(std::clamp(whole(rows[y].child("trPr").child("gridBefore").val()), 0, Limits::columns + 1));
        for (El k : list) {
            El p = k.child("tcPr");
            std::size_t span = std::size_t(std::clamp(whole(p.child("gridSpan").val(), 1), 1, Limits::columns + 1));
            if (El h = p.child("hMerge"); h && h.val() != "restart" && !grid[y].empty()) { grid[y].back().span += span; x += span; continue; }
            grid[y].push_back({k, x, span});
            x += span;
            if (x > std::size_t(Limits::columns)) throw Bad{Err::limit, "table columns"};
        }
        count = std::max(count, x);
    }
    if (count * rows.size() > 20000000) throw Bad{Err::limit, "table cells"};
    if (t.columns.size() > count) t.columns.resize(std::max(count, std::min<std::size_t>(t.columns.size(), 1)));
    std::size_t known = t.columns.size();
    t.columns.resize(count, 0);
    for (auto& row : grid) for (auto& k : row) if (k.span == 1 && t.columns[k.x] <= 0) if (El w = k.e.child("tcPr").child("tcW"); w && w.at("type") != "pct" && w.at("type") != "auto") t.columns[k.x] = std::clamp(twips(w.at("w")), 0.0, 1e4);
    double missing = known ? 72 : std::max(36.0, 450.0 / double(count));
    for (double& w : t.columns) if (w < 1) w = missing;

    std::vector<const Sheet*> chain;
    if (auto i = sheets.find(tblPr.child("tblStyle").val()); i != sheets.end() && i->second.type == "table") chain = i->second.chain;
    else for (auto& [id, x] : sheets) if (x.type == "table" && x.e.at("default") == "1") chain = x.chain;
    El shown = tblPr.child("tblLook");
    unsigned bits = unsigned(std::strtoul(str(shown.val()).c_str(), nullptr, 16));
    auto look_ = [&](const char* n, unsigned bit) { return shown.has(n) ? shown.at(n) == "1" || shown.at(n) == "true" || shown.at(n) == "on" : (bits & bit) != 0; };
    const bool firstRow = look_("firstRow", 0x20), lastRow = look_("lastRow", 0x40), firstColumn = look_("firstColumn", 0x80), lastColumn = look_("lastColumn", 0x100), noRows = look_("noHBand", 0x200), noColumns = look_("noVBand", 0x400);
    std::map<unsigned, CellLook> looks;
    std::string_view jc = tblPr.child("jc").val();
    t.align = jc == "center" ? 1 : jc == "right" || jc == "end" ? 2 : 0;
    t.title = str(tblPr.child("tblCaption").val());
    t.description = str(tblPr.child("tblDescription").val());
    if (tblPr.child("tblpPr")) lost("floatingTable");
    if (on(tblPr.child("bidiVisual"))) lost("rightToLeftTable");
    if (tblPr.child("tblCellSpacing")) lost("cellSpacing");
    t.splitRows = false;
    bool heads = true, uneven = false;
    std::string key;
    std::vector<std::size_t> above(count, SIZE_MAX), aboveSpan(count, 0);               // the row of the cell that goes on downwards
    for (std::size_t y = 0; y < rows.size(); ++y) {
        El trPr = rows[y].child("trPr");
        Row row;
        row.id = newId('r');
        if (El h = trPr.child("trHeight")) { row.height = std::clamp(twips(h.val()), 0.0, 1e4); std::string_view rule = h.at("hRule"); row.rule = rule == "exact" ? 2 : rule == "auto" ? 0 : 1; if (row.height <= 0) row.rule = 0; }
        if (heads && on(trPr.child("tblHeader"))) ++t.headerRows; else heads = false;
        if (!on(trPr.child("cantSplit"))) t.splitRows = true;
        row.cells.resize(count);
        for (Cell& k : row.cells) { k.border = 0; k.margins = {0, 5.4, 0, 5.4}; }
        std::vector<std::size_t> next(count, SIZE_MAX), nextSpan(count, 0);
        for (Place& k : grid[y]) {
            El p = k.e.child("tcPr"), merge = p.child("vMerge");
            const bool goesOn = merge && merge.val() != "restart";
            if (goesOn && above[k.x] != SIZE_MAX && aboveSpan[k.x] == k.span) {
                Cell& head = t.rows[above[k.x]].cells[k.x];
                ++head.rowSpan;
                next[k.x] = above[k.x]; nextSpan[k.x] = k.span;
                if (El in = k.e.find("t")) if (!in.text().empty()) dropped("mergedCellText");
                continue;
            }
            unsigned mask = (y == 0) | (y + 1 == rows.size()) << 1 | (k.x == 0) << 2 | (k.x + k.span >= count) << 3;
            const bool r0 = firstRow && y == 0, r1 = lastRow && y + 1 == rows.size() && y, c0 = firstColumn && k.x == 0, c1 = lastColumn && k.x + k.span >= count && k.x;
            if (!chain.empty()) {
                if (!noColumns && !c0 && !c1) mask |= 16u << ((k.x - firstColumn) % 2);
                if (!noRows && !r0 && !r1) mask |= 64u << ((y - firstRow) % 2);
                mask |= unsigned(c0) * 256u | unsigned(c1) * 512u | unsigned(r0) * 1024u | unsigned(r1) * 2048u | unsigned(r0 && c0) * 4096u | unsigned(r0 && c1) * 8192u | unsigned(r1 && c0) * 16384u | unsigned(r1 && c1) * 32768u;
            }
            auto [i, isNew] = looks.try_emplace(mask);
            if (isNew) i->second = cellLook(chain, tblPr, mask);
            const CellLook& base = i->second;
            Cell& cell = row.cells[k.x];
            cell.id = newId('c');
            cell.colSpan = std::int32_t(k.span);
            std::array<Side, 6> sides = base.sides;
            if (El b = p.child("tcBorders")) { border(sides[0], b.child("top")); border(sides[1], b.child("left") ? b.child("left") : b.child("start")); border(sides[2], b.child("bottom")); border(sides[3], b.child("right") ? b.child("right") : b.child("end")); }
            Side best;                            // one line around the cell: the one that most sides have
            int votes = 0;
            for (int a = 0; a < 4; ++a) { int n = 0; for (int b = 0; b < 4; ++b) n += sides[std::size_t(a)].width == sides[std::size_t(b)].width && sides[std::size_t(a)].color == sides[std::size_t(b)].color; if (n > votes || (n == votes && sides[std::size_t(a)].width > best.width)) { votes = n; best = sides[std::size_t(a)]; } }
            uneven |= votes < 4;
            cell.border = best.width; cell.borderColor = best.color;
            cell.shading = base.shade;
            if (El x = p.child("shd")) cell.shading = shade(x);
            cell.margins = base.margins;
            if (El m = p.child("tcMar")) { static const std::tuple<const char*, const char*, std::size_t> list[] = {{"top", "top", 0}, {"right", "end", 1}, {"bottom", "bottom", 2}, {"left", "start", 3}}; for (auto& [a, b, n] : list) if (El x = m.child(a) ? m.child(a) : m.child(b)) cell.margins[n] = std::clamp(twips(x.at("w")), 0.0, 1000.0); }
            std::string_view v = p.child("vAlign").val();
            cell.vertical = v == "center" ? 1 : v == "bottom" ? 2 : 0;
            if (El x = p.child("textDirection"); x && x.val() != "lrTb") lost("cellTextDirection");
            Context in = c;
            ++in.depth;
            in.sections = false;
            in.table = &base.props;
            Story inside;
            blocks(k.e, in, inside);
            if (key.empty() && y == 0 && k.x == 0) if (El first = k.e.find("p")) if (first.has("paraId", word14)) key = str(first.at("paraId", word14)) + '/' + std::to_string(c.depth);
            cell.content = settled(inside);
            if (merge) { next[k.x] = y; nextSpan[k.x] = k.span; }
        }
        above = std::move(next); aboveSpan = std::move(nextSpan);
        t.rows.push_back(std::move(row));
    }
    if (uneven) lost("cellBorders");
    if (El x = tblPr.child("tblInd"); x && x.at("type") != "pct") t.indent = twips(x.at("w"));
    else if (!chain.empty()) for (const Sheet* q : chain) if (El y = q->e.child("tblPr").child("tblInd")) t.indent = twips(y.at("w"));
    if (oldIndents && !t.align) t.indent -= looks.empty() ? 0 : looks.begin()->second.margins[3];       // older files measure from the text
    tidy(t);
    if (!key.empty()) exact->table(key, t);
    Item item;
    item.table = std::make_shared<const Table>(std::move(t));
    s.items.push_back(std::move(item));
}
Blocks Reader::settled(Story& s) {                // what neighbours do to each other, then the exact values
    if (!s.fields.empty()) for (Field& f : s.fields) r.add(Report::unresolvedFields, words(f.code).empty() ? "field" : words(f.code)[0]);
    s.fields.clear();
    if (s.items.empty() || s.items.back().table) { Item last; last.p.id = newId('p'); last.p.runs.push_back({}); s.items.push_back(std::move(last)); }
    for (std::size_t i = 0; i + 1 < s.items.size(); ++i) {
        Item &a = s.items[i], &b = s.items[i + 1];
        if (a.table || b.table) continue;
        auto change = [](Item& x, std::initializer_list<int> ids) { Props q = *x.p.props; for (int id : ids) q.set(id, 0); x.p.props = share(std::move(q)); };
        if (a.sheet == b.sheet) { if (a.contextual) change(a, {prop::spaceAfter}); if (b.contextual) change(b, {prop::spaceBefore}); }
        if (!a.border.empty() && a.border == b.border && !a.between) { change(a, {prop::borderBottom}); change(b, {prop::borderTop}); }     // one frame around both
    }
    Blocks out;
    for (Item& i : s.items) {
        if (i.table) { out.items.push_back(std::move(i.table)); continue; }
        Paragraph& p = i.p;
        for (Bookmark& b : p.bookmarks) { if (b.last < b.first) { if (b.last < 0 && b.first < p.length()) lost("bookmark"); b.last = p.length(); } b.id = newId('b'); }
        normalize(p);
        if (!i.key.empty()) exact->paragraph(i.key, p, names);
        if (std::string l = p.props->text(prop::listId); !l.empty()) lists.insert(l);
        out.items.push_back(std::make_shared<const Paragraph>(std::move(p)));
    }
    return out;
}
Blocks Reader::story(const std::string& name, int frame) {
    if (auto i = headers.find(name); i != headers.end()) {
        Blocks b = i->second;
        copied += Flat(b).length() + 100;
        if (copied > 50000000) throw Bad{Err::limit, "headers"};
        renewIds(b);
        return b;
    }
    Blocks& b = headers[name];
    Part* p = open(name);
    if (!p) return b = emptyBlocks();
    Context c{p, Where::header, frame, 0, nullptr, false};
    Story s;
    blocks(p->tree.root(), c, s);
    return b = settled(s);
}
void Reader::section(El e, const std::string& key) {
    if (d.sections.size() >= 10000) throw Bad{Err::limit, "sections"};
    auto s = std::make_shared<Section>();
    s->id = newId('s');
    PageSetup& p = s->page;
    auto length = [&](El x, const char* n, double other) { return std::clamp(std::fabs(twips(x.at(n), other)), 0.0, 14400.0); };
    El size = e.child("pgSz"), m = e.child("pgMar");
    p.width = std::max(20.0, length(size, "w", 612)); p.height = std::max(20.0, length(size, "h", 792));
    p.top = length(m, "top", 72); p.bottom = length(m, "bottom", 72); p.left = length(m, "left", 72); p.right = length(m, "right", 72);
    p.headerTop = length(m, "header", 36); p.footerBottom = length(m, "footer", 36); p.binding = length(m, "gutter", 0);
    p.headerBottom = p.headerTop + 12; p.footerTop = p.footerBottom + 12;                                          // they grow with their text, as in Word
    p.facing = mirror; p.differentSides = evenAndOdd; p.differentFirst = on(e.child("titlePg"));
    p.firstTop = p.top; p.firstBottom = p.bottom; p.firstHeaderTop = p.headerTop; p.firstHeaderBottom = p.headerBottom; p.firstFooterTop = p.footerTop; p.firstFooterBottom = p.footerBottom;
    if (El c = e.child("cols")) {
        int n = 0;
        double space = twips(c.at("space"), 36);
        for (El x : c) if (x.is("col")) { if (!n) space = twips(x.at("space"), space); ++n; }
        std::string_view equal = c.at("equalWidth");
        if (n > 1 && (equal == "0" || equal == "false" || equal == "off")) lost("columnWidths"); else n = whole(c.at("num"), 1);
        s->columns = std::clamp(n, 1, 100);
        s->columnSpace = std::clamp(space, 0.0, 5000.0);
        std::string_view line = c.at("sep");
        s->separator = line == "1" || line == "true" || line == "on";
    }
    std::string_view type = e.child("type").val(), way = e.child("textDirection").val();
    s->start = type == "continuous" || type == "nextColumn" ? 1 : type == "evenPage" ? 2 : type == "oddPage" ? 3 : 0;
    s->writing = way == "tbRl" || way == "tbRlV" ? Writing::verticalRl : way == "tbLrV" ? Writing::verticalLr : Writing::horizontal;
    if (way == "btLr") lost("textDirection");
    if (El n = e.child("pgNumType")) {
        if (n.has("start")) s->firstNumber = std::clamp(whole(n.at("start")), 0, 1000000);
        std::string_view f = n.at("fmt");
        bool known = f.empty() || f == "decimalFullWidth";
        for (int k = 0; k < 6; ++k) if (f == kPageNumbers[k]) { s->numberFormat = k; known = true; }
        if (f.starts_with("chineseCount") || f.starts_with("ideographDigital")) { s->numberFormat = 5; known = true; }
        if (!known) lost("numberFormat");
    }
    if (El g = e.child("docGrid")) {
        std::string_view t = g.at("type");
        if (t == "lines" || t == "linesAndChars" || t == "snapToChars") s->grid = std::clamp(twips(g.at("linePitch")), 0.0, 1000.0);
        if (t == "linesAndChars" || t == "snapToChars") lost("characterGrid");
    }
    if (e.child("pgBorders")) lost("pageBorders");
    if (e.child("lnNumType")) lost("lineNumbers");
    if (std::string_view v = e.child("vAlign").val(); !v.empty() && v != "top") lost("verticalAlignment");
    if (e.child("sectPrChange")) dropped("revision");
    for (El x : e) {                              // a kind that is missing goes on from the section before
        const bool head = x.is("headerReference");
        if (!head && !x.is("footerReference")) continue;
        std::string_view t = x.at("type");
        int frame = t == "first" ? (head ? frameFirstHeader : frameFirstFooter) : t == "even" ? (head ? frameLeftHeader : frameLeftFooter) : head ? frameRightHeader : frameRightFooter;
        const Rel* target = rel(*document, x.at("id", relation));
        inherited[std::size_t(frame)] = target && !target->external ? story(target->target, frame) : emptyBlocks();
    }
    for (std::size_t k = 1; k < frameCount; ++k) {
        s->stories[k] = inherited[k].items.empty() ? emptyBlocks() : inherited[k];
        copied += Flat(s->stories[k]).length() + 1;
    }
    if (copied > 50000000) throw Bad{Err::limit, "headers"};
    if (!d.sections.empty()) for (std::size_t k = 1; k < frameCount; ++k) renewIds(s->stories[k]);
    s->stories[0] = settled(body);
    body = Story{};
    if (d.sections.empty()) firstNumber = s->firstNumber;
    exact->section(key, *s);
    if (evenAndOdd && !s->page.differentSides) s->stories[frameLeftHeader] = s->stories[frameLeftFooter] = emptyBlocks();      // it was there for the file's sake
    d.sections.push_back(std::move(s));
}

// ---- the whole -----------------------------------------------------------------------------------------------------------------

void Reader::pages() {                            // where the floating pictures are
    // In headers: on every page, or on right or left ones.
    std::vector<std::pair<int, PagePicture>> found;           // ours are numbered: they come back in that order
    auto order = [](const std::string& name) { return name.starts_with("4D Write picture ") ? whole(name.substr(17)) : INT32_MAX; };
    struct Repeated { Anchor a; std::set<int> frames; std::set<int> sections; };
    std::vector<Repeated> all;
    for (Anchor& a : headerAnchors) {
        const PageSetup& g = d.sections[std::size_t(std::min<std::size_t>(std::size_t(a.section), d.sections.size() - 1))]->page;
        PagePicture& p = a.picture;
        auto place = [](double& at, double size, const std::string& align, double from, double to) { if (align == "center") at = (from + to - size) / 2; else if (align == "right" || align == "bottom" || align == "outside") at = to - size; else if (!align.empty()) at = from; else at += from; };
        bool page = a.fromH == "page";
        place(p.x, p.width, a.alignH, page || a.fromH == "leftMargin" ? 0 : a.fromH == "rightMargin" ? g.width - g.right : g.left, page || a.fromH == "rightMargin" ? g.width : a.fromH == "leftMargin" ? g.left : g.width - g.right);
        page = a.fromV == "page";
        place(p.y, p.height, a.alignV, page || a.fromV == "topMargin" ? 0 : a.fromV == "margin" ? g.top : a.fromV == "bottomMargin" ? g.height - g.bottom : a.frame % 2 ? g.headerTop : g.height - g.footerBottom - 12, page || a.fromV == "bottomMargin" ? g.height : a.fromV == "topMargin" ? g.top : g.height - g.bottom);
        std::string mark = a.name + markOf(p);
        auto i = std::find_if(all.begin(), all.end(), [&](const Repeated& x) { return x.a.name + markOf(x.a.picture) == mark; });
        if (i == all.end()) { if (all.size() >= 1000) { dropped("picture"); continue; } all.push_back({a, {}, {}}); i = all.end() - 1; }
        i->frames.insert(a.frame);
        i->sections.insert(a.section);
    }
    for (Repeated& x : all) {
        PagePicture& p = x.a.picture;
        bool right = x.frames.count(frameRightHeader) || x.frames.count(frameRightFooter), left = x.frames.count(frameLeftHeader) || x.frames.count(frameLeftFooter);
        p.page = !right && !left ? d.settings.firstPage : !evenAndOdd ? -10 : right && left ? -10 : right ? -11 : -12;
        if (!evenAndOdd && left && !right) { dropped("hiddenPicture"); continue; }
        if (!exact->picture(x.a.name, "", p) && d.sections.size() > 1) lost("headerPicture");                       // ours are in all sections
        found.push_back({order(x.a.name), p});
    }
    Flat flat = anchors.empty() ? Flat() : Flat(d, {});
    std::map<std::string, const Entry*> where;
    for (const Entry& e : flat.entries()) where[e.paragraph->id] = &e;
    LayoutPtr layout;
    bool tried = false;
    for (Anchor& a : anchors) {
        PagePicture p = a.picture;
        auto i = where.find(a.paragraph);
        if (i == where.end()) { dropped("picture"); continue; }
        const bool fixed = a.fromH == "page" && a.fromV == "page" && a.alignH.empty() && a.alignV.empty();
        bool known = fixed && exact->picture(a.name, a.key, p);
        if (!known && !source.asset) {
            if (!tried) { tried = true; Document plain_ = d; plain_.pictures.clear(); finish(plain_); layout = quickLayout(plain_, false, options.stop); check(); }
            if (!layout) { p.page = d.settings.firstPage; lost("picturePage"); found.push_back({order(a.name), std::move(p)}); continue; }
            Layout::Spot spot = layout ? layout->find({}, i->second->start + std::min(a.at, i->second->paragraph->length())) : Layout::Spot{}, head = layout ? layout->find({}, i->second->start) : Layout::Spot{};
            if (spot.page < 0) { dropped("picture"); continue; }
            const Page& page = layout->page(spot.page);
            const Rect box = page.text;
            p.page = page.number;
            double x0 = box.x, x1 = box.right(), y0 = box.y, y1 = box.bottom();
            const Rect here = layout->caret({}, i->second->start + a.at).rect;
            if (a.fromH == "page") { x0 = 0; x1 = page.width; } else if (a.fromH == "leftMargin" || a.fromH == "insideMargin") { x0 = 0; x1 = box.x; } else if (a.fromH == "rightMargin" || a.fromH == "outsideMargin") { x0 = box.right(); x1 = page.width; }
            else if (a.fromH == "character") x0 = x1 = here.x;
            else if (a.fromH != "margin" && page.writing == Writing::horizontal && spot.line >= 0) { const LineBox& l = layout->line(spot); x0 = l.box0; x1 = l.box1; }
            if (a.fromV == "page") { y0 = 0; y1 = page.height; } else if (a.fromV == "topMargin") { y0 = 0; y1 = box.y; } else if (a.fromV == "bottomMargin") { y0 = box.bottom(); y1 = page.height; }
            else if (a.fromV != "margin") { const Rect top = head.page == spot.page ? layout->caret({}, i->second->start).rect : here; y0 = y1 = a.fromV == "line" ? here.y : top.y; }
            auto place = [](double& at, double size, const std::string& align, double from, double to) { if (align == "center") at = (from + to - size) / 2; else if (align == "right" || align == "bottom" || align == "outside") at = to - size; else if (!align.empty()) at = from; else at += from; };
            if (!fixed) { place(p.x, p.width, a.alignH, x0, x1); place(p.y, p.height, a.alignV, y0, y1); }
        }
        found.push_back({order(a.name), std::move(p)});
        if (found.size() > 100000) throw Bad{Err::limit, "pictures"};
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [n, p] : found) d.pictures.push_back(std::move(p));
}
void Reader::leftovers() {
    for (const std::string& n : source.names) {
        if (n.ends_with("vbaProject.bin")) dropped("macro"); else if (n.starts_with("word/fonts/")) dropped("embeddedFont"); else if (n == "docProps/custom.xml") dropped("customProperties"); else if (n == "_xmlsignatures/origin.sigs") dropped("signature"); else if (n == "word/glossary/document.xml") dropped("glossary");
    }
}
Document Reader::run() {
    d = Document::blank();
    d.styles.clear();
    d.sections.clear();
    d.fonts.clear();
    d.settings.language = options.language;
    Part root;
    {
        Tree t;
        if (parse("_rels/.rels", t)) for (El e : t.root()) { std::string type = str(e.at("Type")); root.rels[str(e.at("Id"))] = {type.substr(type.rfind('/') + 1), resolved("", str(e.at("Target"))), e.at("TargetMode") == "External"}; }
    }
    document = open(related(root, "officeDocument"));
    if (!document) document = open("word/document.xml");
    if (!document) throw Bad{Err::blob, "word/document.xml"};
    El content = document->tree.root().child("body");
    if (!content) throw Bad{Err::blob, "word/document.xml"};
    auto part = [&](const char* type, const char* usual_) { std::string n = related(*document, type); return n.empty() ? std::string(usual_) : n; };
    loadOwn();

    Part* settings = open(part("settings", "word/settings.xml"));
    El options_ = settings ? settings->tree.root() : El{};
    loadTheme(part("theme", "word/theme/theme1.xml"), str(options_.child("themeFontLang").at("eastAsia")));
    d.settings.defaultTab = std::clamp(twips(options_.child("defaultTabStop").val(), 36), 1.0, 14400.0);
    d.settings.hyphenation = on(options_.child("autoHyphenation"));
    d.settings.strictKinsoku = on(options_.child("strictFirstAndLastChars"));
    evenAndOdd = on(options_.child("evenAndOddHeaders"));
    mirror = on(options_.child("mirrorMargins"));
    if (options_.child("documentProtection") && !stored.items.count("settings")) lost("documentProtection");
    int mode = 12;
    for (El x : options_.child("compat")) if (x.is("compatSetting") && x.at("name") == "compatibilityMode") mode = whole(x.val(), 12);
    oldIndents = mode < 15 && settings;

    loadStyles(part("styles", "word/styles.xml"));
    names.style = [this](const std::string& id) { auto i = sheetNames.find(id); return i == sheetNames.end() ? id : i->second; };
    loadNumbering(part("numbering", "word/numbering.xml"));
    footnotes = open(part("footnotes", "word/footnotes.xml"));
    endnotes = open(part("endnotes", "word/endnotes.xml"));
    loadInfo(root);
    for (Style& s : d.styles) exact->style(names.style(s.id), s, names);
    auto reserved = [&](const char* id, const char* name, bool ofParagraph, std::size_t at) { if (!d.style(id)) { Style s; s.id = id; s.name = name; s.paragraph = ofParagraph; s.reserved = true; d.styles.insert(d.styles.begin() + std::ptrdiff_t(std::min(at, d.styles.size())), std::move(s)); } };
    reserved("Normal", "Normal", true, 0);
    reserved("DefaultText", "Default Text", false, 1);
    if (document->tree.root().child("background")) lost("pageBackground");

    Context c{document, Where::body, 0, 0, nullptr, true};
    blocks(content, c, body);
    El last = content.child("sectPr");
    section(last, "last");

    // The number of the first page belongs to the document.
    if (firstNumber) d.settings.firstPage = *firstNumber;
    exact->settings(d, names);
    if (exact == &stored && !stored.items.count("settings")) mutableSection(d, 0).firstNumber.reset();
    pages();
    std::erase_if(d.lists, [&](const List& l) { return !lists.count(l.id); });
    if (!source.asset) {
        std::erase_if(d.styles, [&](const Style& s) { if (s.paragraph || s.reserved || usedSheets.count(s.id)) return false; auto i = sheets.find(s.id); return i != sheets.end() && i->second.e.child("link"); });       // the halves of linked styles
        leftovers();
        if (int n = stored.leftOver()) dropped("outdated4DData"), r.add(Report::stripped, "outdated4DData", n - 1);
        for (auto& [tag, x] : stored.definitions) if (!x.used) dropped("orphanedReference");
        for (auto i = d.assets.begin(); i != d.assets.end();) {                          // copies that only stood in for SVG
            bool used = std::any_of(d.pictures.begin(), d.pictures.end(), [&](const PagePicture& p) { return p.asset == i->first; });
            if (!used) eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { used |= o->asset == i->first; });
            i = used ? std::next(i) : d.assets.erase(i);
        }
    }
    return std::move(d);
}
}  // namespace

Document docx::read(const Source& s, const ReadOptions& o, Report& r, Exact* exact, std::map<std::string, Definition>* definitions) { return Reader(s, o, r, exact, definitions).run(); }

Loaded readDocx(const Bytes& b, const ReadOptions& o, Report& r) {
    Loaded l;
    r.source = "DOCX";
    try {
        ZipReader z;
        ZipReader::Status status = z.open(b, {10000, Limits::total});
        if (status == ZipReader::Status::damaged && ZipReader().open(b, {65535, SIZE_MAX}) == ZipReader::Status::ok) throw Bad{Err::limit, "package size"};
        if (status != ZipReader::Status::ok) throw Bad{status == ZipReader::Status::encrypted ? Err::cannotOpen : Err::blob, status == ZipReader::Status::encrypted ? "encrypted" : ""};
        Source s;
        s.names = z.names();
        s.part = [&](const std::string& n, Bytes& to) { return z.has(n) && z.read(n, to); };
        l.document = read(s, o, r, nullptr, nullptr);
        Document& d = l.document;
        std::string latin = d.settings.defaults.text(prop::font);
        if (d.fonts.empty() && !latin.empty()) d.fonts.push_back(latin);
        finish(d);
        std::vector<std::string> used = d.fonts;  // and the fonts that text has only from the defaults, when there is such text
        bool east = false, complex = false;
        auto scan = [&](const Blocks& b) { for (const Entry& e : Flat(b).entries()) for (char16_t c : e.paragraph->text) { east |= c >= 0x2E80 && c < 0xD800; complex |= c >= 0x590 && c < 0x900; } };
        for (const SectionPtr& q : d.sections) for (const Blocks& b : q->stories) scan(b);
        eachObject(d, [&](const ObjectPtr& q, const StoryRef&, std::int32_t) { if (q->note) scan(*q->note); });
        used.push_back(latin);
        if (east) used.push_back(d.settings.defaults.text(prop::fontEast));
        if (complex) used.push_back(d.settings.defaults.text(prop::fontComplex));
        for (const std::string& f : used) if (!f.empty() && !fontInstalled(f)) r.font(f, substituteFor(f));
    } catch (const Bad& e) { l = {}; l.error = e.e; l.text = e.text; }
    catch (const std::exception&) { l = {}; l.error = Err::limit; l.text = "memory"; }
    return l;
}
}  // namespace wr
