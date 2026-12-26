// RTF 1.9.1. Each run stands in a group of its own and states all of its formatting, as the specification asks:
// readers do not apply the style that a text names.
#include "Rtf.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "layout/Layout.h"
#include "render/Render.h"
#include "typography/Typography.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace wr {
namespace {

using K = Object::Kind;
using Counters = std::map<std::string, std::array<std::int32_t, 9>>;
enum Script { latin, eastern, rightToLeft, complex, undecided };

std::string word(const char* name, long long n) { return "\\" + std::string(name) + std::to_string(n); }
int twips(double pt) { return int(std::lround(std::clamp(pt, -1e6, 1e6) * 20)); }

// The code of an RTF expression, or nothing when it would break the file (RTF-4).
bool balanced(const std::string& s, std::string& out) {
    int depth = 0;
    out.clear();
    bool word = false;                            // it ends in a control word, which needs a space after it
    for (std::size_t i = 0; i < s.size();) {
        const char c = s[i];
        word = false;
        if (c == '{') ++depth;
        else if (c == '}') { if (--depth < 0) return false; }
        else if (c == '\\') {
            std::size_t k = i + 1;
            if (k >= s.size()) return false;
            auto letter = [&](std::size_t j) { return j < s.size() && ((s[j] >= 'a' && s[j] <= 'z') || (s[j] >= 'A' && s[j] <= 'Z')); };
            if (!letter(k)) { out.append(s, i, 2); i += 2; continue; }
            while (letter(k)) ++k;
            const bool bin = s.compare(i, k - i, "\\bin") == 0;
            std::size_t n = 0, from = k;
            if (k < s.size() && s[k] == '-') ++k;
            while (k < s.size() && s[k] >= '0' && s[k] <= '9') n = std::min<std::size_t>(n * 10 + std::size_t(s[k++] - '0'), 1u << 30);
            if (k == from + 1 && s[from] == '-') k = from;
            if (bin && n) { if (k < s.size() && s[k] == ' ') ++k; if (n > s.size() - k) return false; k += n; }
            out.append(s, i, k - i);
            word = !(bin && n);
            i = k;
            continue;
        }
        if (std::uint8_t(c) < 0x80) { out += c; ++i; continue; }
        std::size_t e = i + 1;                    // the file is ASCII
        while (e < s.size() && (std::uint8_t(s[e]) & 0xC0) == 0x80) ++e;
        for (char16_t u : toUtf16(std::string_view(s).substr(i, e - i))) out += "\\u" + std::to_string(std::int16_t(u)) + "?";
        i = e;
    }
    if (word) out += ' ';
    return depth == 0;
}

struct Border { const char* style; int width; };
Border borderOf(int style) {                      // of a paragraph: property 40
    static const Border b[] = {{"brdrs", 20}, {"brdrs", 40}, {"brdrs", 60}, {"brdrdot", 20}, {"brdrdashsm", 20}, {"brdrdash", 20}, {"brdrdb", 20}, {"brdrthtnsg", 40}, {"brdrtriple", 20}, {"brdrtnthsg", 40}, {"brdrs", 10}, {"brdrhair", 5}};
    return b[std::clamp(style, 0, 11)];
}

class Writer {
public:
    Writer(const Document& document, const WriteOptions& options, Report& report) : d(document), w(options), r(report) {}
    Bytes run() {
        Props base = d.settings.defaults;
        if (base.text(prop::font).empty()) base.set(prop::font, std::string("Arial"));
        defaults_ = base;
        font(base.text(prop::font));
        for (std::size_t i = 0; i < d.styles.size(); ++i) styles_.emplace(d.styles[i].id, d.styles[i].id == "Normal" ? 0 : int(i) + 10);
        for (const List& l : d.lists) { ls_[l.id] = int(overrides_.size()) + 1; overrides_.push_back({&l, -1}); }
        places();
        for (std::size_t i = 0; i < d.sections.size(); ++i) section(i);
        const std::string body = std::move(o);
        o = "{\\rtf1\\ansi\\ansicpg1252\\uc1\\deff0";
        const int language = d.settings.language;
        o += word("deflang", language) + word("deflangfe", language == 2052 || language == 1028 || language == 1042 ? language : 1041);
        const std::string look = characters(defaults_.has(prop::size) ? defaults_ : Props(defaults_).set(prop::size, 12.0), latin, true), paragraphs = paragraphLook(defaults_, true), sheet = styles(), lists = listTable();
        o += "{\\fonttbl";
        for (std::size_t i = 0; i < fonts_.size(); ++i) {
            std::string name = fonts_[i].name;
            std::erase(name, ';');
            o += "{" + word("f", int(i)) + "\\fnil" + word("fcharset", fonts_[i].charset) + " " + text(name) + ";}";
        }
        o += "}\n{\\colortbl;";
        for (int c : colors_) o += word("red", c >> 16 & 255) + word("green", c >> 8 & 255) + word("blue", c & 255) + ";";
        o += "}\n{\\*\\defchp" + look + "}{\\*\\defpap" + paragraphs + "}\n" + sheet + lists;
        o += "{\\*\\generator " + std::string(rtf::kGenerator) + ";}\n";
        info();
        settings();
        o += body + "}\n";
        return {o.begin(), o.end()};
    }

private:
    const Document& d;
    const WriteOptions& w;
    Report& r;
    std::string o;
    Props defaults_;
    struct Font { std::string name; int charset; };
    std::vector<Font> fonts_;
    std::vector<int> colors_;
    std::unordered_map<std::string, int> fontAt_, styles_, ls_;
    std::unordered_map<int, int> colorAt_;
    struct Override { const List* list; int restart; };          // restart: a level that starts again; -1: none
    std::vector<Override> overrides_;
    std::unordered_map<std::string, std::string> pictures_;      // the hexadecimal text of pictures already written
    std::unordered_map<const Paragraph*, std::vector<std::pair<std::int32_t, std::string>>> places_;     // page pictures, by the paragraph they are tied to
    bool facing_ = false;
    int shape_ = 1025;

