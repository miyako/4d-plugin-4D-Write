// A document as DOCX (12.2 of DESIGN.md). The order of the elements is that of the schema of OOXML Transitional.
#include "Docx.h"
#include "Zip.h"
#include "core/Edit.h"
#include "render/Render.h"
#include "typography/Typography.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace wr {
using namespace docx;
namespace {

using K = Object::Kind;
constexpr const char* kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
constexpr const char* kRoot = " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\""
    " xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\" xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\""
    " xmlns:w14=\"http://schemas.microsoft.com/office/word/2010/wordml\" mc:Ignorable=\"w14\"";
constexpr const char* kRelations = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";

std::string whole(double v) { return std::to_string(std::llround(std::clamp(v, -2e9, 2e9))); }
std::string tw(double points) { return whole(std::clamp(points * 20, -31680.0, 31680.0)); }
std::string emu(double points) { return std::to_string(std::llround(std::clamp(points, -1e6, 1e6) * 12700)); }
std::string tag(const char* name, std::string_view value) { return std::string("<w:") + name + " w:val=\"" + xmlEscape(value) + "\"/>"; }
std::string toggle(const char* name, bool on) { return std::string("<w:") + name + (on ? "/>" : " w:val=\"0\"/>"); }
bool blank(const Blocks& b) { if (b.items.size() != 1 || b.items[0].index()) return false; const Paragraph& p = *std::get<0>(b.items[0]); return p.text.empty() && p.props->empty() && p.runs[0].props->empty(); }
bool cjk(const std::string& language) { return language.starts_with("ja") || language.starts_with("zh") || language.starts_with("ko"); }
std::string utc(double local) {                   // as an ISO date; the model keeps local time
    std::int64_t s = std::int64_t(local), day = (s >= 0 ? s : s - 86399) / 86400;
    auto civil = [&](std::int64_t seconds, std::tm& t) {      // days to a date, after Howard Hinnant
        day = (seconds >= 0 ? seconds : seconds - 86399) / 86400;
        std::int64_t rest = seconds - day * 86400, z = day + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        t = {};
        t.tm_mday = int(doy - (153 * mp + 2) / 5 + 1); t.tm_mon = int(mp < 10 ? mp + 2 : mp - 10); t.tm_year = int(yoe + era * 400 + (t.tm_mon <= 1) - 1900);
        t.tm_hour = int(rest / 3600); t.tm_min = int(rest / 60 % 60); t.tm_sec = int(rest % 60); t.tm_isdst = -1;
    };
    std::tm t;
    civil(s, t);
    std::tm u = t;
    if (std::time_t z = std::mktime(&u); z != std::time_t(-1)) civil(std::int64_t(z), t);
    char b[40];
    std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02dZ", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    return b;
}
// What direct formatting has to say so that text which shows as `base` shows as `want`.
Props difference(const Props& want, const Props& base, bool ofParagraph) {
    Props p;
    auto look = [&](int id) {
        if (prop::ofParagraph(id) != ofParagraph || id == prop::style || sameValue(id, want, base) || p.has(id)) return;
        if (auto* i = want.find(id)) { if (id == prop::tabs) p.setTabs(i->tabs); else if (i->s.empty()) p.set(id, i->n); else p.set(id, i->s); }
        else if (id == prop::fontEast || id == prop::fontComplex) p.set(id, want.text(prop::font));
        else if (id == prop::tabs) p.set(id, 0.0);                                  // only clears
        else if (id != prop::languageTag && id != prop::listId) p.set(id, prop::fallback(id));
    };
    for (auto& i : want.items()) look(i.id);
    for (auto& i : base.items()) look(i.id);
    return p;
}

// ---- exact values --------------------------------------------------------------------------------------------------------

std::string linkAttributes(const Link& l) { return attribute("type", std::to_string(l.type)) + attribute("target", l.target) + (l.value ? attribute("value", std::to_string(l.value)) : "") + (l.visited ? attribute("visited", "1") : ""); }
std::string runsXml(const Paragraph& p, const Names& n) {
    std::string runs, links;
    const Link* last = nullptr;
    int count = 0;
    for (const Run& r : p.runs) {
        if (r.link && r.link.get() != last) { ++count; links += "<wr:link" + linkAttributes(*r.link) + "/>"; }
        last = r.link.get();
        runs += "<wr:run" + attribute("length", std::to_string(r.length)) + (r.link ? attribute("link", std::to_string(count)) : "") + (r.ruby ? attribute("ruby", toUtf8(r.ruby->text)) + attribute("align", std::to_string(r.ruby->align)) : "") + '>' + packProps(*r.props, n) + "</wr:run>";
    }
    for (const Bookmark& b : p.bookmarks) runs += "<wr:bookmark" + attribute("name", b.name) + attribute("first", std::to_string(b.first)) + attribute("last", std::to_string(b.last)) + "/>";
    return links + runs;
}
std::string objectsXml(const Paragraph& p) {
    std::string s;
    for (const ObjectPtr& o : p.objects) {
        s += "<wr:object";
        if (o->kind == K::picture) s += attribute("v", pack({o->width, o->height, o->rotation, o->crop[0], o->crop[1], o->crop[2], o->crop[3], double(o->lockAspect)}));
        if (o->kind == K::picture || o->kind == K::pageNumber || o->kind == K::pageCount || o->kind == K::dateTime || o->kind == K::toc) s += attribute("formats", pack({double(o->numberFormat), double(o->dateFormat), double(o->timeFormat)})) + attribute("format", o->format) + attribute("alt", o->alt) + attribute("cached", o->cached);
        s += "/>";
    }
    return s;
}
std::string tableXml(const Table& t) {
    std::string s = attribute("columns", pack(t.columns)) + attribute("v", pack({double(t.headerRows), double(t.align), double(t.splitRows), t.indent})) + attribute("title", t.title) + attribute("description", t.description) + attribute("style", t.style) + '>';
    for (const Row& r : t.rows) {
        s += "<wr:row" + attribute("v", pack({r.height, double(r.rule)})) + '>';
        for (const Cell& c : r.cells) if (!c.covered) s += "<wr:cell" + attribute("v", pack({double(c.vertical), double(c.shading), double(c.borderColor), c.border, c.margins[0], c.margins[1], c.margins[2], c.margins[3]})) + "/>";
        s += "</wr:row>";
    }
    return s;
}
std::string listXml(const List& l) { std::string s; for (const ListLevel& k : l.levels) s += "<wr:level" + attribute("v", pack({double(k.format), double(k.start), k.indent, k.hanging})) + attribute("text", toUtf8(k.text)) + "/>"; return s; }
std::string settingsXml(const Settings& s, const Info& i) { return attribute("v", pack({double(s.firstPage), s.defaultTab, double(s.language), i.created, i.modified})); }

struct Recorder : Exact {                         // compares what is read back with the document
    const Document& d;
    Names names;                                  // from the model to the file
    std::map<std::string, const Paragraph*> paragraphs;
    std::map<std::string, const Table*> tables;
    std::map<std::string, const Section*> sections;
    std::map<std::string, const Style*> styles;   // by the name written
    std::map<std::string, const List*> lists;     // by nsid
    std::map<std::string, std::pair<const PagePicture*, std::string>> pictures;     // with the paragraph that holds it; "" in a header
    std::map<std::string, std::string> pictureXml;
    std::string xml;
    explicit Recorder(const Document& doc) : d(doc) {}