    // ---- tables of the file ----------------------------------------------------------------------------------------------
    int font(const std::string& name) {
        auto [i, isNew] = fontAt_.try_emplace(lower(name), int(fonts_.size()));
        if (isNew) fonts_.push_back({name, 0});
        return i->second;
    }
    int color(double rgb) {                       // 0: automatic
        if (rgb < 0) return 0;
        auto [i, isNew] = colorAt_.try_emplace(int(rgb), int(colors_.size()) + 1);
        if (isNew) colors_.push_back(int(rgb));
        return i->second;
    }
    std::string styles() {
        std::string s = "{\\stylesheet";
        for (const Style& y : d.styles) {
            const int n = styles_[y.id];
            s += y.paragraph ? "{" + word("s", n) : "{\\*" + word("cs", n) + "\\additive";
            if (!y.shortcut.empty()) s += shortcut(y.shortcut);
            if (y.paragraph) s += paragraphLook(y.props, true);
            s += characters(y.props, latin, true);
            if (y.paragraph) s += word("snext", n);
            std::string name = y.name;
            if (name.find(';') != std::string::npos) { std::replace(name.begin(), name.end(), ';', ' '); r.add(Report::degraded, "styleName"); }
            s += " " + text(name) + ";}\n";
        }
        return s + "}\n";
    }
    std::string shortcut(const std::string& keys) {
        std::string s = "{\\*\\keycode", key;
        std::size_t at = 0;
        for (std::size_t cut; (cut = keys.find('+', at)) != std::string::npos && cut + 1 < keys.size(); at = cut + 1) {
            const std::string k = lower(keys.substr(at, cut - at));
            if (k == "alt" || k == "shift" || k == "ctrl") s += "\\" + k; else { r.add(Report::degraded, "styleShortcut"); return {}; }
        }
        key = keys.substr(at);
        if (key.size() > 1 && (key[0] == 'F' || key[0] == 'f') && key.find_first_not_of("0123456789", 1) == std::string::npos && key.size() < 4) s += "\\fn" + key.substr(1); else s += " " + text(key);
        return s + "}";
    }
    static int listNumber(std::size_t i) { return 1000 + int(i); }
    std::string listTable() {
        if (d.lists.empty()) return {};
        std::string s = "{\\*\\listtable";
        for (std::size_t i = 0; i < d.lists.size(); ++i) {
            s += "{\\list" + word("listtemplateid", listNumber(i));
            for (std::size_t n = 0; n < 9; ++n) {
                ListLevel v;
                if (n < d.lists[i].levels.size()) v = d.lists[i].levels[n]; else { v.format = 1; v.text = u"%" + std::u16string(1, char16_t(u'1' + n)) + u"."; v.indent = 24.0 * double(n); }
                static const int nfc[] = {23, 0, 4, 3, 2, 1, 10};
                const int f = nfc[std::clamp(v.format, 0, 6)];
                std::string shown, numbers;
                int count = 0;
                for (std::size_t k = 0; k < v.text.size() && count < 255; ++k) {
                    ++count;
                    char16_t c = v.text[k];
                    if (v.format && c == u'%' && k + 1 < v.text.size() && v.text[k + 1] >= u'1' && v.text[k + 1] <= u'9') { shown += hexed(v.text[++k] - u'1'); numbers += hexed(count); }
                    else shown += text(std::u16string(1, c));
                }
                s += "{\\listlevel" + word("levelnfc", f) + word("levelnfcn", f) + "\\leveljc0\\leveljcn0\\levelfollow0" + word("levelstartat", std::max(0, v.start)) + "{\\leveltext" + hexed(count) + shown + ";}{\\levelnumbers" + numbers + ";}" +
                     word("fi", -twips(v.hanging)) + word("li", twips(v.indent + v.hanging)) + word("lin", twips(v.indent + v.hanging)) + "}\n";
            }
            s += "{\\listname ;}" + word("listid", listNumber(i)) + "}\n";
        }
        s += "}{\\*\\listoverridetable";
        for (std::size_t i = 0; i < overrides_.size(); ++i) {
            const Override& v = overrides_[i];
            s += "{\\listoverride" + word("listid", listNumber(std::size_t(v.list - d.lists.data()))) + word("listoverridecount", v.restart + 1);
            for (int n = 0; n <= v.restart; ++n) s += n < v.restart ? "{\\lfolevel}" : "{\\lfolevel\\listoverridestartat" + word("levelstartat", std::size_t(n) < v.list->levels.size() ? v.list->levels[std::size_t(n)].start : 1) + "}";
            s += word("ls", int(i) + 1) + "}";
        }
        return s + "}\n";
    }
    void info() {
        auto field = [&](const char* name, const std::string& v) { if (!v.empty()) o += "{" + std::string(name) + " " + text(v, true) + "}"; };
        auto time = [&](const char* name, double t) {
            if (t <= 0 || t > 2e11) return;
            using namespace std::chrono;
            const auto s = std::int64_t(t);
            const year_month_day y{sys_days{days{s / 86400}}};
            const int k = int(s % 86400);
            o += "{" + std::string(name) + word("yr", int(y.year())) + word("mo", unsigned(y.month())) + word("dy", unsigned(y.day())) + word("hr", k / 3600) + word("min", k / 60 % 60) + word("sec", k % 60) + "}";
        };
        o += "{\\info";
        field("\\title", d.info.title); field("\\subject", d.info.subject); field("\\author", d.info.author); field("\\*\\company", d.info.company); field("\\doccomm", d.info.notes);
        time("\\creatim", d.info.created); time("\\revtim", d.info.modified);
        o += "}\n";
    }
    void settings() {
        const Settings& s = d.settings;
        const Settings plain;
        o += word("deftab", twips(s.defaultTab));
        if (s.widow) o += "\\widowctrl";
        if (s.hyphenation) o += "\\hyphauto1";
        if (s.firstPage != 1) o += word("pgnstart", s.firstPage);
        if (facing_) o += "\\facingp";
        if (s.oppositePages) o += "\\margmirror";
        if (!d.sections.empty()) { const PageSetup& p = d.sections[0]->page; o += word("paperw", twips(p.width)) + word("paperh", twips(p.height)) + word("margl", twips(p.left)) + word("margr", twips(p.right)) + word("margt", twips(p.top)) + word("margb", twips(p.bottom)); }
        o += "\\fet0\\ftnbj\n";
        if (s.strictKinsoku != plain.strictKinsoku || s.hanging || s.rightFirst != plain.rightFirst || s.locked || s.pageOrder != plain.pageOrder) r.add(Report::degraded, "documentSettings");
    }

    // ---- text --------------------------------------------------------------------------------------------------------------
    static std::string hexed(int n) { static const char* h = "0123456789abcdef"; return std::string("\\'") + h[n >> 4 & 15] + h[n & 15]; }
    static std::string text(const std::string& s, bool lines = false) { return text(toUtf16(s), lines); }
    static std::string text(const std::u16string& s, bool lines = false) {
        std::string t;
        for (char16_t c : s) {
            switch (c) {
                case u'\\': case u'{': case u'}': t += '\\'; t += char(c); continue;
                case u'\t': t += "\\tab "; continue;
                case u'\n': case u'\r': t += lines ? "\\'0a" : "\\line "; continue;
                case kPageBreak: t += "\\page "; continue;
                case kColumnBreak: t += "\\column "; continue;
                case kSoftHyphen: t += "\\-"; continue;
                case 0xA0: t += "\\~"; continue;
                case 0x2011: t += "\\_"; continue;
                default: break;
            }
            if (c < 0x20 || c == 0x7F) continue;
            if (c < 0x80) { t += char(c); continue; }
            t += "\\u" + std::to_string(std::int16_t(c));
            if (int b = rtf::westernByte(c); b > 0) t += hexed(b); else t += '?';
        }
        return t;
    }
    static Script scriptOf(char32_t c, Script before) {
        if ((c >= 0x590 && c <= 0x8FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC)) return rightToLeft;
        if ((c >= 0x900 && c <= 0x109F) || (c >= 0x1780 && c <= 0x17FF)) return complex;
        if ((c >= 0x1100 && c <= 0x11FF) || (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7FF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFFEF) || c >= 0x1F000) return eastern;
        const bool neutral = c < 0x80 ? !((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) : (c >= 0x2000 && c <= 0x2BFF) || c == 0xA0 || c == 0xAD;
        return neutral ? before : latin;
    }
    // Character formatting. all: also what equals the default, as in a style.
    std::string characters(const Props& p, Script script, bool all = false) {
        std::string s;
        auto on = [&](int id, const char* name) { if (p.has(id) && (all || p.get(id) != 0)) s += std::string("\\") + name + (p.get(id) != 0 ? "" : "0"); };
        const std::string f = p.text(prop::font), e = p.text(prop::fontEast), c = p.text(prop::fontComplex);
        const std::string main = f.empty() ? defaults_.text(prop::font) : f;
        const std::string others = e.empty() ? std::string() : word("hich\\af", font(main)) + word("dbch\\af", font(e));
        if (script == rightToLeft) s += "\\ltrch\\fcs0" + others + word("loch\\af", font(main)) + word("rtlch\\fcs1\\f", font(c.empty() ? main : c));
        else if (script == complex) s += "\\rtlch\\fcs0" + others + word("loch\\af", font(main)) + word("ltrch\\fcs1\\f", font(c.empty() ? main : c));
        else {
            if (!c.empty()) s += word("rtlch\\fcs1\\af", font(c)) + "\\ltrch\\fcs0";
            if (script == eastern) s += word("loch\\af", font(main)) + word("hich\\af", font(main)) + word("dbch\\f", font(e.empty() ? main : e));
            else if (!e.empty()) s += others + word("loch\\f", font(main));
            else if (!f.empty()) s += word("f", font(f));
        }
        if (p.has(prop::size)) { s += word("fs", std::lround(p.get(prop::size) * 2)); if (std::fabs(p.get(prop::size) * 2 - std::round(p.get(prop::size) * 2)) > 0.02) r.add(Report::degraded, "fontSize"); }
        on(prop::bold, "b"); on(prop::italic, "i"); on(prop::shadow, "shad"); on(prop::strike, "strike");
        if (p.has(prop::underline)) { static const char* u[] = {"\\ulnone", "\\ul", "\\ulw", "\\uldb", "\\uldash"}; int n = std::clamp(int(p.get(prop::underline)), 0, 4); if (n || all) s += u[n]; }
        if (int n = int(p.get(prop::script)); n || (all && p.has(prop::script))) s += n == 1 ? "\\super" : n == 2 ? "\\sub" : "\\nosupersub";
        if (int n = int(p.get(prop::caps)); n || (all && p.has(prop::caps))) s += n == 1 ? "\\caps" : n == 2 ? "\\scaps" : "\\caps0";
        if (p.has(prop::color) && (all || p.get(prop::color) >= 0)) s += word("cf", color(p.get(prop::color)));
        if (double b = p.get(prop::backColor); b >= 0) s += word("chshdng0\\chcbpat", color(b)) + word("cb", color(b));
        if (double b = p.get(prop::highlight); b >= 0) s += word("highlight", color(b));
        if (double b = p.get(prop::underlineColor); b >= 0) s += word("ulc", color(b));
        if (double b = p.get(prop::spacing); b != 0 || (all && p.has(prop::spacing))) s += word("expnd", std::lround(b * 4)) + word("expndtw", twips(b));
        if (int n = int(p.get(prop::emphasis))) s += n == 1 ? "\\acccomma" : n == 2 ? "\\accdot" : "\\acccircle";
        if (p.has(prop::kerning) && p.get(prop::kerning) == 0) s += "\\kerning0";
        int language = p.has(prop::languageTag) ? lcidOf(p.text(prop::languageTag)) : int(p.get(prop::language));
        if (language && (all || language != d.settings.language)) s += word("lang", language) + word("langfe", language);
        else if (!language && p.has(prop::languageTag) && !p.text(prop::languageTag).empty()) lose(all, "language");
        if (const std::string y = p.text(prop::style); !y.empty() && !all) if (const Style* t = d.style(y); t && !t->paragraph) s += word("cs", styles_[y]);
        if (p.get(prop::strikeColor) >= 0) lose(all, "strikethroughColor");
        if (p.get(prop::shadowColor) >= 0) lose(all, "shadowColor");
        if (p.get(prop::colorAlpha) != 1) lose(all, "textTransparency");
        if (p.get(prop::ligatures) == 0) lose(all, "ligatures");
        if (p.get(prop::orientation) != 0) lose(all, "textOrientation");
        if (p.has(prop::tateChuYoko)) lose(all, "tateChuYoko");
        if (p.get(prop::user) != 0) lose(all, "userProperty");
        return s;
    }
    void lose(bool style, const char* kind) { r.add(Report::degraded, style ? "styleProperty" : kind); }
    std::string paragraphLook(const Props& p, bool all = false) {
        std::string s;
        auto on = [&](int id) { return p.get(id) != 0; };
        auto has = [&](int id) { return p.has(id) && (all || p.get(id) != 0); };
        if (has(prop::align)) { static const char* a[] = {"\\ql", "\\qc", "\\qr", "\\qj"}; s += a[std::clamp(int(p.get(prop::align)), 0, 3)]; }
        if (p.has(prop::left)) s += word("li", twips(p.get(prop::left))) + word("lin", twips(p.get(prop::left)));
        if (p.has(prop::indent)) s += word("fi", twips(p.get(prop::indent)));
        if (has(prop::right)) s += word("ri", twips(p.get(prop::right))) + word("rin", twips(p.get(prop::right)));
        if (has(prop::spaceBefore)) s += word("sb", twips(p.get(prop::spaceBefore)));
        if (has(prop::spaceAfter)) s += word("sa", twips(p.get(prop::spaceAfter)));
        if (const int rule = int(p.get(prop::spacingRule)); p.has(prop::lineSpacing) && (all || rule || p.get(prop::lineSpacing) != 1)) {
            const double v = p.get(prop::lineSpacing);
            s += rule ? word("sl", rule == 2 ? -twips(v) : twips(v)) + "\\slmult0" : word("sl", std::lround(v * 240)) + "\\slmult1";
        }
        if (int n = int(p.get(prop::outline))) s += word("outlinelevel", n - 1);
        if (on(prop::keepNext)) s += "\\keepn";
        if (on(prop::keepLines)) s += "\\keep";
        if (p.has(prop::widow)) s += on(prop::widow) ? "\\widctlpar" : "\\nowidctlpar";
        if (on(prop::pageBreakBefore)) s += "\\pagebb";
        if (on(prop::rtl)) s += "\\rtlpar";
        for (const Tab& t : p.tabs()) {
            if (t.align == 2) s += "\\tqc"; else if (t.align == 3) s += "\\tqr"; else if (t.align == 4) s += "\\tqdec";
            if (!t.leader.empty()) switch (t.leader[0]) {
                case u' ': break;
                case u'.': s += "\\tldot"; break; case u'-': s += "\\tlhyph"; break; case u'_': s += "\\tlul"; break; case u'=': s += "\\tleq"; break; case u'\u00B7': s += "\\tlmdot"; break;
                default: s += "\\tldot"; r.add(Report::degraded, "tabLeader");
            }
            s += word(t.align == 5 ? "tb" : "tx", twips(t.at));
        }
        const Border b = borderOf(int(p.get(prop::borderStyle)));
        const double space = p.get(prop::borderSpace);
        auto side = [&](const char* name) { s += std::string("\\") + name + "\\" + b.style + word("brdrw", b.width) + word("brsp", twips(space)) + word("brdrcf", color(p.get(prop::borderColor))); };
        if (on(prop::borderTop)) side("brdrt");
        if (on(prop::borderBottom)) side("brdrb");
        if (on(prop::borderLeft)) side("brdrl");
        if (on(prop::borderRight)) side("brdrr");
        if (on(prop::borderInTop) || on(prop::borderInBottom)) { side("brdrbtw"); if (on(prop::borderInTop) != on(prop::borderInBottom)) r.add(Report::degraded, "insideBorder"); }
        if (double c = p.get(prop::borderBack); c >= 0) s += word("cbpat", color(c));
        return s;
    }
    static std::string field(const std::string& code, const std::string& result) { return "{\\field{\\*\\fldinst{ " + code + " }}{\\fldrslt{" + result + "}}}"; }
    static std::string quoted(const std::string& s) { std::string q; for (char c : s) { if (c == '\\' || c == '"') q += '\\'; q += c; } return text("\"" + q + "\""); }
    static std::string numberSwitch(std::int32_t format) { static const char* f[] = {"", " \\\\* alphabetic", " \\\\* ALPHABETIC", " \\\\* roman", " \\\\* ROMAN", " \\\\* KANJINUM1"}; return f[std::clamp(format, 0, 5)]; }
    static std::string bookmarkName(std::string s) { for (char& c : s) if (std::uint8_t(c) <= ' ' || c == ';') c = '_'; return s; }
    std::string object(const Object& x) {
        const std::string shown = text(shownValue(x, w));
        switch (x.kind) {
            case K::picture: return picture(x.asset, x.width, x.height, x.crop, x.rotation, x.alt, x.lockAspect);
            case K::pageNumber: return field("PAGE" + numberSwitch(x.numberFormat), shown);
            case K::pageCount: return field("NUMPAGES" + numberSwitch(x.numberFormat), shown);
            case K::toc: return field("TOC \\\\o \"1-9\" \\\\h", shown);
            case K::dateTime: {
                static const char* date[] = {"", "M/d/yyyy", "ddd, MMM d, yyyy", "dddd, MMMM d, yyyy", "MM/dd/yy", "MMMM d, yyyy", "MMM d, yyyy", "MM/dd/yyyy"};
                static const char* time[] = {"", "HH:mm:ss", "HH:mm", "H:m:s", "H:m", "h:mm am/pm"};
                if (!x.dateFormat && !x.timeFormat) return shown;
                std::string f = date[std::clamp(x.dateFormat, 0, 7)];
                if (x.timeFormat) f += (f.empty() ? "" : " ") + std::string(time[std::clamp(x.timeFormat, 0, 5)]);
                return field(std::string(x.dateFormat ? "DATE" : "TIME") + " \\\\@ \"" + f + "\"", shown);
            }
            case K::footnote: {
                std::string outer = std::move(o);
                o.clear();
                Counters c;
                if (x.note) blocks(*x.note, 0, c, "\\super\\chftn", false);
                std::string note = std::move(o);
                o = std::move(outer);
                return "\\super\\chftn{\\footnote" + note + "}";
            }
            case K::rtf: { std::string code; if (balanced(x.source, code)) return code; r.add(Report::stripped, "rtfExpression"); return {}; }
            case K::html: r.add(Report::stripped, "htmlExpression"); return {};
            default: r.add(Report::degraded, "reference"); return shown;                   // its value stays, as text
        }
    }

    // ---- pictures ----------------------------------------------------------------------------------------------------------
    static std::string property(const char* name, const std::string& value) { return "{\\sp{\\sn " + std::string(name) + "}{\\sv " + value + "}}"; }
    std::string blip(const std::string& id) {      // with its keyword
        if (auto i = pictures_.find(id); i != pictures_.end()) return i->second;
        std::string& s = pictures_[id];
        auto a = d.assets.find(id);
        if (a == d.assets.end()) return s;
        const Asset& p = *a->second;
        Bytes other;
        const Bytes* b = &p.bytes;
        bool jpeg = p.mime == "image/jpeg";
        if (!jpeg && p.mime != "image/png") {
            const bool drawn = p.mime == "image/svg+xml" || p.mime == "application/pdf";
            other = rasterize(p, drawn ? 300.0 / 72 : 1);
            if (other.empty()) return s;
            b = &other;
            std::string from = p.mime == "application/pdf" ? "PDF" : p.mime.substr(p.mime.find('/') + 1);
            if (auto cut = from.find('+'); cut != std::string::npos) from.resize(cut);
            for (char& c : from) if (c >= 'a' && c <= 'z') c = char(c - 32);
            r.converted(from, "PNG");
        }
        static const char* h = "0123456789abcdef";
        s.reserve(b->size() * 2 + b->size() / 64 + 16);
        s = jpeg ? "\\jpegblip" : "\\pngblip";
        for (std::size_t i = 0; i < b->size(); ++i) { if (i % 64 == 0) s += '\n'; s += h[(*b)[i] >> 4]; s += h[(*b)[i] & 15]; }
        return s;
    }
    // width, height: of what shows, after cropping
    std::string picture(const std::string& id, double width, double height, const std::array<double, 4>& crop, double rotation, const std::string& alt, bool lock = true) {
        const std::string data = blip(id);
        if (data.empty()) { r.add(Report::stripped, "picture"); return {}; }
        const double w0 = width / std::max(0.01, 1 - crop[1] - crop[3]), h0 = height / std::max(0.01, 1 - crop[0] - crop[2]);
        std::string s = "{\\pict";
        if (!alt.empty() || rotation != 0 || !lock) {
            s += "{\\*\\picprop";
            if (!alt.empty()) s += property("wzDescription", text(alt));
            if (rotation != 0) s += property("rotation", std::to_string(std::lround(rotation * 65536)));
            if (!lock) s += property("fLockAspectRatio", "0");
            s += "}";
        }
        s += "\\picscalex100\\picscaley100" + word("piccropl", twips(crop[3] * w0)) + word("piccropr", twips(crop[1] * w0)) + word("piccropt", twips(crop[0] * h0)) + word("piccropb", twips(crop[2] * h0));
        s += word("picw", std::lround(w0 * 2540 / 72)) + word("pich", std::lround(h0 * 2540 / 72)) + word("picwgoal", twips(w0)) + word("pichgoal", twips(h0));
        return s + data + "}";
    }
    std::string shape(const PagePicture& p) {
        const std::string pict = picture(p.asset, p.width, p.height, {}, 0, {});
        if (pict.empty()) return {};
        if (p.mode != 3) r.add(Report::degraded, "pictureMode");
        static const int wraps[] = {3, 2, 4, 1};
        std::string s = "{\\shp{\\*\\shpinst" + word("shpleft", twips(p.x)) + word("shptop", twips(p.y)) + word("shpright", twips(p.x + p.width)) + word("shpbottom", twips(p.y + p.height)) + "\\shpfhdr0\\shpbxpage\\shpbypage" +
                        word("shpwr", wraps[std::clamp(p.wrap, 0, 3)]) + "\\shpwrk0" + word("shpfblwtxt", p.behind) + word("shpz", int(&p - d.pictures.data())) + word("shplid", ++shape_);
        s += property("shapeType", "75") + property("fLine", "0") + property("posrelh", "1") + property("posrelv", "1");
        static const char* crops[] = {"cropFromTop", "cropFromRight", "cropFromBottom", "cropFromLeft"};
        for (std::size_t i = 0; i < 4; ++i) if (p.crop[i] != 0) s += property(crops[i], std::to_string(std::lround(p.crop[i] * 65536)));
        if (p.rotation != 0) s += property("rotation", std::to_string(std::lround(p.rotation * 65536)));
        if (!p.lockAspect) s += property("fLockAspectRatio", "0");
        if (p.behind) s += property("fBehindDocument", "1");
        if (!p.alt.empty()) s += property("wzDescription", text(p.alt));
        return s + property("pib", pict) + "}}";
    }
    bool differs(const Section& s) const { return s.page.differentSides || s.page.facing || d.settings.oppositePages; }
    // RTF ties a page picture to a paragraph, so the pages must be known.
    void places() {
        LayoutPtr l;
        for (const SectionPtr& s : d.sections) facing_ = facing_ || s->page.differentSides;
        for (const PagePicture& p : d.pictures) {
            if (p.page == -11 || p.page == -12) for (const SectionPtr& s : d.sections) facing_ = facing_ || differs(*s);
            if (p.page < 1) continue;
            const Flat f(d, {});
            const Entry* at = nullptr;
            std::int32_t offset = 0;
            if (p.page == d.settings.firstPage && !f.entries().empty()) at = &f.entries()[0];
            else {
                if (!l) l = Layout::of(d, false);
                for (std::int32_t i = 0; l && i < l->pages() && !at; ++i) {
                    const Page& g = l->page(i);
                    if (g.number != p.page || g.blank || g.high < g.low) continue;
                    at = &f.entries()[f.indexAt(g.low + l->shift(i))];
                    offset = std::clamp(g.low + l->shift(i) - at->start, 0, at->paragraph->length());
                }
            }
            if (at) places_[at->paragraph.get()].push_back({offset, shape(p)}); else r.add(Report::stripped, "pagePicture");        // its page is gone (PIC-12)
        }
    }

    // ---- paragraphs ----------------------------------------------------------------------------------------------------------
    std::string label(const Paragraph& p, const Props& e, Counters& count) {          // as the layout does
        const List* list = d.list(e.text(prop::listId));
        if (!list || list->levels.empty()) return {};
        const auto& v = list->levels;
        const std::size_t at = std::min<std::size_t>(std::size_t(std::max(0.0, e.get(prop::listLevel) - 1)), std::min<std::size_t>(v.size(), 9) - 1);
        auto start = [&](std::size_t i) { return (i < v.size() ? v[i].start : 1) - 1; };
        auto [it, isNew] = count.try_emplace(list->id);
        auto& n = it->second;
        if (isNew) for (std::size_t i = 0; i < 9; ++i) n[i] = start(i);
        else if (e.get(prop::listRestart) != 0) { ls_[list->id] = int(overrides_.size()) + 1; overrides_.push_back({list, int(at)}); }
        if (e.get(prop::listRestart) != 0) n[at] = start(at);
        ++n[at];
        for (std::size_t i = at + 1; i < 9; ++i) n[i] = start(i);
        std::string s;
        for (std::size_t i = 0; i < v[at].text.size(); ++i) {
            const std::u16string& t = v[at].text;
            if (v[at].format && t[i] == u'%' && i + 1 < t.size() && t[i + 1] >= u'1' && t[i + 1] <= u'9') {
                const std::size_t k = std::size_t(t[++i] - u'1');
                const std::int32_t f = k < v.size() ? v[k].format : 1;
                s += text(numberText(k < at ? std::max(n[k], start(k) + 1) : n[k], f <= 1 ? 0 : f - 1));
            } else s += text(std::u16string(1, t[i]));
        }
        o += "{\\listtext\\pard\\plain" + characters(lookOfRun(p.runs[0]), latin) + " " + s + "\\tab}";
        return word("ls", ls_[list->id]) + word("ilvl", int(at));
    }
    Props lookOfRun(const Run& run) const {
        Props p = defaults_;
        p.merge(*run.props);
        if (run.link && run.link->type != 3) {    // the look of a link is not stored with its text
            const int look = int(p.get(prop::linkLook));
            if (look || !run.props->has(prop::linkLook)) { if (p.get(prop::color) < 0) p.set(prop::color, run.link->visited || look == 2 ? d.settings.visitedColor : d.settings.linkColor); if (p.get(prop::underline) == 0) p.set(prop::underline, 1); }
        }
        return p;
    }
    std::string pieces(const Paragraph& p, const Run& run, std::int32_t from, std::int32_t to, std::size_t& object) {
        const Props look = lookOfRun(run);
        std::string s, inside;
        Script script = latin;
        auto flush = [&] { if (!inside.empty()) s += "{" + characters(look, script) + " " + inside + "}"; inside.clear(); };
        // Leading spaces and brackets go with what follows them.
        for (std::int32_t i = from; i < to; ++i) if (Script k = scriptOf(p.text[std::size_t(i)], undecided); k != undecided) { script = k; break; }
        for (std::int32_t i = from; i < to; ++i) {
            const char16_t c = p.text[std::size_t(i)];
            if (c == kObject) { flush(); if (object < p.objects.size()) if (std::string x = this->object(*p.objects[object++]); !x.empty()) s += "{" + characters(look, script) + (x[0] == '\\' || x[0] == '{' ? "" : " ") + x + "}"; continue; }
            std::u16string u(1, c);
            char32_t whole = c;
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < to) { u += p.text[std::size_t(++i)]; whole = 0x10000 + ((char32_t(c) - 0xD800) << 10) + (char32_t(u[1]) & 0x3FF); }
            if (Script k = scriptOf(whole, script); k != script) { flush(); script = k; }
            if (script == eastern || script == rightToLeft) charset(look, script, whole);
            inside += text(u);
        }
        flush();
        return s;
    }
    void charset(const Props& p, Script script, char32_t c) {    // Word chooses fonts by it
        std::string f = p.text(script == eastern ? prop::fontEast : prop::fontComplex);
        if (f.empty()) {                          // a Latin font stays one, though it also names the characters it lacks
            f = p.text(prop::font);
            const std::string n = lower(f);
            bool east = std::any_of(n.begin(), n.end(), [](char k) { return std::uint8_t(k) >= 0x80; });
            for (const char* k : {"mincho", "gothic", "meiryo", "hira", "ming", "song", "simsun", "simhei", "yahei", "jhenghei", "batang", "gulim", "malgun", "osaka", "pingfang"}) east = east || n.find(k) != std::string::npos;
            if (script == eastern && !east) return;
        }
        int& n = fonts_[std::size_t(font(f))].charset;
        if (n) return;
        if (script == rightToLeft) { n = c < 0x600 || (c >= 0xFB1D && c < 0xFB50) ? 177 : 178; return; }
        std::string tag = p.text(prop::languageTag);
        if (tag.empty()) tag = languageTagOf(d.settings.language);
        n = c >= 0xAC00 && c < 0xD7B0 ? 129 : tag == "zh-CN" ? 134 : tag == "zh-TW" ? 136 : tag == "ko-KR" ? 129 : 128;
    }
    void paragraph(const Paragraph& p, const std::string& end, int level, Counters& count, const std::string& lead = {}) {
        Props e = defaults_;
        e.merge(*p.props);
        std::string list = label(p, e, count);
        const int bullet = int(e.get(prop::bullet));
        if (!list.empty()) {
            const List& l = *d.list(e.text(prop::listId));
            const ListLevel& v = l.levels[std::min<std::size_t>(std::size_t(std::max(0.0, e.get(prop::listLevel) - 1)), l.levels.size() - 1)];
            if (!e.has(prop::left)) e.set(prop::left, v.indent + v.hanging);
            if (!e.has(prop::indent)) e.set(prop::indent, -v.hanging);
        } else if (bullet) {
            if (e.get(prop::indent) >= 0) { e.set(prop::left, e.get(prop::left) + 18); e.set(prop::indent, e.get(prop::indent) - 18); }
            char32_t c = bullet < 256 ? rtf::symbolOf("Wingdings", std::uint8_t(bullet)) : char32_t(bullet);
            std::string u, look = characters(lookOfRun(p.runs[0]), latin);
            appendUtf8(u, c ? c : char32_t(bullet));
            o += "{\\pntext\\pard\\plain" + look + " " + text(u) + "\\tab}";
            list = "{\\*\\pn\\pnlvlblt\\pnstart1" + word("pnindent", -twips(e.get(prop::indent))) + "\\pnhang{\\pntxtb " + text(u) + "}}";
        }
        o += "\\pard\\plain";
        if (const Style* s = d.style(e.text(prop::style)); s && s->paragraph) o += word("s", styles_[s->id]);
        if (level) o += "\\intbl" + word("itap", level);
        o += paragraphLook(e) + list;
        if (e.has(prop::listFormat) && e.get(prop::listFormat) != 0) r.add(Report::degraded, "listFormat");
        if (!lead.empty()) o += "{" + characters(lookOfRun(p.runs[0]), latin) + lead + "}";

        std::vector<std::pair<std::int32_t, std::string>> events;                     // what stands between characters
        for (const Bookmark& b : p.bookmarks) {
            const std::string name = bookmarkName(b.name);
            if (name != b.name) r.add(Report::degraded, "bookmarkName");
            events.push_back({b.first, "{\\*\\bkmkstart " + text(name) + "}"});
            events.push_back({b.last, "{\\*\\bkmkend " + text(name) + "}"});
        }
        if (auto i = places_.find(&p); i != places_.end()) events.insert(events.end(), i->second.begin(), i->second.end());
        std::stable_sort(events.begin(), events.end(), [](auto& a, auto& b) { return a.first < b.first; });
        std::size_t event = 0, object = 0;
        std::int32_t at = 0;
        for (std::size_t n = 0; n < p.runs.size();) {
            const auto link = p.runs[n].link;
            const auto ruby = p.runs[n].ruby;
            const bool reads = ruby && !ruby->text.empty();
            std::string inside;
            std::size_t last = n;
            while (last < p.runs.size() && p.runs[last].link == link && p.runs[last].ruby == ruby) ++last;
            if (reads && last > n + 1) r.add(Report::degraded, "ruby");
            const std::int32_t begin = at;
            for (; n < last; ++n) {
                const std::int32_t to = at + p.runs[n].length;
                while (at < to) {
                    // Inside a reading there is no place for anything else.
                    while (event < events.size() && events[event].first <= at && (!reads || at == begin)) (at == begin ? o : inside) += events[event++].second;
                    std::int32_t stop = event < events.size() && !reads ? std::min(to, std::max(at + 1, events[event].first)) : to;
                    inside += pieces(p, p.runs[n], at, stop, object);
                    at = stop;
                }
            }
            if (reads) {                          // as Word does it: the reading is raised over the text
                static const char* align[] = {"\\\\* jc0", "\\\\* jc2", "\\\\* jc3", "\\\\* jc4"};
                const Run& run = p.runs[last - 1];
                const double size = lookOfRun(run).get(prop::size);
                std::string t;
                for (char16_t c : ruby->text) { if (c == u'(' || c == u')' || c == u',' || c == u'\\') t += "\\\\"; t += text(std::u16string(1, c)); }
                inside = "{\\field{\\*\\fldinst{EQ " + std::string(align[std::clamp(ruby->align, 0, 3)]) + " \\\\* hps" + std::to_string(std::lround(size)) + " \\\\o\\\\a" + (ruby->align == 1 ? "d" : ruby->align == 2 ? "l" : ruby->align == 3 ? "r" : "c") +
                         "(\\\\s\\\\up " + std::to_string(std::lround(size * 0.8)) + "({" + characters(Props(lookOfRun(run)).set(prop::size, std::round(size) / 2), latin) + " " + t + "}),";
                std::u16string under = p.text.substr(std::size_t(begin), std::size_t(at - begin));
                std::string base;
                for (char16_t c : under) { if (c == u'(' || c == u')' || c == u',' || c == u'\\') base += "\\\\"; if (c != kObject) base += text(std::u16string(1, c)); }
                const Script script = scriptOf(under.empty() ? u' ' : under[0], latin);
                const std::string look = characters(lookOfRun(run), script);
                inside += "{" + look + " " + base + "})}}{\\fldrslt{" + look + " " + text(under) + "}}}";
            }
            if (link && !inside.empty()) {
                if (link->type == 0) r.add(Report::stripped, "methodLink");
                else inside = "{\\field{\\*\\fldinst{HYPERLINK " + (link->type == 3 ? "\\\\l " + quoted(bookmarkName(link->target)) : quoted(link->target)) + " }}{\\fldrslt" + inside + "}}";
            }
            o += inside;
        }
        while (event < events.size()) o += events[event++].second;
        if (p.text.empty()) o += "{" + characters(lookOfRun(p.runs[0]), latin) + end + "}\n"; else o += end + "\n";
    }
    void blocks(const Blocks& b, int level, Counters& count, std::string lead = {}, bool closed = true, const char* end = "\\par") {
        for (std::size_t i = 0; i < b.items.size(); ++i) {
            const bool last = i + 1 == b.items.size();
            if (auto* p = std::get_if<ParagraphPtr>(&b.items[i])) { paragraph(**p, last ? (closed ? end : "") : "\\par", level, count, lead); lead.clear(); }
            else table(*std::get<TablePtr>(b.items[i]), level + 1, count);
        }
    }