    void paragraph(const std::string& key, Paragraph& read, const Names& n) override {
        auto i = paragraphs.find(key);
        if (i == paragraphs.end()) return;
        Paragraph want = *i->second;
        normalize(want);
        std::string head, body, a = packProps(*read.props, n), b = packProps(*want.props, names);
        if (a != b) { head += attribute("look", markOf(*read.props, n)); body += "<wr:props>" + b + "</wr:props>"; }
        bool same = read.text == want.text && read.objects.size() == want.objects.size();
        for (std::size_t k = 0; same && k < want.objects.size(); ++k) same = read.objects[k]->kind == want.objects[k]->kind;
        if (same) {
            if (a = runsXml(read, n), b = runsXml(want, names); a != b) { head += attribute("runs", markOfRuns(read, n)); body += b; }
            if (a = objectsXml(read), b = objectsXml(want); a != b) { head += attribute("objects", markOfObjects(read)); body += b; }
        }
        if (!head.empty()) xml += "<wr:paragraph" + attribute("id", key) + head + '>' + body + "</wr:paragraph>\n";
    }
    void table(const std::string& key, Table& read) override {
        auto i = tables.find(key);
        if (i == tables.end() || i->second->rows.size() != read.rows.size() || i->second->columns.size() != read.columns.size()) return;
        if (std::string b = tableXml(*i->second); tableXml(read) != b) xml += "<wr:table" + attribute("id", key) + attribute("seen", markOf(read)) + b + "</wr:table>\n";
    }
    void section(const std::string& key, Section& read) override {
        auto i = sections.find(key);
        if (i == sections.end()) return;
        auto want = sectionNumbers(*i->second);
        if (want != sectionNumbers(read)) xml += "<wr:section" + attribute("id", key) + attribute("seen", markOf(read)) + attribute("v", pack(want)) + "/>\n";
    }
    void style(const std::string& name, Style& read, const Names& n) override {
        auto i = styles.find(name);
        if (i == styles.end()) return;
        const Style& s = *i->second;
        std::string b = packProps(s.props, names);
        bool same = packProps(read.props, n) == b;
        if (same && read.name == s.name && s.shortcut.empty() && read.reserved == s.reserved) return;
        xml += "<wr:style" + attribute("name", name) + (s.name != name ? attribute("original", s.name) : "") + (s.shortcut.empty() ? "" : attribute("shortcut", s.shortcut)) + attribute("reserved", s.reserved ? "1" : "0") + (same ? "/>\n" : attribute("seen", markOf(read.props, n)) + '>' + b + "</wr:style>\n");
    }
    void list(const std::string& key, List& read) override {
        auto i = lists.find(key);
        if (i == lists.end()) return;
        bool same = i->second->levels == read.levels;
        xml += "<wr:list" + attribute("id", key) + (same ? "/>\n" : attribute("seen", markOf(read)) + '>' + listXml(*i->second) + "</wr:list>\n");
    }
    bool keepsList(const std::string& key) override { return lists.count(key) != 0; }
    void settings(Document& read, const Names& n) override {
        const Settings& s = d.settings;
        std::string a = settingsXml(read.settings, read.info), b = settingsXml(s, d.info), p = packProps(s.defaults, names);
        bool same = a == b && packProps(read.settings.defaults, n) == p;
        xml += "<wr:settings" + attribute("always", pack({double(s.unit), double(s.widow), double(s.oppositePages), double(s.rightFirst), double(s.locked), double(s.linkColor), double(s.visitedColor), double(s.pageOrder)}));
        xml += same ? "/>\n" : attribute("seen", markOf(read.settings, read.info)) + b + '>' + p + "</wr:settings>\n";
        for (const std::string& f : d.fonts) xml += "<wr:font" + attribute("name", f) + "/>";
        xml += '\n';
    }
    bool picture(const std::string& name, const std::string& anchor, PagePicture& read) override {
        auto i = pictures.find(name);
        if (i == pictures.end()) return true;
        const PagePicture& p = *i->second.first;
        pictureXml[name] = "<wr:pagePicture" + attribute("name", name) + attribute("anchor", anchor) + attribute("seen", markOf(read)) + attribute("alt", p.alt) + attribute("v", pack({double(p.page), double(p.behind), p.x, p.y, p.width, p.height, p.rotation, p.crop[0], p.crop[1], p.crop[2], p.crop[3], double(p.mode), double(p.wrap), double(p.lockAspect)})) + "/>\n";
        return true;
    }
};

// ---- the package -----------------------------------------------------------------------------------------------------------

struct Part {
    std::string path, xml;
    struct Rel { std::string type, target; bool external; };
    std::vector<Rel> rels;
    std::string relation(const std::string& type, const std::string& target, bool external = false) {
        std::size_t i = 0;
        while (i < rels.size() && !(rels[i].target == target && rels[i].type == type)) ++i;
        if (i == rels.size()) rels.push_back({type, target, external});
        return "rId" + std::to_string(i + 1);
    }
    std::string relsXml() const {
        std::string s = std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
        for (std::size_t i = 0; i < rels.size(); ++i) s += "<Relationship" + attribute("Id", "rId" + std::to_string(i + 1)) + attribute("Type", rels[i].type.starts_with("http") ? rels[i].type : kRelations + rels[i].type) + attribute("Target", rels[i].target) + (rels[i].external ? " TargetMode=\"External\"/>" : "/>");
        return s + "</Relationships>";
    }
};
struct Media { std::string target, vector, hash; };           // the picture and, for SVG, the original
struct Numbering { int abstract = 0, current = 0; std::vector<ListLevel> levels; };

class Writer {
public:
    Writer(const Document& doc, const WriteOptions& options, Report& report) : d(doc), o(options), r(report), recorder(doc) {}
    Bytes write();
private:
    const Document& d;
    const WriteOptions& o;
    Report& r;
    Recorder recorder;
    std::map<std::string, std::string> parts;
    std::vector<std::pair<std::string, std::string>> types;       // of the parts
    std::map<std::string, Media> media;
    std::map<std::string, Bytes> files;           // their bytes, by path
    std::map<std::string, std::string> assetOf;   // by path
    std::map<std::string, Definition> definitions;
    std::string definitionXml, notes, abstracts, nums;
    std::map<std::string, std::string> styleNames, bookmarkNames;
    std::set<std::string> characterStyles;
    std::map<std::string, Numbering> numbering;   // by the list's ID, or "bullet n"
    std::map<const Paragraph*, std::vector<std::pair<std::int32_t, const PagePicture*>>> anchors;
    std::map<const PagePicture*, std::string> pictureNames;
    std::vector<const PagePicture*> everywhere;   // pictures that repeat
    Part document{"word/document.xml", {}, {}}, footnotes{"word/footnotes.xml", {}, {}};
    Props base;                                   // the defaults, with what applies to the whole document
    bool evenAndOdd = false, inNote = false, inHeader = false;
    int paragraphs = 0, notesCount = 0, numCount = 0, abstractCount = 0, bookmarks = 0, drawings = 0, headers = 0, tate = 0;

    void lost(const char* kind, bool really = true) { if (really) r.add(Report::degraded, kind); }
    std::string nextKey() { char b[16]; std::snprintf(b, sizeof b, "%08X", 0x10000000u + unsigned(++paragraphs)); return b; }

    const Media* mediaOf(const std::string& hash) {
        if (auto i = media.find(hash); i != media.end()) return i->second.target.empty() ? nullptr : &i->second;
        Media& m = media[hash];
        auto a = d.assets.find(hash);
        if (a == d.assets.end()) return nullptr;
        const std::string& mime = a->second->mime;
        std::string stem = "media/image" + std::to_string(media.size());
        auto store = [&](const char* extension, Bytes b) { std::string t = stem + extension; assetOf["word/" + t] = hash; files["word/" + t] = std::move(b); return t; };
        const char* known = mime == "image/png" ? ".png" : mime == "image/jpeg" ? ".jpeg" : mime == "image/gif" ? ".gif" : nullptr;
        if (known) m.target = store(known, a->second->bytes);
        else {                                    // Word shows none of these: a PNG in its place
            Bytes png = rasterize(*a->second, mime == "application/pdf" ? 300.0 / 72 : 3);
            if (png.empty()) return nullptr;
            m.target = store(".png", std::move(png));
            if (mime == "image/svg+xml") m.vector = store(".svg", a->second->bytes);
            else r.converted(mime == "application/pdf" ? "PDF" : mime == "image/webp" ? "WebP" : mime, "PNG");
        }
        return &m;
    }