    // ---- tables --------------------------------------------------------------------------------------------------------------
    using Owner = std::pair<std::size_t, std::size_t>;
    std::string rowDefinition(const Table& t, std::size_t y, const std::vector<std::vector<Owner>>& owner) {
        const Row& row = t.rows[y];
        const std::array<double, 4> pad = t.rows[0].cells[0].margins;
        std::string s = "\\trowd" + word("irow", int(y)) + word("irowband", int(y)) + word("trgaph", twips((pad[1] + pad[3]) / 2)) + word("trleft", twips(t.indent));
        if (y + 1 == t.rows.size()) s += "\\lastrow";
        if (std::int32_t(y) < t.headerRows) s += "\\trhdr";
        if (!t.splitRows) s += "\\trkeep";
        if (t.align) s += t.align == 1 ? "\\trqc" : "\\trqr";
        if (row.height > 0) s += word("trrh", row.rule == 2 ? -twips(row.height) : twips(row.height));
        static const char* rowPad[] = {"trpaddt", "trpaddr", "trpaddb", "trpaddl"};
        static const char* rowUnit[] = {"trpaddft", "trpaddfr", "trpaddfb", "trpaddfl"};
        for (std::size_t i = 0; i < 4; ++i) s += word(rowPad[i], twips(pad[i])) + word(rowUnit[i], 3);
        std::vector<double> right;
        double x = t.indent;
        for (double c : t.columns) right.push_back(x += c);
        int before = twips(t.indent);
        for (std::size_t c = 0; c < t.columns.size(); ++c) {     // merged cells are written one by one: every reader knows that
            const auto [oy, ox] = owner[y][c];
            const Cell& cell = t.rows[oy].cells[ox];
            if (cell.colSpan > 1) s += ox == c ? "\\clmgf" : "\\clmrg";
            if (cell.rowSpan > 1) s += oy == y ? "\\clvmgf" : "\\clvmrg";
            s += cell.vertical == 1 ? "\\clvertalc" : cell.vertical == 2 ? "\\clvertalb" : "\\clvertalt";
            for (const char* side : {"clbrdrt", "clbrdrl", "clbrdrb", "clbrdrr"}) s += std::string("\\") + side + (cell.border > 0 ? "\\brdrs" + word("brdrw", std::clamp(twips(cell.border), 1, 255)) + word("brdrcf", color(cell.borderColor)) : std::string("\\brdrnone"));
            if (cell.shading >= 0) s += word("clcbpat", color(cell.shading));
            if (cell.margins != pad) {            // Word takes clpadt for the left margin and clpadl for the top one, and so do others
                static const char* cellPad[] = {"clpadl", "clpadr", "clpadb", "clpadt"};
                static const char* unit[] = {"clpadfl", "clpadfr", "clpadfb", "clpadft"};
                for (std::size_t i = 0; i < 4; ++i) s += word(cellPad[i], twips(cell.margins[i])) + word(unit[i], 3);
            }
            const int edge = std::max(before + 1, twips(right[c]));
            s += word("clftsWidth3\\clwWidth", edge - before) + word("cellx", edge);
            before = edge;
        }
        return s;
    }
    void table(const Table& t, int level, Counters& count) {
        if (t.rows.empty() || t.columns.empty()) return;
        if (!t.title.empty()) r.add(Report::stripped, "tableTitle");
        if (!t.description.empty()) r.add(Report::stripped, "tableDescription");
        if (!t.style.empty()) r.add(Report::degraded, "tableStyle");
        if (t.columns.size() > 63) r.add(Report::warnings, "tableColumns");                                        // more than Word opens
        std::vector<std::vector<Owner>> owner(t.rows.size());
        for (std::size_t y = 0; y < t.rows.size(); ++y) for (std::size_t c = 0; c < t.columns.size(); ++c) owner[y].push_back({y, c});
        for (std::size_t y = 0; y < t.rows.size(); ++y) for (std::size_t c = 0; c < t.columns.size(); ++c) {
            const Cell& x = t.rows[y].cells[c];
            if (x.covered) continue;
            for (std::size_t v = y; v < std::min(t.rows.size(), y + std::size_t(x.rowSpan)); ++v) for (std::size_t u = c; u < std::min(t.columns.size(), c + std::size_t(x.colSpan)); ++u) owner[v][u] = {y, c};
        }
        for (std::size_t y = 0; y < t.rows.size(); ++y) {
            const std::string definition = rowDefinition(t, y, owner);
            bool nested = false;
            if (level == 1) o += definition + "\n";
            const char* end = level == 1 ? "\\cell" : "\\nestcell";
            for (std::size_t c = 0; c < t.columns.size(); ++c) {
                const auto [oy, ox] = owner[y][c];
                const Cell& x = t.rows[oy].cells[ox];
                if (oy == y && ox == c) { blocks(x.content, level, count, {}, true, end); for (const Block& b : x.content.items) nested = nested || b.index() == 1; }
                else o += "\\pard\\plain\\intbl" + word("itap", level) + end + "\n";
            }
            // Without \nonesttables, which only Word 97 needs: TextEdit takes its \par for the end of the table
            if (level > 1) o += "{\\*\\nesttableprops" + definition + "\\nestrow}\n";
            else o += (nested ? "\\pard\\intbl\\itap1" + definition : "") + "\\row\n";
        }
        o += level > 1 ? "" : "\\pard\n";
    }