    // ---- properties ----------------------------------------------------------------------------------------------------------
    static bool any(const Props& p, std::initializer_list<int> ids) { for (int i : ids) if (p.has(i)) return true; return false; }
    // write: what must be said; all: the whole look, for elements that say several things at once. count: tell what Word cannot show.
    std::string characters(const Props& write, const Props& all, const std::string& style, bool count) {
        std::string s;
        auto flag = [&](int id, const char* name, const char* complex = nullptr) { if (write.has(id)) { s += toggle(name, write.get(id) != 0); if (complex) s += toggle(complex, write.get(id) != 0); } };
        if (!style.empty()) s += tag("rStyle", style);
        if (any(write, {prop::font, prop::fontEast, prop::fontComplex})) {
            std::string f = xmlEscape(all.text(prop::font)), e = xmlEscape(all.text(prop::fontEast)), c = xmlEscape(all.text(prop::fontComplex));
            if (f.empty()) f = "Arial";
            s += "<w:rFonts w:ascii=\"" + f + "\" w:hAnsi=\"" + f + "\" w:eastAsia=\"" + (e.empty() ? f : e) + "\" w:cs=\"" + (c.empty() ? f : c) + "\"/>";
        }
        flag(prop::bold, "b", "bCs");
        flag(prop::italic, "i", "iCs");
        if (write.has(prop::caps)) s += toggle("caps", write.get(prop::caps) == 1) + toggle("smallCaps", write.get(prop::caps) == 2);
        flag(prop::strike, "strike");
        flag(prop::shadow, "shadow");
        if (write.has(prop::color)) s += tag("color", colorHex(write.get(prop::color)));
        if (write.has(prop::spacing)) s += tag("spacing", tw(write.get(prop::spacing)));
        if (write.has(prop::kerning)) s += tag("kern", write.get(prop::kerning) != 0 ? "2" : "0");
        if (write.has(prop::size)) { std::string z = whole(std::clamp(write.get(prop::size) * 2, 2.0, 3276.0)); s += tag("sz", z) + tag("szCs", z); }
        double back = all.get(prop::backColor);
        const std::int32_t high = std::int32_t(all.get(prop::highlight));
        const char* name = highlightName(high);
        if (write.has(prop::highlight)) {
            if (high < 0) s += tag("highlight", "none"); else if (name) s += tag("highlight", name); else if (back >= 0) lost("highlightColor", count);
        }
        if (any(write, {prop::underline, prop::underlineColor})) {
            static const char* const kinds[] = {"none", "single", "words", "double", "dash"};
            s += "<w:u w:val=\"" + std::string(kinds[std::clamp(int(all.get(prop::underline)), 0, 4)]) + '"' + (all.get(prop::underlineColor) >= 0 ? " w:color=\"" + colorHex(all.get(prop::underlineColor)) + '"' : "") + "/>";
        }
        if (any(write, {prop::backColor, prop::highlight}) && (write.has(prop::backColor) || !name)) {
            if (back < 0 && high >= 0 && !name) back = high;                       // the marker takes any colour only as a background
            if (back >= 0 || write.has(prop::backColor)) s += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + colorHex(back) + "\"/>";
        }
        if (write.has(prop::script)) { double v = write.get(prop::script); s += tag("vertAlign", v == 1 ? "superscript" : v == 2 ? "subscript" : "baseline"); }
        if (write.has(prop::emphasis)) { static const char* const marks[] = {"none", "comma", "dot", "circle"}; s += tag("em", marks[std::clamp(int(write.get(prop::emphasis)), 0, 3)]); }
        std::string language = write.text(prop::languageTag);
        if (language.empty() && write.has(prop::language) && !all.has(prop::languageTag)) language = languageTagOf(std::int32_t(write.get(prop::language)));
        if (!language.empty()) s += "<w:lang w:val=\"" + xmlEscape(language) + '"' + (cjk(language) ? " w:eastAsia=\"" + xmlEscape(language) + '"' : "") + "/>";
        if (write.has(prop::tateChuYoko) && write.get(prop::tateChuYoko) != 2) s += "<w:eastAsianLayout w:id=\"" + std::to_string(++tate) + "\" w:vert=\"" + (write.get(prop::tateChuYoko) == 1 ? "1" : "0") + "\"/>";
        if (write.has(prop::ligatures)) s += std::string("<w14:ligatures w14:val=\"") + (write.get(prop::ligatures) != 0 ? "standard" : "none") + "\"/>";
        if (count) {
            lost("strikethroughColor", all.get(prop::strike) != 0 && all.get(prop::strikeColor) >= 0);
            lost("shadowColor", all.get(prop::shadow) != 0 && all.get(prop::shadowColor) >= 0);
            lost("transparency", all.get(prop::colorAlpha) < 1);
            lost("textOrientation", all.get(prop::orientation) != 0);
            lost("tateChuYoko", all.has(prop::tateChuYoko) && all.get(prop::tateChuYoko) == 2);
            lost("underline", all.get(prop::underline) == 4);
        }
        return s.empty() ? s : "<w:rPr>" + s + "</w:rPr>";
    }
    std::string tabs(const std::vector<Tab>& want, const std::vector<Tab>& had) {
        static const char* const align[] = {"", "left", "center", "right", "decimal", "bar"};
        std::vector<std::pair<long long, std::string>> v;
        for (const Tab& t : had) if (std::none_of(want.begin(), want.end(), [&](const Tab& x) { return tw(x.at) == tw(t.at); })) v.push_back({std::llround(t.at * 20), "<w:tab w:val=\"clear\" w:pos=\"" + tw(t.at) + "\"/>"});
        for (const Tab& t : want) {
            char16_t c = t.leader.empty() ? 0 : t.leader[0];
            const char* leader = !c ? nullptr : c == '.' || c == 0x2026 ? "dot" : c == '-' ? "hyphen" : c == '_' ? "underscore" : c == 0xB7 || c == 0x30FB ? "middleDot" : "dot";
            lost("tabLeader", c && c != '.' && c != '-' && c != '_' && c != 0xB7);
            v.push_back({std::llround(t.at * 20), "<w:tab w:val=\"" + std::string(align[std::clamp(t.align, 1, 5)]) + '"' + (leader ? std::string(" w:leader=\"") + leader + '"' : "") + " w:pos=\"" + tw(t.at) + "\"/>"});
        }
        std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first < b.first; });
        std::string s;
        for (auto& [at, x] : v) s += x;
        return s.empty() ? s : "<w:tabs>" + s + "</w:tabs>";
    }
    // Both looks are as in the file: left and right are the start and the end of the line.
    std::string paragraphs_(const Props& write, const Props& all, const std::vector<Tab>& had, const std::string& style, const std::string& number, const std::string& mark, const std::string& section) {
        std::string s;
        auto flag = [&](int id, const char* name) { if (write.has(id)) s += toggle(name, write.get(id) != 0); };
        if (!style.empty()) s += tag("pStyle", style);
        flag(prop::keepNext, "keepNext");
        flag(prop::keepLines, "keepLines");
        flag(prop::pageBreakBefore, "pageBreakBefore");
        flag(prop::widow, "widowControl");
        s += number;
        if (any(write, {prop::borderColor, prop::borderStyle, prop::borderLeft, prop::borderRight, prop::borderInTop, prop::borderInBottom, prop::borderSpace, prop::borderTop, prop::borderBottom})) {
            const Line& l = kLines[std::clamp(int(all.get(prop::borderStyle)), 0, 11)];
            std::string look = "w:val=\"" + std::string(l.name) + "\" w:sz=\"" + std::to_string(l.eighths) + "\" w:space=\"" + whole(std::clamp(all.get(prop::borderSpace), 0.0, 31.0)) + "\" w:color=\"" + colorHex(all.get(prop::borderColor)) + "\"/>";
            bool top = all.get(prop::borderTop) != 0 || all.get(prop::borderInTop) != 0, bottom = all.get(prop::borderBottom) != 0 || all.get(prop::borderInBottom) != 0;
            auto side = [&](const char* name, bool has) { return std::string("<w:") + name + ' ' + (has ? look : "w:val=\"nil\"/>"); };
            s += "<w:pBdr>" + side("top", top) + side("left", all.get(prop::borderLeft) != 0) + side("bottom", bottom) + side("right", all.get(prop::borderRight) != 0) + side("between", top || bottom) + "</w:pBdr>";
        }
        if (write.has(prop::borderBack)) s += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + colorHex(write.get(prop::borderBack)) + "\"/>";
        if (write.has(prop::tabs)) s += tabs(all.tabs(), had);
        flag(prop::rtl, "bidi");
        bool line = any(write, {prop::lineSpacing, prop::spacingRule});
        if (line || any(write, {prop::spaceBefore, prop::spaceAfter})) {
            s += "<w:spacing";
            if (write.has(prop::spaceBefore)) s += attribute("w:before", tw(std::max(0.0, write.get(prop::spaceBefore))));
            if (write.has(prop::spaceAfter)) s += attribute("w:after", tw(std::max(0.0, write.get(prop::spaceAfter))));
            if (line) { int rule = int(all.get(prop::spacingRule)); double v = all.get(prop::lineSpacing); s += attribute("w:line", rule ? tw(v) : whole(std::clamp(v, 0.06, 132.0) * 240)) + attribute("w:lineRule", rule == 2 ? "exact" : rule == 1 ? "atLeast" : "auto"); }
            s += "/>";
        }
        if (any(write, {prop::left, prop::right, prop::indent})) {
            double i = all.get(prop::indent);
            s += "<w:ind" + attribute("w:left", tw(all.get(prop::left))) + attribute("w:right", tw(all.get(prop::right))) + (i < 0 ? attribute("w:hanging", tw(-i)) : attribute("w:firstLine", tw(i))) + "/>";
        }
        if (write.has(prop::align)) { static const char* const a[] = {"left", "center", "right", "both"}; s += tag("jc", a[std::clamp(int(write.get(prop::align)), 0, 3)]); }
        if (write.has(prop::outline)) { int v = int(write.get(prop::outline)); s += tag("outlineLvl", std::to_string(v > 0 ? v - 1 : 9)); }
        s += mark + section;
        return s.empty() ? s : "<w:pPr>" + s + "</w:pPr>";
    }

    // ---- text -------------------------------------------------------------------------------------------------------------------
    static std::string text(const std::u16string& t, const std::string& look) {
        std::string s, run;
        std::u16string words;
        auto flush = [&] { if (!words.empty()) run += "<w:t xml:space=\"preserve\">" + xmlEscape(toUtf8(words)) + "</w:t>"; words.clear(); };
        for (char16_t c : t) {
            const char* e = c == '\t' ? "<w:tab/>" : c == kLineBreak || c == '\r' ? "<w:br/>" : c == kPageBreak ? "<w:br w:type=\"page\"/>" : c == kColumnBreak ? "<w:br w:type=\"column\"/>" : c == kSoftHyphen ? "<w:softHyphen/>" : nullptr;
            if (e) { flush(); run += e; } else if (c >= 0x20 && c != kObject) words += c;
        }
        flush();
        return run.empty() ? run : "<w:r>" + look + run + "</w:r>";
    }
    std::string drawing(Part& part, const std::string& asset, double width, double height, double rotation, const std::array<double, 4>& crop, const std::string& alt, bool lock, const PagePicture* page) {
        const Media* m = mediaOf(asset);
        if (!m) { r.add(Report::stripped, "picture"); return {}; }
        std::string id = std::to_string(++drawings), name = page ? pictureNames[page] : "Picture " + id, x;
        x = "<wp:extent" + attribute("cx", emu(std::max(0.0, width))) + attribute("cy", emu(std::max(0.0, height))) + "/><wp:effectExtent l=\"0\" t=\"0\" r=\"0\" b=\"0\"/>";
        if (page) {
            static const char* const wraps[] = {"<wp:wrapNone/>", "<wp:wrapSquare wrapText=\"bothSides\"/>", "<wp:wrapTight wrapText=\"bothSides\"><wp:wrapPolygon edited=\"0\"><wp:start x=\"0\" y=\"0\"/><wp:lineTo x=\"0\" y=\"21600\"/><wp:lineTo x=\"21600\" y=\"21600\"/><wp:lineTo x=\"21600\" y=\"0\"/><wp:lineTo x=\"0\" y=\"0\"/></wp:wrapPolygon></wp:wrapTight>", "<wp:wrapTopAndBottom/>"};
            x += wraps[std::clamp(page->wrap, 0, 3)];
        }
        x += "<wp:docPr" + attribute("id", id) + attribute("name", name) + (alt.empty() ? "" : attribute("descr", alt)) + "/><wp:cNvGraphicFramePr>" + (lock ? "<a:graphicFrameLocks noChangeAspect=\"1\"/>" : "") + "</wp:cNvGraphicFramePr>";
        x += "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic><pic:nvPicPr><pic:cNvPr" + attribute("id", id) + attribute("name", name) + "/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip" + attribute("r:embed", part.relation("image", m->target));
        if (m->vector.empty()) x += "/>";
        else x += "><a:extLst><a:ext uri=\"{96DAC541-7B7A-43D3-8B79-37D633B846F1}\"><asvg:svgBlip xmlns:asvg=\"http://schemas.microsoft.com/office/drawing/2016/SVG/main\"" + attribute("r:embed", part.relation("image", m->vector)) + "/></a:ext></a:extLst></a:blip>";
        auto parts_ = [](double v) { return whole(v * 100000); };
        if (crop != std::array<double, 4>{}) x += "<a:srcRect" + attribute("l", parts_(crop[3])) + attribute("t", parts_(crop[0])) + attribute("r", parts_(crop[1])) + attribute("b", parts_(crop[2])) + "/>";
        x += page && page->mode == 2 ? "<a:tile/>" : "<a:stretch><a:fillRect/></a:stretch>";
        double turn = std::fmod(rotation, 360);
        x += "</pic:blipFill><pic:spPr><a:xfrm" + (turn != 0 ? attribute("rot", whole(turn * 60000)) : "") + "><a:off x=\"0\" y=\"0\"/><a:ext" + attribute("cx", emu(std::max(0.0, width))) + attribute("cy", emu(std::max(0.0, height))) + "/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic>";
        if (!page) return "<w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">" + x + "</wp:inline></w:drawing>";
        return "<w:drawing><wp:anchor distT=\"0\" distB=\"0\" distL=\"76200\" distR=\"76200\" simplePos=\"0\"" + attribute("relativeHeight", std::to_string(1000 + drawings)) + attribute("behindDoc", page->behind ? "1" : "0") + " locked=\"0\" layoutInCell=\"0\" allowOverlap=\"1\"><wp:simplePos x=\"0\" y=\"0\"/><wp:positionH relativeFrom=\"page\"><wp:posOffset>" +
            shownX + "</wp:posOffset></wp:positionH><wp:positionV relativeFrom=\"page\"><wp:posOffset>" + shownY + "</wp:posOffset></wp:positionV>" + x + "</wp:anchor></w:drawing>";
    }
    std::string shownX, shownY;
    std::string pagePicture(Part& part, const PagePicture& p) {
        double x = p.x, y = p.y, w = p.width, h = p.height;
        std::array<double, 4> crop = p.crop;
        auto a = d.assets.find(p.asset);
        if (a != d.assets.end() && p.mode != 3) { // the box and what is shown in it are one in Word
            double nw = std::max(1.0, a->second->width), nh = std::max(1.0, a->second->height);
            crop = {};
            if (p.mode >= 4) {
                double f = std::min(w / nw, h / nh);
                if (p.mode == 5) { x += (w - nw * f) / 2; y += (h - nh * f) / 2; }
                w = nw * f; h = nh * f;
            } else if (p.mode < 2) {
                double cx = std::max(0.0, 1 - w / nw), cy = std::max(0.0, 1 - h / nh);
                if (p.mode == 1) { crop = {cy / 2, cx / 2, cy / 2, cx / 2}; x += std::max(0.0, w - nw) / 2; y += std::max(0.0, h - nh) / 2; } else crop = {0, cx, cy, 0};
                w = std::min(w, nw); h = std::min(h, nh);
            }
        }
        shownX = emu(x); shownY = emu(y);
        std::string s = drawing(part, p.asset, w, h, p.rotation, crop, p.alt, p.lockAspect, &p);
        return s.empty() ? s : "<w:r>" + s + "</w:r>";
    }
    std::string control(const std::string& tagName, const std::string& alias, const std::string& content) {
        return "<w:sdt><w:sdtPr>" + (alias.empty() ? "" : tag("alias", alias.substr(0, 60))) + tag("tag", tagName) + "<w:id w:val=\"" + std::to_string(710000000 + int(definitions.size())) + "\"/></w:sdtPr><w:sdtContent>" + (content.empty() ? "<w:r><w:t></w:t></w:r>" : content) + "</w:sdtContent></w:sdt>";
    }
    std::string object(const Object& x, const std::string& look, Part& part) {
        std::string shown = shownValue(x, o);
        std::u16string words = toUtf16(shown);
        auto simple = [&](const std::string& code) { return "<w:fldSimple w:instr=\" " + xmlEscape(code) + " \">" + text(words, look) + "</w:fldSimple>"; };
        static const char* const formats[] = {"", " \\* alphabetic", " \\* ALPHABETIC", " \\* roman", " \\* ROMAN", " \\* DBNUM2"};
        switch (x.kind) {
            case K::pageNumber: return simple(std::string("PAGE") + formats[std::clamp(x.numberFormat, 0, 5)]);
            case K::pageCount: return simple(std::string("NUMPAGES") + formats[std::clamp(x.numberFormat, 0, 5)]);
            case K::dateTime: return simple("DATE \\@ \"" + datePicture(x.dateFormat, x.timeFormat, d.settings.language) + '"');
            case K::toc: {
                auto mark = [&](const char* type) { return "<w:r>" + look + "<w:fldChar w:fldCharType=\"" + type + "\"/></w:r>"; };
                return mark("begin") + "<w:r>" + look + "<w:instrText xml:space=\"preserve\"> TOC \\o \"1-9\" \\h \\z \\u </w:instrText></w:r>" + mark("separate") + text(words, look) + mark("end");
            }
            case K::picture: { std::string s = drawing(part, x.asset, x.width, x.height, x.rotation, x.crop, x.alt, x.lockAspect, nullptr); return s.empty() ? s : "<w:r>" + look + s + "</w:r>"; }
            case K::footnote: {
                if (inNote || inHeader || !x.note) { r.add(Report::stripped, "footnote"); return {}; }
                std::string id = std::to_string(++notesCount), body;
                inNote = true;
                noteMark = true;
                blocks(*x.note, footnotes, body, "");
                inNote = false;
                notes += "<w:footnote w:id=\"" + id + "\">" + body + "</w:footnote>";
                std::string raised = look.empty() ? "<w:rPr></w:rPr>" : look;
                if (std::size_t v = raised.find("<w:vertAlign"); v != raised.npos) raised.erase(v, raised.find("/>", v) + 2 - v);
                std::size_t at = raised.size() - 8;                                    // vertAlign goes before these
                for (const char* later : {"<w:rtl", "<w:em ", "<w:lang", "<w:eastAsianLayout", "<w14:"}) at = std::min(at, raised.find(later));
                raised.insert(at, "<w:vertAlign w:val=\"superscript\"/>");
                return "<w:r>" + raised + "<w:footnoteReference w:id=\"" + id + "\"/></w:r>";
            }
            default: {                            // field, expression, HTML and RTF code: defined in the 4D part
                std::string key = "wr:" + std::to_string(definitions.size() + 1);
                Definition& e = definitions[key];
                e.object = x;
                e.shown = shown;
                static const char* const kinds[] = {"field", "expression", "", "", "", "html", "rtf"};
                definitionXml += "<wr:reference" + attribute("tag", key) + attribute("kind", kinds[int(x.kind)]);
                if (x.kind == K::field) definitionXml += attribute("table", std::to_string(x.table)) + attribute("field", std::to_string(x.field)) + attribute("tableName", x.tableName) + attribute("fieldName", x.fieldName);
                definitionXml += attribute("source", x.source) + attribute("format", x.format) + attribute("formats", pack({double(x.dateFormat), double(x.timeFormat), double(x.numberFormat)})) + attribute("cached", x.cached) + (shown != x.cached ? attribute("shown", shown) : "") + "/>\n";
                return control(key, x.kind == K::field ? "[" + x.tableName + "]" + x.fieldName : x.kind == K::expression ? "4D expression" : x.kind == K::html ? "HTML" : "RTF", text(words, look));
            }
        }
    }
    bool noteMark = false;                        // the next paragraph starts with the mark of the footnote

    // The look of a run: direct formatting only where styles do not give it already.
    std::string runLook(const Paragraph& p, const Props* style, const Run& run, bool count) {
        std::string id = run.props->text(prop::style);
        const Style* c = id.empty() || !characterStyles.count(id) ? nullptr : d.style(id);
        Props want = base;
        want.merge(*p.props).merge(*run.props);
        want.unset(prop::style);
        bool linked = false;
        if (run.link && run.link->type != 3 && (want.get(prop::linkLook) != 0 || !run.props->has(prop::linkLook))) {
            std::int32_t color = run.link->visited || want.get(prop::linkLook) == 2 ? d.settings.visitedColor : d.settings.linkColor;
            linked = !c && want.get(prop::color) < 0 && want.get(prop::underline) == 0 && color == d.settings.linkColor;
            if (!linked) { if (want.get(prop::color) < 0) want.set(prop::color, color); if (want.get(prop::underline) == 0) want.set(prop::underline, 1); }
        }
        return characters(difference(want, styleLook(base, nullptr, style, c ? &c->props : nullptr), false), want, c ? id : linked ? "WrHyperlink" : "", count);
    }
    Numbering& numberingOf(const std::string& key, const std::vector<ListLevel>& levels) {
        auto [i, isNew] = numbering.try_emplace(key);
        Numbering& n = i->second;
        if (!isNew) return n;
        n.levels = levels;
        n.abstract = abstractCount++;
        std::string sign = fnv(key + std::to_string(n.abstract)).substr(0, 8);
        for (char& c : sign) c = char(std::toupper(static_cast<unsigned char>(c)));
        abstracts += "<w:abstractNum w:abstractNumId=\"" + std::to_string(n.abstract) + "\">" + tag("nsid", sign) + tag("multiLevelType", levels.size() > 1 ? "multilevel" : "singleLevel");
        for (std::size_t l = 0; l < levels.size() && l < 9; ++l) {
            const ListLevel& v = levels[l];
            abstracts += "<w:lvl w:ilvl=\"" + std::to_string(l) + "\">" + tag("start", std::to_string(std::max(0, v.start))) + tag("numFmt", kNumbering[std::clamp(v.format, 0, 6)]) + tag("lvlText", toUtf8(v.text)) + "<w:lvlJc w:val=\"left\"/><w:pPr><w:ind" + attribute("w:left", tw(v.indent + v.hanging)) + (v.hanging >= 0 ? attribute("w:hanging", tw(v.hanging)) : attribute("w:firstLine", tw(-v.hanging))) + "/></w:pPr></w:lvl>";
        }
        abstracts += "</w:abstractNum>";
        if (!key.starts_with("bullet ")) recorder.lists["l" + sign] = d.list(key.substr(5));
        listNames[key] = "l" + sign;
        n.current = newNum(n, -1, 0);
        return n;
    }
    std::map<std::string, std::string> listNames;
    int newNum(const Numbering& n, int level, int start) {
        nums += "<w:num w:numId=\"" + std::to_string(++numCount) + "\">" + "<w:abstractNumId w:val=\"" + std::to_string(n.abstract) + "\"/>";
        if (level >= 0) nums += "<w:lvlOverride w:ilvl=\"" + std::to_string(level) + "\">" + tag("startOverride", std::to_string(std::max(0, start))) + "</w:lvlOverride>";
        nums += "</w:num>";
        return numCount;
    }
    void paragraph(const Paragraph& p, Part& part, std::string& out, const std::string& section, const std::vector<const PagePicture*>& pictures = {}) {
        std::string key = nextKey();
        recorder.paragraphs[key] = &p;
        std::string id = p.props->text(prop::style);
        const Style* style = id.empty() ? nullptr : d.style(id);
        if (style && (!style->paragraph || !styleNames.count(id))) style = nullptr;
        const Style* seen = style ? style : d.style("Normal");
        const Props* sheet = seen ? &seen->props : nullptr;

        Props want = base;
        want.merge(*p.props).unset(prop::style);
        if (!d.settings.widow) want.set(prop::widow, 0);
        std::string number;
        const List* list = d.list(want.text(prop::listId));
        std::int32_t bullet = std::int32_t(want.get(prop::bullet));
        Numbering* n = nullptr;
        std::size_t level = 0;
        if (list && !list->levels.empty()) {
            n = &numberingOf("list " + list->id, list->levels);
            level = std::min<std::size_t>(std::size_t(std::clamp(want.get(prop::listLevel) - 1, 0.0, 8.0)), n->levels.size() - 1);
            if (want.get(prop::listRestart) != 0) n->current = newNum(*n, int(level), n->levels[level].start);
        } else if (bullet) {
            std::u16string sign = toUtf16([&] { std::string u; appendUtf8(u, std::uint32_t(bulletCharacter(bullet))); return u; }());
            n = &numberingOf("bullet " + std::to_string(bullet), {{0, sign, 1, 0, 18}});
            if (want.get(prop::indent) >= 0) want.set(prop::left, want.get(prop::left) + 18).set(prop::indent, want.get(prop::indent) - 18);
        }
        Props from = turned(styleLook(base, nullptr, sheet, nullptr));
        if (n) {
            const ListLevel& l = n->levels[level];
            if (list) { if (!want.has(prop::left)) want.set(prop::left, l.indent + l.hanging); if (!want.has(prop::indent)) want.set(prop::indent, -l.hanging); }
            from.set(prop::left, l.indent + l.hanging).set(prop::indent, -l.hanging);
            number = "<w:numPr><w:ilvl w:val=\"" + std::to_string(level) + "\"/><w:numId w:val=\"" + std::to_string(n->current) + "\"/></w:numPr>";
        }
        want = turned(std::move(want));
        const Run& markRun = p.text.empty() || n ? p.runs.front() : p.runs.back();
        std::string mark = runLook(p, sheet, Run{0, markRun.props, nullptr, nullptr}, false);
        lost("borderStyle", want.get(prop::borderStyle) >= 7 && want.get(prop::borderStyle) <= 9);
        out += "<w:p w14:paraId=\"" + key + "\" w14:textId=\"77777777\">" + paragraphs_(difference(want, from, true), want, from.tabs(), style ? id : "", number, mark, section);
        if (noteMark) { noteMark = false; out += "<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteRef/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>"; }
        for (const PagePicture* q : pictures) { out += pagePicture(part, *q); recorder.pictures[pictureNames[q]] = {q, ""}; }

        // Bookmarks may start and end inside runs; a content control or a link holds whole runs.
        struct Event { std::int32_t at; bool start; std::string xml; };
        std::vector<Event> events;
        for (const Bookmark& b : p.bookmarks) {
            std::string number_ = std::to_string(bookmarks++);
            events.push_back({std::clamp(b.first, 0, p.length()), true, "<w:bookmarkStart w:id=\"" + number_ + "\"" + attribute("w:name", bookmarkNames[b.name]) + "/>"});
            events.push_back({std::clamp(b.last, 0, p.length()), false, "<w:bookmarkEnd w:id=\"" + number_ + "\"/>"});
        }
        if (auto a = anchors.find(&p); a != anchors.end()) for (auto& [at, q] : a->second) {
            events.push_back({std::clamp(at, 0, p.length()), true, pagePicture(part, *q)});
            recorder.pictures[pictureNames[q]] = {q, key};
        }
        for (Event& e : events) if (e.at > 0 && e.at < p.length() && p.text[std::size_t(e.at)] >= 0xDC00 && p.text[std::size_t(e.at)] < 0xE000) --e.at;       // never inside a character
        std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.at < b.at; });
        std::size_t event = 0, object_ = 0;
        std::int32_t at = 0;
        for (std::size_t k = 0; k < p.runs.size();) {
            auto link = p.runs[k].link;
            std::string inner;
            do {
                const Run& run = p.runs[k];
                std::int32_t end = std::min(at + run.length, p.length());
                std::string look = runLook(p, sheet, run, run.length > 0);
                bool plainRuby = run.ruby && run.length && p.text.substr(std::size_t(at), std::size_t(end - at)).find_first_of(u"\t\n\f\x0E\uFFFC") == std::u16string::npos;
                if (run.ruby && run.length && !plainRuby) lost("ruby");
                while (at < end) {
                    while (event < events.size() && events[event].at <= at) inner += events[event++].xml;
                    std::int32_t to = end;
                    if (plainRuby) { while (event < events.size() && events[event].at < end) inner += events[event++].xml; }
                    else if (event < events.size()) to = std::min(to, events[event].at);
                    std::size_t cut = p.text.find(kObject, std::size_t(at));
                    if (p.text[std::size_t(at)] == kObject) { if (object_ < p.objects.size()) inner += object(*p.objects[object_++], look, part); ++at; continue; }
                    to = std::int32_t(std::min<std::size_t>(std::size_t(to), cut));
                    std::string words = text(p.text.substr(std::size_t(at), std::size_t(to - at)), look);
                    if (plainRuby) {
                        Props want_ = base;
                        want_.merge(*p.props).merge(*run.props);
                        double z = want_.get(prop::size);
                        static const char* const aligns[] = {"center", "distributeSpace", "left", "right"};
                        std::string half = whole(z), small = look;
                        if (small.empty()) small = "<w:rPr></w:rPr>";
                        for (const char* old : {"<w:sz ", "<w:szCs "}) if (std::size_t k0 = small.find(old); k0 != small.npos) small.erase(k0, small.find("/>", k0) + 2 - k0);
                        std::size_t before = small.size() - 8;
                        for (const char* later : {"<w:highlight", "<w:u ", "<w:shd", "<w:vertAlign", "<w:em ", "<w:lang", "<w:eastAsianLayout", "<w14:"}) before = std::min(before, small.find(later));
                        small.insert(before, tag("sz", half) + tag("szCs", half));
                        words = "<w:r>" + look + "<w:ruby><w:rubyPr>" + tag("rubyAlign", aligns[std::clamp(run.ruby->align, 0, 3)]) + tag("hps", half) + tag("hpsRaise", whole(z * 2 - 2)) + tag("hpsBaseText", whole(z * 2)) + tag("lid", d.settings.language == 1033 ? "ja-JP" : languageTagOf(d.settings.language)) +
                                "</w:rubyPr><w:rt>" + text(run.ruby->text, small) + "</w:rt><w:rubyBase>" + words + "</w:rubyBase></w:ruby></w:r>";
                    }
                    inner += words;
                    at = to;
                }
                ++k;
            } while (link && k < p.runs.size() && p.runs[k].link == link);
            if (!link) { out += inner; continue; }
            if (link->type == 0) {
                std::string name = "wr:" + std::to_string(definitions.size() + 1);
                definitions[name].link = link;
                definitionXml += "<wr:link" + attribute("tag", name) + linkAttributes(*link) + "/>\n";
                out += control(name, "4D method", inner);
            } else if (link->type == 3) { auto b = bookmarkNames.find(link->target); out += "<w:hyperlink" + attribute("w:anchor", b == bookmarkNames.end() ? link->target : b->second) + " w:history=\"1\">" + inner + "</w:hyperlink>"; }
            else out += "<w:hyperlink" + attribute("r:id", part.relation("hyperlink", address(*link), true)) + " w:history=\"1\">" + inner + "</w:hyperlink>";
        }
        while (event < events.size()) out += events[event++].xml;
        out += "</w:p>";
        lastKey = key;                            // footnotes have come in between
    }
    std::string lastKey;
    static char32_t bulletCharacter(std::int32_t code) {      // as layout shows them
        switch (code) {
            case 108: return 0x25CF; case 109: return 0x25CB; case 110: return 0x25A0; case 111: return 0x25A1; case 117: return 0x25C6; case 118: return 0x2756;
            case 167: return 0x25AA; case 168: return 0x25FB; case 183: return 0x2022; case 216: return 0x27A2; case 252: return 0x2713; case 251: return 0x2717; case 224: return 0x2192;
            default: return code >= 32 && code < 0x110000 && !(code >= 0xD800 && code < 0xE000) ? char32_t(code) : 0x2022;
        }
    }
    static std::string address(const Link& l) {   // a relationship's target must be a URI
        std::string s;
        for (char c : l.target) {
            unsigned char u = static_cast<unsigned char>(c);
            if (c == '\\' && l.type == 2) { s += '/'; continue; }
            if (u > 32 && u < 127 && !std::strchr("\"<>\\^`{|}", c)) { s += c; continue; }
            char b[8];
            std::snprintf(b, sizeof b, "%%%02X", u);
            s += b;
        }
        if (l.type == 2) for (std::size_t i = 0; i < s.size(); ++i) if (s[i] == '#' || (s[i] == ':' && i != 1)) { char b[8]; std::snprintf(b, sizeof b, "%%%02X", s[i]); s.replace(i, 1, b); }
        if (l.type == 2) s = (s.starts_with("//") ? "file:" : s.starts_with("/") ? "file://" : s.size() > 1 && s[1] == ':' ? "file:///" : "") + s;
        return s.empty() ? "about:blank" : s;
    }
    void table(const Table& t, Part& part, std::string& out, int depth) {
        const std::size_t n = t.columns.size();
        std::string key;
        double sum = 0, most = 0.5;
        std::int32_t mostColor = 0;
        for (double c : t.columns) sum += c;
        if (!t.rows.empty() && !t.rows[0].cells.empty()) { most = t.rows[0].cells[0].border; mostColor = t.rows[0].cells[0].borderColor; }
        auto borders = [&](const char* element, double width, std::int32_t color, bool inside) {
            std::string look = width > 0 ? "w:val=\"single\" w:sz=\"" + whole(std::clamp(width * 8, 2.0, 96.0)) + "\" w:space=\"0\" w:color=\"" + colorHex(color) + "\"/>" : "w:val=\"nil\"/>", s = std::string("<w:") + element + '>';
            for (const char* side : {"top", "left", "bottom", "right", "insideH", "insideV"}) if (inside || side[0] != 'i') s += std::string("<w:") + side + ' ' + look;
            return s + "</w:" + element + '>';
        };
        auto margins = [&](const char* element, const std::array<double, 4>& m) {
            std::string s = std::string("<w:") + element + '>';
            static const std::pair<const char*, int> sides[] = {{"top", 0}, {"left", 3}, {"bottom", 2}, {"right", 1}};
            for (auto& [side, i] : sides) s += std::string("<w:") + side + " w:w=\"" + tw(std::max(0.0, m[std::size_t(i)])) + "\" w:type=\"dxa\"/>";
            return s + "</w:" + element + '>';
        };
        const std::array<double, 4> usual{2, 4, 2, 4};
        out += "<w:tbl><w:tblPr><w:tblW w:w=\"" + whole(sum * 20) + "\" w:type=\"dxa\"/>";
        if (t.align) out += tag("jc", t.align == 1 ? "center" : "right");
        if (t.indent != 0) out += "<w:tblInd w:w=\"" + tw(t.indent) + "\" w:type=\"dxa\"/>";
        out += borders("tblBorders", most, mostColor, true) + "<w:tblLayout w:type=\"fixed\"/>" + margins("tblCellMar", usual);
        if (!t.title.empty()) out += tag("tblCaption", t.title);
        if (!t.description.empty()) out += tag("tblDescription", t.description);
        out += "</w:tblPr><w:tblGrid>";
        for (double c : t.columns) out += "<w:gridCol w:w=\"" + whole(c * 20) + "\"/>";
        out += "</w:tblGrid>";
        std::vector<std::pair<std::int32_t, const Cell*>> over(n, {0, nullptr});       // rows still covered by a cell above
        for (std::size_t y = 0; y < t.rows.size(); ++y) {
            const Row& row = t.rows[y];
            std::string rowLook;
            if (!t.splitRows) rowLook += "<w:cantSplit/>";
            if (row.height > 0) rowLook += "<w:trHeight w:val=\"" + tw(row.height) + "\" w:hRule=\"" + (row.rule == 2 ? "exact" : row.rule == 1 ? "atLeast" : "auto") + "\"/>";
            if (std::int32_t(y) < t.headerRows) rowLook += "<w:tblHeader/>";
            out += "<w:tr>" + (rowLook.empty() ? "" : "<w:trPr>" + rowLook + "</w:trPr>");
            for (std::size_t x = 0; x < n && x < row.cells.size();) {
                const Cell* c = over[x].first > 0 ? over[x].second : &row.cells[x];
                const bool goesOn = over[x].first > 0;
                if (goesOn) --over[x].first; else if (c->rowSpan > 1) over[x] = {c->rowSpan - 1, c};
                const std::size_t span = std::size_t(std::clamp<std::int32_t>(c->colSpan, 1, std::int32_t(n - x)));
                double width = 0;
                for (std::size_t k = x; k < x + span; ++k) width += t.columns[k];
                out += "<w:tc><w:tcPr><w:tcW w:w=\"" + whole(width * 20) + "\" w:type=\"dxa\"/>";
                if (span > 1) out += "<w:gridSpan w:val=\"" + std::to_string(span) + "\"/>";
                if (goesOn) out += "<w:vMerge/>"; else if (c->rowSpan > 1) out += "<w:vMerge w:val=\"restart\"/>";
                if (c->border != most || c->borderColor != mostColor) out += borders("tcBorders", c->border, c->borderColor, false);
                if (c->shading >= 0) out += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + colorHex(c->shading) + "\"/>";
                if (c->margins != usual) out += margins("tcMar", c->margins);
                if (c->vertical) out += tag("vAlign", c->vertical == 1 ? "center" : "bottom");
                out += "</w:tcPr>";
                if (goesOn) out += "<w:p w14:paraId=\"" + nextKey() + "\" w14:textId=\"77777777\"/>";
                else {
                    std::size_t from = out.size();
                    blocks(c->content, part, out, "", depth + 1);
                    if (key.empty()) if (std::size_t p = out.find("w14:paraId=\"", from); p != out.npos) key = out.substr(p + 12, 8) + '/' + std::to_string(depth);
                }
                out += "</w:tc>";
                x += span;
            }
            out += "</w:tr>";
        }
        out += "</w:tbl>";
        if (!key.empty()) recorder.tables[key] = &t;
    }
    // section: the properties of the section that ends with these blocks
    void blocks(const Blocks& b, Part& part, std::string& out, const std::string& section, int depth = 0, const std::vector<const PagePicture*>& pictures = {}) {
        bool first = true;
        for (std::size_t i = 0; i < b.items.size(); ++i) {
            bool last = i + 1 == b.items.size();
            if (auto* p = std::get_if<ParagraphPtr>(&b.items[i])) { paragraph(**p, part, out, last ? section : "", first ? pictures : std::vector<const PagePicture*>()); first = false; }
            else table(*std::get<TablePtr>(b.items[i]), part, out, depth);
        }
        if (b.items.empty() || b.items.back().index()) { static const ParagraphPtr none = makeParagraph(u""); paragraph(*none, part, out, section, first ? pictures : std::vector<const PagePicture*>()); }
        noteMark = false;
    }

    // ---- sections --------------------------------------------------------------------------------------------------------------
    std::array<bool, 7> written{};                // kinds of header and footer that a section before has
    std::string sectionXml(const Section& s, bool first) {
        const PageSetup& p = s.page;
        std::string x;
        struct Kind { int frame; const char* type; bool header; };
        static const Kind kinds[] = {{frameLeftHeader, "even", true}, {frameRightHeader, "default", true}, {frameFirstHeader, "first", true}, {frameLeftFooter, "even", false}, {frameRightFooter, "default", false}, {frameFirstFooter, "first", false}};
        bool differ = p.differentSides || p.facing || d.settings.oppositePages;
        for (const Kind& k : kinds) {
            const bool even = k.frame == frameLeftHeader || k.frame == frameLeftFooter;
            const Blocks* story = &s.stories[std::size_t(k.frame)];
            if (even && evenAndOdd && !p.differentSides) {                              // the setting is for the whole file
                if (!blank(*story)) r.add(Report::stripped, "hiddenHeader");
                story = &s.stories[std::size_t(k.header ? frameRightHeader : frameRightFooter)];
            }
            std::vector<const PagePicture*> pictures;
            if (k.header && k.frame != frameFirstHeader) for (const PagePicture* q : everywhere) if (q->page == -10 || (q->page == -11 && (!even || !differ)) || (q->page == -12 && differ && even)) if (!even || evenAndOdd) pictures.push_back(q);
            if (blank(*story) && pictures.empty() && !written[std::size_t(k.frame)]) continue;
            written[std::size_t(k.frame)] = true;
            Part part;
            const char* root = k.header ? "hdr" : "ftr";
            std::string name = std::string(k.header ? "header" : "footer") + std::to_string(++headers) + ".xml", body;
            part.path = "word/" + name;
            inHeader = true;
            blocks(*story, part, body, "", 0, pictures);
            inHeader = false;
            part.xml = std::string(kHead) + "<w:" + root + kRoot + '>' + body + "</w:" + root + '>';
            put(part, k.header ? "header" : "footer");
            x += std::string("<w:") + (k.header ? "header" : "footer") + "Reference w:type=\"" + k.type + '"' + attribute("r:id", document.relation(k.header ? "header" : "footer", name)) + "/>";
        }
        static const char* const starts[] = {"nextPage", "continuous", "evenPage", "oddPage"};
        x += tag("type", starts[std::clamp(s.start, 0, 3)]);
        x += "<w:pgSz" + attribute("w:w", tw(p.width)) + attribute("w:h", tw(p.height)) + (p.width > p.height ? " w:orient=\"landscape\"/>" : "/>");
        x += "<w:pgMar" + attribute("w:top", tw(p.top)) + attribute("w:right", tw(p.right)) + attribute("w:bottom", tw(p.bottom)) + attribute("w:left", tw(p.left)) + attribute("w:header", tw(p.headerTop)) + attribute("w:footer", tw(p.footerBottom)) + attribute("w:gutter", tw(p.binding)) + "/>";
        std::optional<std::int32_t> start = s.firstNumber;
        if (!start && first && d.settings.firstPage != 1) start = d.settings.firstPage;
        if (s.numberFormat || start) x += "<w:pgNumType" + (s.numberFormat ? attribute("w:fmt", kPageNumbers[std::clamp(s.numberFormat, 0, 5)]) : "") + (start ? attribute("w:start", std::to_string(*start)) : "") + "/>";
        x += "<w:cols" + (s.columns > 1 ? attribute("w:num", std::to_string(std::min(s.columns, 45))) + (s.separator ? " w:sep=\"1\"" : "") : "") + attribute("w:space", tw(s.columnSpace)) + "/>";
        if (p.differentFirst) x += "<w:titlePg/>";
        lost("tateChuYoko", s.writing != Writing::horizontal && usesAutomaticTate(d, s.stories[frameText]));
        if (s.writing != Writing::horizontal) x += tag("textDirection", s.writing == Writing::verticalRl ? "tbRl" : "tbLrV");
        x += s.grid > 0 ? "<w:docGrid w:type=\"lines\" w:linePitch=\"" + tw(s.grid) + "\"/>" : "<w:docGrid w:linePitch=\"360\"/>";
        lost("firstPageMargins", p.differentFirst && (p.firstTop != p.top || p.firstBottom != p.bottom || p.firstHeaderTop != p.headerTop || p.firstFooterBottom != p.footerBottom));
        lost("columnBalance", s.columns > 1 && s.balance);
        lost("columnCount", s.columns > 45);
        return "<w:sectPr>" + x + "</w:sectPr>";
    }
    void put(const Part& p, const char* type) {
        parts[p.path] = p.xml;
        types.push_back({p.path, std::string("application/vnd.openxmlformats-officedocument.wordprocessingml.") + type + "+xml"});
        if (!p.rels.empty()) { auto cut = p.path.rfind('/'); parts[p.path.substr(0, cut) + "/_rels" + p.path.substr(cut) + ".rels"] = p.relsXml(); }
    }

    void nameThings();
    void placePictures();
    std::string stylesXml();
    std::string settingsPart();
};

void Writer::nameThings() {
    std::set<std::string> used{"hyperlink", "default paragraph font", "no list", "table normal"};
    std::string xml;
    for (const Style& s : d.styles) {             // Word wants every name once
        if (styleNames.count(s.id) || s.id.empty()) continue;
        std::string wanted = trim(s.name);
        if (wanted.empty()) wanted = "Style";
        std::string name = wanted;
        for (int k = 2; !used.insert(lower(name)).second; ++k) name = wanted + " " + std::to_string(k);
        styleNames[s.id] = name;
        recorder.styles[name] = &s;
        if (!s.paragraph) characterStyles.insert(s.id);
    }
    std::set<std::string> names;                  // letters, digits and _, 40 at most
    auto look = [&](const Blocks& b, auto& self) -> void {
        for (const Entry& e : Flat(b).entries()) {
            for (const Bookmark& k : e.paragraph->bookmarks) if (!bookmarkNames.count(k.name)) {
                std::u16string t;
                for (char16_t c : toUtf16(k.name)) t += c == '_' || (c >= '0' && c <= '9') || (c | 32) - 'a' < 26u || c >= 0xC0 ? c : u'_';
                if (t.empty() || !(t[0] >= 'A')) t = u"b" + t;
                std::string stem = toUtf8(t.substr(0, 36)), name = stem;
                for (int n = 2; !names.insert(lower(name)).second; ++n) name = stem + "_" + std::to_string(n % 1000);
                bookmarkNames[k.name] = name;
            }
            for (const ObjectPtr& x : e.paragraph->objects) if (x->note) self(*x->note, self);
        }
    };
    for (const SectionPtr& s : d.sections) for (const Blocks& b : s->stories) look(b, look);
    recorder.names.style = [this](const std::string& id) { auto i = styleNames.find(id); return i == styleNames.end() ? std::string() : i->second; };
    recorder.names.list = [this](const std::string& id) { auto i = listNames.find("list " + id); return i == listNames.end() ? std::string() : i->second; };
}
// A picture on one page hangs on a paragraph that starts there.
void Writer::placePictures() {
    LayoutPtr layout;
    bool tried = false;
    int number_ = 0;
    for (const PagePicture& p : d.pictures) {
        pictureNames[&p] = "4D Write picture " + std::to_string(++number_);
        lost("pictureDisplay", p.mode == 2);
        if (p.page <= 0) { everywhere.push_back(&p); continue; }
        if (!tried) layout = quickLayout(d, o.references, {});
        tried = true;
        const LineBox* best = nullptr;
        int score = 0;
        for (std::int32_t i = 0; layout && i < layout->pages() && !best; ++i) {
            const Page& page = layout->page(i);
            if (page.number != p.page || page.blank) continue;
            for (const LineBox& l : page.lines) {
                if (l.story || l.repeat || !l.paragraph) continue;
                bool inCell = std::any_of(page.cells.begin(), page.cells.end(), [&](const CellBox& c) { return l.v >= c.v - 0.1 && l.v < c.v + c.height && l.u >= c.u - 0.1 && l.u <= c.u + c.width; });
                if (int v = 1 + 2 * l.first + 4 * !inCell; v > score) { score = v; best = &l; }
            }
        }
        if (best) anchors[best->paragraph.get()].push_back({best->from, &p});
        else if (!layout) { anchors[Flat(d, {}).entries()[0].paragraph.get()].push_back({0, &p}); lost("picturePage"); }
        else r.add(Report::stripped, "hiddenPicture");       // its page does not exist
    }
}
std::string Writer::stylesXml() {
    std::string s = std::string(kHead) + "<w:styles" + kRoot + "><w:docDefaults><w:rPrDefault>", language = base.text(prop::languageTag);
    Props all = base;
    for (int id : {prop::kerning, prop::ligatures, prop::size}) if (!all.has(id)) all.set(id, prop::fallback(id));
    all.unset(prop::language).unset(prop::languageTag);
    std::string look = characters(difference(all, {}, false).merge(all), all, "", false);
    if (language.empty()) language = languageTagOf(d.settings.language);
    look.insert(std::min(look.size() - 8, look.find("<w14:")), "<w:lang" + attribute("w:val", language) + attribute("w:eastAsia", language) + " w:bidi=\"ar-SA\"/>");
    Props own = turned(all);
    if (!d.settings.widow) own.set(prop::widow, 0);
    std::string usual = paragraphs_(own, own, {}, "", "", "", "");
    if (!d.settings.hanging) {                    // Word hangs punctuation unless it is told not to; the order of elements is fixed
        if (usual.empty()) usual = "<w:pPr></w:pPr>";
        std::size_t at = usual.rfind("</w:pPr>");
        for (const char* later : {"<w:bidi", "<w:spacing", "<w:ind", "<w:jc", "<w:outlineLvl"}) at = std::min(at, usual.find(later));
        usual.insert(at, "<w:overflowPunct w:val=\"0\"/>");
    }
    s += look + "</w:rPrDefault><w:pPrDefault>" + usual + "</w:pPrDefault></w:docDefaults>";
    bool normal = false;
    for (const Style& x : d.styles) {
        auto n = styleNames.find(x.id);
        if (n == styleNames.end() || recorder.styles[n->second] != &x) continue;
        const bool isNormal = x.id == "Normal" && x.paragraph;
        normal |= isNormal;
        Props q = turned(x.props), full = turned(base);
        full.merge(q);
        s += std::string("<w:style w:type=\"") + (x.paragraph ? "paragraph" : "character") + '"' + (isNormal ? " w:default=\"1\"" : " w:customStyle=\"1\"") + attribute("w:styleId", x.id) + '>' + tag("name", n->second) + "<w:qFormat/>";
        if (x.paragraph) s += paragraphs_(q, full, {}, "", "", "", "");
        s += characters(q, full, "", false) + "</w:style>\n";
    }
    if (!normal) s += "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"WrNormal\"><w:name w:val=\"WrNormal\"/></w:style>";
    return s + "<w:style w:type=\"character\" w:styleId=\"WrHyperlink\"><w:name w:val=\"Hyperlink\"/><w:uiPriority w:val=\"99\"/><w:unhideWhenUsed/><w:rPr>" + tag("color", colorHex(d.settings.linkColor)) + "<w:u w:val=\"single\"/></w:rPr></w:style></w:styles>";
}
std::string Writer::settingsPart() {
    const Settings& t = d.settings;
    int facing = 0;
    for (const SectionPtr& x : d.sections) facing += x->page.facing || t.oppositePages;
    lost("facingPages", facing && facing != int(d.sections.size()));
    std::string s = std::string(kHead) + "<w:settings" + kRoot + '>', language = languageTagOf(t.language);
    if (facing) s += "<w:mirrorMargins/>";
    if (t.locked) s += "<w:documentProtection w:edit=\"readOnly\" w:enforcement=\"1\"/>";
    s += "<w:defaultTabStop w:val=\"" + tw(t.defaultTab) + "\"/>";
    if (t.hyphenation) s += "<w:autoHyphenation/>";
    if (evenAndOdd) s += "<w:evenAndOddHeaders/>";
    s += "<w:characterSpacingControl w:val=\"doNotCompress\"/>";
    if (t.strictKinsoku) s += "<w:strictFirstAndLastChars/>";
    if (notesCount) s += "<w:footnotePr><w:footnote w:id=\"-1\"/><w:footnote w:id=\"0\"/></w:footnotePr>";
    return s + "<w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat>" + "<w:themeFontLang" + attribute("w:val", language) + (cjk(language) ? attribute("w:eastAsia", language) : "") + "/></w:settings>";
}