    // ---- sections --------------------------------------------------------------------------------------------------------------
    static bool blank(const Blocks& b) { return b.items.empty() || (b.items.size() == 1 && b.items[0].index() == 0 && std::get<ParagraphPtr>(b.items[0])->text.empty()); }
    void section(std::size_t n) {
        const Section& s = *d.sections[n];
        const PageSetup& p = s.page;
        o += "\\sectd";
        static const char* start[] = {"\\sbkpage", "\\sbknone", "\\sbkeven", "\\sbkodd"};
        o += start[std::clamp(s.start, 0, 3)];
        o += word("pgwsxn", twips(p.width)) + word("pghsxn", twips(p.height)) + word("marglsxn", twips(p.left)) + word("margrsxn", twips(p.right)) + word("margtsxn", twips(p.top)) + word("margbsxn", twips(p.bottom)) + word("guttersxn", twips(p.binding)) +
             word("headery", twips(p.headerTop)) + word("footery", twips(p.footerBottom));
        if (p.width > p.height) o += "\\lndscpsxn";
        if (p.facing) o += "\\margmirsxn";
        if (p.differentFirst) o += "\\titlepg";
        if (s.columns > 1) o += word("cols", s.columns) + word("colsx", twips(s.columnSpace)) + (s.separator ? "\\linebetcol" : "");
        if (s.firstNumber) o += word("pgnstarts", *s.firstNumber) + "\\pgnrestart"; else o += "\\pgncont";
        static const char* numbers[] = {"\\pgndec", "\\pgnlcltr", "\\pgnucltr", "\\pgnlcrm", "\\pgnucrm", "\\pgndbnum"};
        o += numbers[std::clamp(s.numberFormat, 0, 5)];
        if (s.grid > 0) o += word("sectspecifyl\\sectlinegrid", twips(s.grid));
        if (s.writing != Writing::horizontal) { o += "\\vertsect\\stextflow1"; if (s.writing == Writing::verticalLr) r.add(Report::degraded, "verticalLeftToRight"); }
        if (s.writing != Writing::horizontal && usesAutomaticTate(d, s.stories[frameText])) r.add(Report::degraded, "tateChuYoko");
        if (s.balance && s.columns > 1) r.add(Report::degraded, "balancedColumns");
        auto near = [](double a, double b) { return std::fabs(a - b) < 0.05; };
        if (!near(p.headerBottom, std::max(p.headerTop, p.top - 8)) || !near(p.footerTop, std::max(p.footerBottom, p.bottom - 8))) r.add(Report::degraded, "headerHeight");
        if (p.differentFirst && (!near(p.firstTop, p.top) || !near(p.firstBottom, p.bottom) || !near(p.firstHeaderTop, p.headerTop) || !near(p.firstFooterBottom, p.footerBottom))) r.add(Report::degraded, "firstPageMargins");
        o += '\n';
        auto frame = [&](const char* name, std::int32_t f, std::int32_t kind) {        // kind: the page pictures that go there
            const Blocks& b = s.stories[std::size_t(f)];
            std::string shapes;
            for (const PagePicture& x : d.pictures) if (kind && (x.page == -10 || x.page == kind || (x.page == -11 && !differs(s)))) shapes += shape(x);
            if (blank(b) && shapes.empty() && (!n || blank(d.sections[n - 1]->stories[std::size_t(f)]))) return;       // without one, the section before gives its own
            o += "{\\" + std::string(name);
            if (!shapes.empty()) o += "\\pard\\plain" + shapes;
            Counters c;
            blocks(b, 0, c);
            o += "}\n";
        };
        const std::int32_t left = p.differentSides ? frameLeftHeader : frameRightHeader;
        if (facing_) { frame("headerl", left, -12); frame("headerr", frameRightHeader, -11); frame("footerl", p.differentSides ? frameLeftFooter : frameRightFooter, 0); frame("footerr", frameRightFooter, 0); }
        else { frame("header", frameRightHeader, -11); frame("footer", frameRightFooter, 0); }
        if (p.differentFirst) { frame("headerf", frameFirstHeader, 0); frame("footerf", frameFirstFooter, 0); }
        blocks(s.stories[0], 0, bodyCount_, {}, true, n + 1 < d.sections.size() ? "\\sect" : "\\par");
    }
    Counters bodyCount_;
};

}  // namespace

Bytes writeRtf(const Document& d, const WriteOptions& o, Report& r) {
    r.source = "RTF";
    return Writer(d, o, r).run();
}

}  // namespace wr