Bytes Writer::write() {
    r.source = "DOCX";
    base = d.settings.defaults;
    if (base.text(prop::font).empty()) base.set(prop::font, std::string("Arial"));
    nameThings();
    placePictures();
    for (const SectionPtr& s : d.sections) {
        evenAndOdd |= s->page.differentSides;
        for (const PagePicture* p : everywhere) if (p->page != -10) evenAndOdd |= s->page.facing || d.settings.oppositePages;
    }
    if (!d.foreign.empty()) r.add(Report::stripped, "foreignPart", int(d.foreign.size()));
    for (const List& l : d.lists) if (!l.levels.empty() && !l.id.empty()) numberingOf("list " + l.id, l.levels);

    std::string body;
    for (std::size_t i = 0; i < d.sections.size(); ++i) {
        const Section& s = *d.sections[i];
        const bool last = i + 1 == d.sections.size();
        std::string look = sectionXml(s, i == 0);
        blocks(s.stories[0], document, body, last ? "" : look);
        recorder.sections[last ? "last" : lastKey] = &s;
        if (last) body += look;
    }
    if (everywhere.size()) for (const PagePicture* p : everywhere) if (!recorder.pictures.count(pictureNames[p])) r.add(Report::stripped, "hiddenPicture");

    auto part = [&](const char* path, std::string xml, const char* type) { Part p; p.path = path; p.xml = std::move(xml); put(p, type); };
    part("word/styles.xml", stylesXml(), "styles");
    document.relation("styles", "styles.xml");
    part("word/settings.xml", settingsPart(), "settings");
    document.relation("settings", "settings.xml");
    if (numCount) { part("word/numbering.xml", std::string(kHead) + "<w:numbering" + kRoot + '>' + abstracts + nums + "</w:numbering>", "numbering"); document.relation("numbering", "numbering.xml"); }
    if (notesCount) {
        footnotes.xml = std::string(kHead) + "<w:footnotes" + kRoot + "><w:footnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:footnote><w:footnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:footnote>" + notes + "</w:footnotes>";
        put(footnotes, "footnotes");
        document.relation("footnotes", "footnotes.xml");
    }
    std::string fonts = std::string(kHead) + "<w:fonts" + kRoot + '>';
    std::set<std::string> once;
    for (const std::string& f : d.fonts) if (!f.empty() && once.insert(lower(f)).second) fonts += "<w:font" + attribute("w:name", f) + "/>";
    part("word/fontTable.xml", fonts + "</w:fonts>", "fontTable");
    document.relation("fontTable", "fontTable.xml");
    document.relation("customXml", "../customXml/item1.xml");
    document.xml = std::string(kHead) + "<w:document" + kRoot + "><w:body>" + body + "</w:body></w:document>";
    body.clear();
    put(document, "document.main");

    const Info& i = d.info;
    auto element = [](const char* name, const std::string& v) { return v.empty() ? std::string() : std::string("<") + name + '>' + xmlEscape(v) + "</" + name + '>'; };
    auto date = [](const char* name, double v) { return v > 0 ? std::string("<dcterms:") + name + " xsi:type=\"dcterms:W3CDTF\">" + utc(v) + "</dcterms:" + name + '>' : std::string(); };
    parts["docProps/core.xml"] = std::string(kHead) + "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">" +
        element("dc:title", i.title) + element("dc:subject", i.subject) + element("dc:creator", i.author) + element("dc:description", i.notes) + date("created", i.created) + date("modified", i.modified) + "</cp:coreProperties>";
    parts["docProps/app.xml"] = std::string(kHead) + "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\"><Application>4D Write</Application>" + element("Company", i.company) + "</Properties>";
    Part root;
    root.relation("officeDocument", "word/document.xml");
    root.relation("http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties", "docProps/core.xml");
    root.relation("extended-properties", "docProps/app.xml");
    parts["_rels/.rels"] = root.relsXml();

    // What a reader makes of this, and what it would miss.
    Report ignored;
    Source source;
    source.part = [&](const std::string& n, Bytes& b) { auto k = parts.find(n); if (k == parts.end()) return false; b.assign(k->second.begin(), k->second.end()); return true; };
    source.asset = [&](const std::string& n) { auto k = assetOf.find(n); return k == assetOf.end() ? std::string() : k->second; };
    ReadOptions readOptions;
    readOptions.language = d.settings.language;
    read(source, readOptions, ignored, &recorder, &definitions);
    for (auto& [n, x] : recorder.pictureXml) recorder.xml += x;
    std::string item = std::string(kHead) + "<wr:document xmlns:wr=\"" + kNamespace + "\" version=\"1\">\n" + definitionXml + recorder.xml + "</wr:document>", sign = sha256(Bytes(item.begin(), item.end()));
    for (char& c : sign) c = char(std::toupper(static_cast<unsigned char>(c)));
    parts["customXml/item1.xml"] = std::move(item);
    parts["customXml/itemProps1.xml"] = std::string(kHead) + "<ds:datastoreItem ds:itemID=\"{" + sign.substr(0, 8) + '-' + sign.substr(8, 4) + "-4" + sign.substr(13, 3) + "-A" + sign.substr(17, 3) + '-' + sign.substr(20, 12) + "}\" xmlns:ds=\"http://schemas.openxmlformats.org/officeDocument/2006/customXml\"><ds:schemaRefs><ds:schemaRef ds:uri=\"" + kNamespace + "\"/></ds:schemaRefs></ds:datastoreItem>";
    Part itemPart;
    itemPart.relation("customXmlProps", "itemProps1.xml");
    parts["customXml/_rels/item1.xml.rels"] = itemPart.relsXml();

    std::string list = std::string(kHead) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>";
    for (auto& [extension, mime] : {std::pair{"png", "image/png"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"svg", "image/svg+xml"}}) for (auto& f : files) if (f.first.ends_with(std::string(".") + extension)) { list += "<Default" + attribute("Extension", extension) + attribute("ContentType", mime) + "/>"; break; }
    types.push_back({"docProps/core.xml", "application/vnd.openxmlformats-package.core-properties+xml"});
    types.push_back({"docProps/app.xml", "application/vnd.openxmlformats-officedocument.extended-properties+xml"});
    types.push_back({"customXml/itemProps1.xml", "application/vnd.openxmlformats-officedocument.customXmlProperties+xml"});
    for (auto& [n, t] : types) list += "<Override" + attribute("PartName", "/" + n) + attribute("ContentType", t) + "/>";

    ZipWriter z;
    z.add("[Content_Types].xml", list + "</Types>");
    z.add("_rels/.rels", parts["_rels/.rels"]);
    parts.erase("_rels/.rels");
    for (auto& [n, x] : parts) z.add(n, x);
    for (auto& [n, b] : files) z.add(n, b.data(), b.size(), n.ends_with(".svg"));
    return z.finish();
}
}  // namespace

Bytes writeDocx(const Document& d, const WriteOptions& o, Report& r) {
    try { return Writer(d, o, r).write(); }
    catch (const Bad& e) { r.add(Report::warnings, e.text); }
    catch (const std::exception&) { r.add(Report::warnings, "memory"); }
    return {};
}
}  // namespace wr
