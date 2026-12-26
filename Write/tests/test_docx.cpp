#include "test.h"
#include "sample.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "formats/Zip.h"
#include "render/Render.h"
#include <clocale>
#include <cstdlib>
#include <fstream>

using namespace wr;
namespace {
// IDs differ after a conversion: only those that something refers to matter, and only which are the same.
std::string plain(const Document& d) {
    std::string s = documentToJson(d).dump(1), out;
    std::map<std::string, int> seen;
    for (std::size_t i = 0; i < s.size();) {
        bool id = s.compare(i, 7, "\"id\": \"") == 0, list = s.compare(i, 9, "\"list\": \"") == 0;
        if (!id && !list) { out += s[i++]; continue; }
        std::size_t a = i + (id ? 7 : 9), e = s.find('"', a);
        std::string k = s.substr(a, e - a);
        out += "\"id\": " + (d.style(k) ? k : d.list(k) ? std::to_string(seen.emplace(k, int(seen.size())).first->second) : "");
        i = e + 1;
    }
    return out;
}
void compare(const Document& a, const Document& b) {
    std::string x = plain(a), y = plain(b);
    CHECK(x == y);
    if (x == y) return;
    for (std::size_t n = 0; n < a.sections.size() && n < b.sections.size(); ++n) for (std::size_t f = 0; f < frameCount; ++f) {
        Flat p(a.sections[n]->stories[f]), q(b.sections[n]->stories[f]);
        for (std::size_t k = 0; k < p.entries().size() && k < q.entries().size(); ++k) if (std::string t = toUtf8(p.entries()[k].paragraph->text), u = toUtf8(q.entries()[k].paragraph->text); t != u) { std::printf("section %zu story %zu paragraph %zu: %s | %s\n", n, f, k, json::Value(t).dump().c_str(), json::Value(u).dump().c_str()); break; }
    }
    std::size_t i = 0;
    while (i < x.size() && i < y.size() && x[i] == y[i]) ++i;
    std::size_t from = i < 300 ? 0 : i - 300;
    std::printf("---- wanted\n%s\n---- got\n%s\n", x.substr(from, 600).c_str(), y.substr(from, 600).c_str());
}
void keep(const char* name, const Bytes& b) { if (const char* to = std::getenv("DOCX_OUT")) std::ofstream(std::string(to) + "/" + name, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); }
}  // namespace

TEST(docx_round_trip) {
    Document d = sampleDocument();
    Report w, r;
    Bytes b = writeDocx(d, {}, w);
    keep("sample.docx", b);
    CHECK(sniff(b) == Format::docx);
    Loaded l = readDocx(b, {}, r);
    CHECK(l.error == Err::ok);
    CHECK(w.clean() && cleanButFonts(r));         // nothing is lost, and nothing looks different
    compare(d, l.document);
}

TEST(docx_tate_chu_yoko) {                           // automatic is not said; on and off are
    for (int value : {0, 1, 2}) {
        Document d = Document::blank();
        Run run;
        if (value != 2) run.props = share(Props().set(prop::tateChuYoko, value));
        insertFragment(d, {}, 0, fragmentOfText(u"第12号", run, nullptr));
        mutableSection(d, 0).writing = Writing::verticalRl;
        Report w, r;
        Loaded l = readDocx(writeDocx(d, {}, w), {}, r);
        CHECK_EQ(Flat(l.document, {}).entries()[0].paragraph->runs[0].props->get(prop::tateChuYoko), value);
        CHECK_EQ(w.clean(), value != 2);                 // Word has no automatic
    }
}

namespace {
struct Dice { std::uint32_t s; std::uint32_t operator()(std::uint32_t n) { s = s * 1664525u + 1013904223u; return (s >> 8) % n; } bool one(std::uint32_t n) { return (*this)(n) == 0; } double real(double a, double b) { return a + (b - a) * (*this)(1000) / 999.0; } };
Props someProps(Dice& x, const Document& d, bool ofParagraph) {
    Props p;
    if (ofParagraph) {
        const int flags[] = {prop::borderLeft, prop::borderRight, prop::borderInTop, prop::borderInBottom, prop::borderTop, prop::borderBottom, prop::keepNext, prop::keepLines, prop::widow, prop::pageBreakBefore, prop::rtl};
        for (int i : flags) if (x.one(6)) p.set(i, x(2));
        for (int i : {prop::left, prop::right, prop::spaceBefore, prop::spaceAfter, prop::borderSpace}) if (x.one(4)) p.set(i, x.real(0, 90));
        if (x.one(4)) p.set(prop::indent, x.real(-40, 40));
        if (x.one(3)) p.set(prop::align, x(4));
        if (x.one(4)) { int rule = int(x(3)); p.set(prop::spacingRule, rule).set(prop::lineSpacing, rule ? x.real(8, 40) : x.real(0.5, 3)); }
        if (x.one(8)) p.set(prop::bullet, x.one(2) ? 183 : 0x2605);
        if (x.one(5)) p.set(prop::listId, std::string("l1")).set(prop::listLevel, x(4)).set(prop::listRestart, x(2));
        if (x.one(6)) p.set(prop::outline, x(10));
        if (x.one(6)) p.set(prop::borderStyle, x(12)).set(prop::borderColor, x(0x1000000));
        if (x.one(6)) p.set(prop::borderBack, x(0x1000000));
        if (x.one(5)) { std::vector<Tab> t; for (std::uint32_t k = x(4) + 1; k--;) t.push_back({x.real(10, 500), std::int32_t(x(5)) + 1, x.one(2) ? u"" : x.one(2) ? u"." : u"\u2026"}); p.setTabs(std::move(t)); }
        if (x.one(4)) p.set(prop::style, x.one(2) ? std::string("y1") : x.one(2) ? std::string("Normal") : std::string("y3"));
    } else {
        for (int i : {prop::bold, prop::italic, prop::shadow, prop::strike, prop::kerning, prop::ligatures}) if (x.one(5)) p.set(i, x(2));
        for (int i : {prop::color, prop::backColor, prop::strikeColor, prop::underlineColor, prop::shadowColor, prop::highlight}) if (x.one(6)) p.set(i, double(x(0x1000001)) - 1);
        if (x.one(6)) p.set(prop::highlight, 0xFFFF00);
        if (x.one(4)) p.set(prop::underline, x(5));
        for (int i : {prop::script, prop::caps, prop::linkLook, prop::orientation, prop::tateChuYoko}) if (x.one(7)) p.set(i, x(3));
        if (x.one(7)) p.set(prop::emphasis, x(4));
        if (x.one(4)) p.set(prop::size, x.real(5, 80));
        if (x.one(7)) p.set(prop::spacing, x.real(-3, 9));
        if (x.one(9)) p.set(prop::user, double(x(100000)) - 5000);
        if (x.one(9)) p.set(prop::colorAlpha, 0.5);
        if (x.one(6)) p.set(prop::font, std::string("Times New Roman"));
        if (x.one(6)) p.set(prop::fontEast, std::string("Hiragino Sans"));
        if (x.one(9)) p.set(prop::fontComplex, std::string("Geeza & \"Pro\""));
        if (x.one(9)) p.set(prop::languageTag, x.one(2) ? std::string("ja-JP") : std::string("de-DE"));
        if (x.one(9)) p.set(prop::language, 1036);
        if (x.one(5)) p.set(prop::style, x.one(2) ? std::string("y2") : std::string("DefaultText"));
    }
    (void)d;
    return p;
}
ParagraphPtr someParagraph(Dice& x, const Document& d, const std::string& picture, bool notes) {
    Paragraph p;
    p.id = newId('p');
    p.props = share(someProps(x, d, true));
    static const char16_t* const words[] = {u"Hello world ", u"\u6F22\u5B57\u304B\u306A", u" <a&b> \"q\" ", u"\t", u"\n", u"\u05D0\u05D1\u05D2", u"\U0001F600", u"x\u00ADy", u"  two  "};
    for (std::uint32_t k = x(7); k--;) {
        Run r;
        r.props = share(someProps(x, d, false));
        if (x.one(6)) r.link = std::make_shared<const Link>(Link{std::int32_t(x(4)), x.one(2) ? "https://4d.com/a b?c=\xE6\xBC\xA2&d" : "place 1", std::int32_t(x(3)), x.one(3)});
        std::u16string t = words[x(9)];
        if (x.one(6)) {
            Object o;
            o.id = newId('o');
            o.kind = Object::Kind(x(10));
            using K = Object::Kind;
            if (o.kind == K::footnote && !notes) o.kind = K::expression;
            if (o.kind == K::field) { o.table = 2; o.field = 3; o.tableName = "T"; o.fieldName = "F<1>"; o.format = "##0"; }
            if (o.kind == K::expression || o.kind == K::html || o.kind == K::rtf) o.source = "a<b>\nc \"d\"";
            if (o.kind == K::field || o.kind == K::expression || o.kind == K::dateTime) o.cached = x.one(3) ? "" : "one\ttwo\nthree";
            if (o.kind == K::dateTime) { o.dateFormat = std::int32_t(x(8)); o.timeFormat = std::int32_t(x(6)); }
            if (o.kind == K::pageNumber || o.kind == K::pageCount) o.numberFormat = std::int32_t(x(6));
            if (o.kind == K::picture) { o.asset = picture; o.width = x.real(5, 200); o.height = x.real(5, 200); o.rotation = x.one(2) ? 0 : 33.3; o.lockAspect = x.one(2); if (x.one(2)) o.crop = {0.1, 0.22222222, 0, 0.3}; o.alt = "a\nb"; }
            if (o.kind == K::footnote) o.note = std::make_shared<const Blocks>(Blocks{{someParagraph(x, d, picture, false), someParagraph(x, d, picture, false)}});
            p.objects.push_back(std::make_shared<const Object>(std::move(o)));
            t = kObject;
        } else if (x.one(8)) { t = u"\u6F22\u5B57"; r.ruby = std::make_shared<const Ruby>(Ruby{u"\u304B\u3093\u3058", std::int32_t(x(4))}); }
        r.length = std::int32_t(t.size());
        p.text += t;
        p.runs.push_back(std::move(r));
    }
    if (p.runs.empty()) { Run r; r.props = share(someProps(x, d, false)); p.runs.push_back(std::move(r)); }
    if (x.one(5)) { std::int32_t a = std::int32_t(x(std::uint32_t(p.length()) + 1)); p.bookmarks.push_back({newId('b'), x.one(2) ? "place 1 " + p.id : "\xE5\xA0\xB4\xE6\x89\x80-" + p.id, a, a + std::int32_t(x(std::uint32_t(p.length() - a) + 1))}); }
    normalize(p);
    return std::make_shared<const Paragraph>(std::move(p));
}
Blocks someBlocks(Dice& x, const Document& d, const std::string& picture, int depth, bool notes) {
    Blocks b;
    for (std::uint32_t k = x(4) + 1; k--;) {
        if (depth < 2 && x.one(5)) {
            Table t = makeTable(std::int32_t(x(3)) + 1, std::int32_t(x(3)) + 1, x.real(100, 400), nullptr);
            t.headerRows = std::int32_t(x(2)); t.align = std::int32_t(x(3)); t.splitRows = x.one(2); t.indent = x.one(2) ? 0 : x.real(-10, 40); t.title = x.one(2) ? "" : "T & t";
            for (Row& r : t.rows) {
                if (x.one(3)) { r.height = x.real(1, 90); r.rule = std::int32_t(x(3)); }
                for (Cell& c : r.cells) { c.content = someBlocks(x, d, picture, depth + 1, notes); if (x.one(3)) c.shading = std::int32_t(x(0x1000000)); if (x.one(3)) { c.border = x.one(2) ? 0 : x.real(0, 4); c.borderColor = std::int32_t(x(0x1000000)); } c.vertical = std::int32_t(x(3)); if (x.one(3)) c.margins = {x.real(0, 9), 1, 2.02, 3}; }
            }
            if (x.one(2)) mergeCells(t, 0, 0, std::int32_t(x(std::uint32_t(t.rows.size()))), std::int32_t(x(std::uint32_t(t.columns.size()))));
            b.items.push_back(std::make_shared<const Table>(std::move(t)));
        } else b.items.push_back(someParagraph(x, d, picture, notes));
    }
    b.items.push_back(someParagraph(x, d, picture, notes));
    return b;
}
Document someDocument(std::uint32_t seed) {
    Dice x{seed * 7919u + 1};
    Document d = sampleDocument();
    std::string picture = d.assets.begin()->first, other = d.assets.rbegin()->first;
    d.styles.push_back({"y2", "Normal", "", false, false, Props().set(prop::bold, 1).set(prop::size, 11.3).set(prop::color, 0x112233)});
    d.styles.push_back({"y3", "", "", true, false, Props().set(prop::left, 20).set(prop::rtl, x(2)).set(prop::caps, 1).set(prop::bold, 1).set(prop::align, 1).setTabs({{50, 1, u""}})});
    if (x.one(2)) d.styles[0].props.set(prop::size, 14.0).set(prop::spaceAfter, 5);
    d.settings.defaults = Props().set(prop::font, std::string("Helvetica")).set(prop::size, x.real(8, 14));
    if (x.one(3)) d.settings.defaults.set(prop::fontEast, std::string("Hiragino Sans")).set(prop::spaceAfter, 3.33).set(prop::ligatures, 0);
    d.settings.firstPage = std::int32_t(x(3)) + 1; d.settings.oppositePages = x.one(3); d.settings.language = x.one(2) ? 1041 : 1033; d.settings.widow = x.one(2); d.settings.defaultTab = x.real(5, 50);
    d.info.created = 1.7e9 + 0.25; d.info.title = "a\nb <c>";
    std::size_t n = x(3) + 1;
    d.sections.clear();
    for (std::size_t i = 0; i < n; ++i) {
        Section s;
        s.id = newId('s');
        s.page.differentFirst = x.one(2); s.page.differentSides = x.one(2); s.page.facing = x.one(2); s.page.binding = x.one(2) ? 0 : 7.77; s.page.width = x.real(200, 900); s.page.firstTop = x.real(20, 90); s.page.dead = {1, 2, 3, 4};
        s.columns = std::int32_t(x(3)) + 1; s.separator = x.one(2); s.balance = x.one(2); s.writing = Writing(x(3)); s.start = std::int32_t(x(4)); s.numberFormat = std::int32_t(x(6)); s.grid = x.one(2) ? 0 : 17.77;
        if (s.columns == 1) { s.separator = s.balance = false; }
        if (x.one(2)) s.firstNumber = std::int32_t(x(5)) + 1;
        for (std::size_t f = 0; f < frameCount; ++f) s.stories[f] = f && (x.one(2) || (!s.page.differentSides && (f == frameLeftHeader || f == frameLeftFooter))) ? emptyBlocks() : someBlocks(x, d, x.one(2) ? picture : other, f ? 1 : 0, f == 0);
        d.sections.push_back(std::make_shared<const Section>(std::move(s)));
    }
    d.pictures.clear();
    for (std::uint32_t k = x(4); k--;) {
        PagePicture p;
        p.id = newId('g'); p.asset = x.one(2) ? picture : other; p.page = x.one(2) ? d.sections[0]->firstNumber.value_or(d.settings.firstPage) : x.one(2) ? -10 : -11; p.mode = std::int32_t(x(6)); p.wrap = std::int32_t(x(4)); p.behind = x.one(2); p.x = x.real(-20, 300); p.y = x.real(0, 300); p.width = x.real(10, 100); p.height = x.real(10, 100); p.rotation = x.one(2) ? 0 : 45.5;
        d.pictures.push_back(std::move(p));
    }
    finish(d);
    return d;
}
}  // namespace

TEST(docx_round_trip_of_anything) {
    for (std::uint32_t seed = 0; seed < 40; ++seed) {
        Document d = someDocument(seed);
        Report w, r;
        Bytes b = writeDocx(d, {}, w);
        if (seed < 20) keep(("any" + std::to_string(seed) + ".docx").c_str(), b);
        Loaded l = readDocx(b, {}, r);
        CHECK(l.error == Err::ok);
        int before = gFailures;
        CHECK(r.toJson()["stripped"].size() == 0);
        compare(d, l.document);
        if (gFailures != before) { std::printf("seed %u\n%s\n%s\n", seed, w.toJson().dump().c_str(), r.toJson().dump().c_str()); return; }
    }
}

// ---- files of others ----------------------------------------------------------------------------------------------------------
namespace {
const std::string kW = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
    "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\" xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\" xmlns:w14=\"http://schemas.microsoft.com/office/word/2010/wordml\" xmlns:wps=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\" "
    "xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\" xmlns:m=\"http://schemas.openxmlformats.org/officeDocument/2006/math\"";
using Parts = std::map<std::string, std::string>;
const char* typeOf(const std::string& n) { for (const char* t : {"styles", "numbering", "settings", "footnotes", "endnotes", "theme", "header", "footer", "comments", "image"}) if (n.find(t) != n.npos) return t; return "other"; }
// parts: by name under word/, without the XML head; relations: more of them, for hyperlinks.
Bytes package(const std::string& body, const Parts& parts = {}, const std::string& relations = "") {
    ZipWriter z;
    z.add("[Content_Types].xml", "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"/>");
    z.add("_rels/.rels", "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>");
    z.add("word/document.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<w:document " + kW + "><w:body>" + body + "</w:body></w:document>");
    std::string rels = relations;
    for (auto& [n, x] : parts) { z.add("word/" + n, x); rels += "<Relationship Id=\"" + n.substr(0, n.find('.')) + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/" + typeOf(n) + "\" Target=\"" + n + "\"/>"; }
    z.add("word/_rels/document.xml.rels", "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + rels + "</Relationships>");
    return z.finish();
}
std::string hyperlink(const std::string& id, const std::string& target) { return "<Relationship Id=\"" + id + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"" + target + "\" TargetMode=\"External\"/>"; }
std::string root(const char* name, const std::string& in) { return std::string("<w:") + name + " " + kW + ">" + in + "</w:" + name + ">"; }
Document opened(const Bytes& b, Report& r) { Loaded l = readDocx(b, {}, r); CHECK(l.error == Err::ok); if (l.error != Err::ok) return Document::blank(); return l.document; }
Document opened(const Bytes& b) { Report r; return opened(b, r); }
std::vector<Entry> lines(const Document& d) { return Flat(d, {}).entries(); }
std::string words(const Document& d) { std::string s; for (const Entry& e : lines(d)) { if (!s.empty()) s += '|'; for (char c : toUtf8(e.paragraph->text)) s += c == '\n' ? '/' : c; } return s; }
Props lookAt(const Document& d, std::size_t line, std::int32_t at = 1) { auto e = lines(d); return line < e.size() ? effective(d, *e[line].paragraph, &e[line].paragraph->runAt(at)) : Props(); }
int count(const Report& r, const char* loss, const std::string& kind) { json::Value v = r.toJson(); for (const json::Value& x : v[loss].items()) if (x["kind"].string() == kind) return x["count"].integer(); return 0; }
std::string p(const std::string& text, const std::string& props = "", const std::string& look = "") { return "<w:p>" + (props.empty() ? "" : "<w:pPr>" + props + "</w:pPr>") + "<w:r>" + (look.empty() ? "" : "<w:rPr>" + look + "</w:rPr>") + "<w:t>" + text + "</w:t></w:r></w:p>"; }
std::string png(int size = 2) { Bytes px(std::size_t(size * size) * 4, 200); Bytes b = encodePixels(px.data(), size, size, std::size_t(size) * 4, 1).value; return {b.begin(), b.end()}; }
std::string drawn(const std::string& host, const std::string& inside, const char* image = "image1") {
    return "<w:drawing><wp:" + host + ">" + inside + "<wp:extent cx=\"1270000\" cy=\"635000\"/><wp:docPr id=\"1\" name=\"Picture 1\" descr=\"A picture\"/><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic><pic:blipFill><a:blip r:embed=\"" + image + "\"/><a:srcRect l=\"10000\"/></pic:blipFill><pic:spPr><a:xfrm rot=\"5400000\"/></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:" + host.substr(0, host.find(' ')) + "></w:drawing>";
}
}  // namespace

TEST(docx_word_styles) {
    Parts parts;
    parts["theme1.xml"] = "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><a:themeElements><a:clrScheme name=\"Office\"><a:dk1><a:sysClr val=\"windowText\" lastClr=\"000000\"/></a:dk1><a:accent1><a:srgbClr val=\"4472C4\"/></a:accent1></a:clrScheme><a:fontScheme name=\"Office\"><a:majorFont><a:latin typeface=\"Georgia\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:majorFont>"
        "<a:minorFont><a:latin typeface=\"Helvetica\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/><a:font script=\"Jpan\" typeface=\"Hiragino Mincho ProN\"/></a:minorFont></a:fontScheme></a:themeElements></a:theme>";
    parts["settings.xml"] = root("settings", "<w:defaultTabStop w:val=\"840\"/><w:themeFontLang w:val=\"en-US\" w:eastAsia=\"ja-JP\"/><w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat>");
    parts["styles.xml"] = root("styles", "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:asciiTheme=\"minorHAnsi\" w:eastAsiaTheme=\"minorEastAsia\" w:hAnsiTheme=\"minorHAnsi\" w:cstheme=\"minorBidi\"/><w:kern w:val=\"2\"/><w:sz w:val=\"21\"/><w:lang w:val=\"en-US\" w:eastAsia=\"ja-JP\" w:bidi=\"ar-SA\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after=\"160\" w:line=\"259\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"a\"><w:name w:val=\"Normal\"/><w:pPr><w:jc w:val=\"both\"/></w:pPr></w:style>"
        "<w:style w:type=\"character\" w:default=\"1\" w:styleId=\"a0\"><w:name w:val=\"Default Paragraph Font\"/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"a\"/><w:link w:val=\"10\"/><w:pPr><w:keepNext/><w:spacing w:before=\"240\" w:after=\"0\"/><w:jc w:val=\"left\"/><w:outlineLvl w:val=\"0\"/></w:pPr><w:rPr><w:rFonts w:asciiTheme=\"majorHAnsi\"/><w:b/><w:color w:val=\"2F5496\" w:themeColor=\"accent1\" w:themeShade=\"BF\"/><w:sz w:val=\"32\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"2\"><w:name w:val=\"heading 2\"/><w:basedOn w:val=\"1\"/><w:pPr><w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:i/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"10\"><w:name w:val=\"Heading 1 Char\"/><w:link w:val=\"1\"/><w:rPr><w:b/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"Strong\"><w:name w:val=\"Strong\"/><w:rPr><w:b/></w:rPr></w:style>");
    parts["comments.xml"] = root("comments", "<w:comment w:id=\"0\"><w:p/></w:comment>");
    Report r;
    Document d = opened(package(p("\xE8\xA6\x8B\xE5\x87\xBA\xE3\x81\x97", "<w:pStyle w:val=\"2\"/>") +
        "<w:p><w:r><w:t xml:space=\"preserve\">Body </w:t></w:r><w:commentRangeStart w:id=\"0\"/><w:r><w:rPr><w:rStyle w:val=\"Strong\"/></w:rPr><w:t>strong</w:t></w:r><w:commentRangeEnd w:id=\"0\"/><w:r><w:commentReference w:id=\"0\"/></w:r></w:p>" +
        "<w:p><w:pPr><w:pStyle w:val=\"1\"/><w:spacing w:line=\"400\" w:lineRule=\"exact\"/></w:pPr><w:r><w:rPr><w:rStyle w:val=\"Strong\"/></w:rPr><w:t>toggled</w:t></w:r><w:r><w:rPr><w:color w:val=\"auto\" w:themeColor=\"accent1\" w:themeTint=\"99\"/></w:rPr><w:t>tint</w:t></w:r></w:p><w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1985\" w:right=\"1701\" w:bottom=\"1701\" w:left=\"1701\" w:header=\"851\" w:footer=\"992\" w:gutter=\"0\"/><w:cols w:space=\"425\"/><w:docGrid w:type=\"lines\" w:linePitch=\"360\"/></w:sectPr>", parts), r);
    CHECK_EQ(words(d), std::string("見出し|Body strong|toggledtint"));
    CHECK_EQ(d.settings.language, 1041);
    CHECK_EQ(d.settings.defaults.text(prop::font), std::string("Helvetica"));
    CHECK_EQ(d.settings.defaults.text(prop::fontEast), std::string("Hiragino Mincho ProN"));
    CHECK_NEAR(d.settings.defaults.get(prop::size), 10.5, 1e-9);
    CHECK_NEAR(d.settings.defaultTab, 42, 1e-9);
    Props h = lookAt(d, 0);                       // through two styles, the theme and the defaults
    CHECK(h.get(prop::bold) == 1 && h.get(prop::italic) == 1 && h.get(prop::size) == 16 && h.get(prop::outline) == 2 && h.get(prop::keepNext) == 1 && h.get(prop::spaceBefore) == 12 && h.get(prop::spaceAfter) == 0 && h.get(prop::align) == 0);
    CHECK_EQ(int(h.get(prop::color)), 0x2F5496);
    CHECK_EQ(h.text(prop::font), std::string("Georgia"));
    CHECK_EQ(d.style(lines(d)[0].paragraph->props->text(prop::style))->name, std::string("heading 2"));
    Props b = lookAt(d, 1);
    CHECK(b.get(prop::align) == 3 && b.get(prop::spaceAfter) == 8 && b.get(prop::bold) == 0);
    CHECK_NEAR(b.get(prop::lineSpacing), 259 / 240.0, 1e-9);
    CHECK(lookAt(d, 1, 8).get(prop::bold) == 1);
    CHECK(lookAt(d, 2).get(prop::bold) == 0);     // bold in both styles: off
    CHECK(lookAt(d, 2, 9).get(prop::bold) == 1);
    CHECK_EQ(int(lookAt(d, 2, 9).get(prop::color)), 0x8FAADC);                    // as Word: lighter by 40%
    CHECK(lookAt(d, 2).get(prop::lineSpacing) == 20 && lookAt(d, 2).get(prop::spacingRule) == 2);
    CHECK_NEAR(d.sections[0]->grid, 18, 1e-9);
    CHECK_NEAR(d.sections[0]->page.top, 99.25, 1e-9);
    CHECK_EQ(count(r, "stripped", "comment"), 1);
    for (const Style& s : d.styles) CHECK(s.name != "Heading 1 Char" && s.name != "Default Paragraph Font");
}
TEST(docx_word_lists) {
    Parts parts;
    std::string levels;
    for (int l = 0; l < 3; ++l) levels += "<w:lvl w:ilvl=\"" + std::to_string(l) + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"" + (l == 0 ? "decimal" : l == 1 ? "lowerLetter" : "bullet") + "\"/>" + (l == 1 ? "<w:pStyle w:val=\"LB\"/>" : "") + "<w:lvlText w:val=\"" + (l == 0 ? "%1." : l == 1 ? "%1.%2)" : "\xEF\x82\xB7") + "\"/><w:pPr><w:ind w:left=\"" + std::to_string(720 * (l + 1)) + "\" w:hanging=\"360\"/></w:pPr>" + (l == 2 ? "<w:rPr><w:rFonts w:ascii=\"Symbol\" w:hAnsi=\"Symbol\"/></w:rPr>" : "") + "</w:lvl>";
    parts["numbering.xml"] = root("numbering", "<w:abstractNum w:abstractNumId=\"0\"><w:nsid w:val=\"11AA22BB\"/>" + levels + "</w:abstractNum><w:abstractNum w:abstractNumId=\"1\"><w:nsid w:val=\"33AA22BB\"/><w:numStyleLink w:val=\"Outline\"/></w:abstractNum>"
        "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num><w:num w:numId=\"2\"><w:abstractNumId w:val=\"0\"/><w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"1\"/></w:lvlOverride></w:num><w:num w:numId=\"3\"><w:abstractNumId w:val=\"0\"/><w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"7\"/></w:lvlOverride></w:num><w:num w:numId=\"4\"><w:abstractNumId w:val=\"1\"/></w:num>");
    parts["styles.xml"] = root("styles", "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/></w:style><w:style w:type=\"numbering\" w:styleId=\"Outline\"><w:name w:val=\"Outline\"/><w:pPr><w:numPr><w:numId w:val=\"1\"/></w:numPr></w:pPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"LB\"><w:name w:val=\"List B\"/><w:pPr><w:numPr><w:numId w:val=\"1\"/></w:numPr><w:ind w:left=\"2000\"/></w:pPr></w:style>");
    auto item = [](const char* num, int level, const std::string& more = "") { return p("x", "<w:numPr><w:ilvl w:val=\"" + std::to_string(level) + "\"/><w:numId w:val=\"" + num + "\"/></w:numPr>" + more); };
    Report r;
    Document d = opened(package(item("1", 0) + item("1", 2) + item("2", 0) + item("2", 0) + item("3", 0) + item("4", 1) + p("style", "<w:pStyle w:val=\"LB\"/>") + p("off", "<w:pStyle w:val=\"LB\"/><w:numPr><w:numId w:val=\"0\"/></w:numPr>") + item("1", 0, "<w:ind w:left=\"0\" w:firstLine=\"0\"/>"), parts), r);
    auto e = lines(d);
    auto props = [&](std::size_t i) { return *e[i].paragraph->props; };
    CHECK_EQ(e.size(), 9u);
    std::string id = props(0).text(prop::listId);
    const List* l = d.list(id);
    CHECK(l && l->levels.size() == 3);
    if (l) { CHECK_EQ(l->levels[1].format, 2); CHECK(l->levels[1].text == u"%1.%2)" && l->levels[2].text == u"\u2022"); CHECK_NEAR(l->levels[1].indent, 54, 1e-9); CHECK_NEAR(l->levels[1].hanging, 18, 1e-9); }
    CHECK(props(1).get(prop::listLevel) == 3 && !props(1).has(prop::left) && !props(1).has(prop::indent));
    CHECK(props(2).text(prop::listId) == id && props(2).get(prop::listRestart) == 1 && props(3).get(prop::listRestart) == 0);
    CHECK(props(4).text(prop::listId) != id && d.list(props(4).text(prop::listId))->levels[0].start == 7);
    CHECK(d.list(props(5).text(prop::listId)) != nullptr);
    CHECK(props(6).get(prop::listLevel) == 2 && props(6).get(prop::left) == 100);          // the level that names the style; its own indent
    CHECK(props(7).text(prop::listId).empty());
    CHECK(props(8).has(prop::left) && props(8).get(prop::left) == 0 && props(8).get(prop::indent) == 0);
}
TEST(docx_word_changes_and_fields) {
    std::string field = "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> PA</w:instrText></w:r><w:r><w:instrText>GE  \\* ROMAN </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:rPr><w:b/></w:rPr><w:t>IV</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
    std::string toc = "<w:sdt><w:sdtPr><w:docPartObj><w:docPartGallery w:val=\"Table of Contents\"/></w:docPartObj></w:sdtPr><w:sdtContent>" + p("Contents") + "<w:p><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText> TOC \\o \"1-3\" \\h </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:hyperlink w:anchor=\"_Toc1\"><w:r><w:t>One</w:t></w:r><w:r><w:tab/></w:r>"
        "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText> PAGEREF _Toc1 \\h </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>1</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:hyperlink></w:p>" + p("Two") + "<w:p><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p></w:sdtContent></w:sdt>";
    Report r;
    Document d = opened(package("<w:p>" + field + "<w:fldSimple w:instr=\" NUMPAGES \"><w:r><w:t>9</w:t></w:r></w:fldSimple><w:fldSimple w:instr=\"DATE \\@ &quot;MMMM d, yyyy&quot;\"><w:r><w:t>May 1, 2026</w:t></w:r></w:fldSimple><w:fldSimple w:instr=\"MERGEFIELD Name\"><w:r><w:t>Ann</w:t></w:r></w:fldSimple></w:p>"
        "<w:p><w:r><w:t>a</w:t></w:r><w:ins w:id=\"1\" w:author=\"x\"><w:r><w:t>b</w:t></w:r></w:ins><w:del w:id=\"2\" w:author=\"x\"><w:r><w:delText>c</w:delText></w:r></w:del></w:p>"
        "<w:p><w:pPr><w:rPr><w:del w:id=\"3\" w:author=\"x\"/></w:rPr></w:pPr><w:r><w:t>joined</w:t></w:r></w:p>" + p(" up") + toc +
        "<w:p><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText> HYPERLINK \"https://4d.com/\" \\l \"top\" </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>4D</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r><w:r><w:t>.</w:t></w:r></w:p>"
        "<w:p><w:r><w:rPr><w:vanish/></w:rPr><w:t>hidden</w:t></w:r><w:sdt><w:sdtPr><w:tag w:val=\"x\"/></w:sdtPr><w:sdtContent><w:r><w:t>kept</w:t></w:r></w:sdtContent></w:sdt><w:r><w:noBreakHyphen/><w:sym w:font=\"Wingdings\" w:char=\"F0FC\"/><w:br/><w:cr/></w:r><m:oMath><m:r><m:t>x=1</m:t></m:r></m:oMath></w:p>"), r);
    auto e = lines(d);
    using K = Object::Kind;
    CHECK_EQ(e.size(), 7u);
    if (e.size() != 7) { std::printf("%s\n", words(d).c_str()); return; }
    const auto& o = e[0].paragraph->objects;
    CHECK_EQ(o.size(), 3u);
    CHECK(o[0]->kind == K::pageNumber && o[0]->numberFormat == 4 && e[0].paragraph->runs[0].props->get(prop::bold) == 1);
    CHECK(o[1]->kind == K::pageCount && o[2]->kind == K::dateTime && o[2]->dateFormat == 5 && o[2]->cached == "May 1, 2026");
    CHECK_EQ(toUtf8(e[1].paragraph->text), std::string("ab"));
    CHECK_EQ(toUtf8(e[2].paragraph->text), std::string("joined up"));
    CHECK(e[4].paragraph->objects.size() == 1 && e[4].paragraph->objects[0]->kind == K::toc);
    CHECK_EQ(e[4].paragraph->objects[0]->cached, std::string("One\t1\nTwo"));
    CHECK(e[5].paragraph->runs[0].link && e[5].paragraph->runs[0].link->target == "https://4d.com/#top" && e[5].paragraph->runs[0].length == 2 && !e[5].paragraph->runs[1].link);
    CHECK_EQ(toUtf8(e[6].paragraph->text), std::string("kept\u2011\u2713\n\nx=1"));
    CHECK_EQ(count(r, "stripped", "revision"), 3);
    CHECK_EQ(count(r, "stripped", "hiddenText"), 1);
    CHECK_EQ(count(r, "unresolvedFields", "MERGEFIELD"), 1);
    CHECK_EQ(count(r, "degraded", "equation"), 1);
}
TEST(docx_links) {
    Report r;
    Document d = opened(package("<w:p><w:bookmarkStart w:id=\"4\" w:name=\"here\"/><w:r><w:t>t</w:t></w:r><w:hyperlink r:id=\"a\"><w:r><w:t>u</w:t></w:r></w:hyperlink><w:bookmarkEnd w:id=\"4\"/><w:hyperlink w:anchor=\"here\"><w:r><w:t>v</w:t></w:r></w:hyperlink><w:hyperlink r:id=\"b\"><w:r><w:t>w</w:t></w:r></w:hyperlink><w:hyperlink r:id=\"c\"><w:r><w:t>x</w:t></w:r></w:hyperlink></w:p>", {},
        hyperlink("a", "mailto:a@example.com") + hyperlink("b", " java&#10;script:alert(1)") + hyperlink("c", "file:///C:/My%20Files/a.docx")), r);
    const Paragraph& q = *lines(d)[0].paragraph;
    CHECK_EQ(toUtf8(q.text), std::string("tuvwx"));
    CHECK(q.runAt(2).link->type == 1 && q.runAt(3).link->type == 3 && q.runAt(3).link->target == "here" && !q.runAt(4).link);
    CHECK(q.runAt(5).link->type == 2 && q.runAt(5).link->target == "C:/My Files/a.docx");
    CHECK(q.bookmarks.size() == 1 && q.bookmarks[0].name == "here" && q.bookmarks[0].first == 0 && q.bookmarks[0].last == 2);
    CHECK_EQ(count(r, "stripped", "unsafeLink"), 1);
}
TEST(docx_tables) {
    Parts parts;
    parts["styles.xml"] = root("styles", "<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal\"><w:name w:val=\"Normal Table\"/><w:tblPr><w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/><w:left w:w=\"108\" w:type=\"dxa\"/><w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"108\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr></w:style>"
        "<w:style w:type=\"table\" w:styleId=\"Grid4\"><w:name w:val=\"Grid Table 4\"/><w:basedOn w:val=\"TableNormal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr><w:tblPr><w:tblStyleRowBandSize w:val=\"1\"/><w:tblBorders><w:top w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/><w:left w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/><w:bottom w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/><w:right w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/><w:insideH w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/><w:insideV w:val=\"single\" w:sz=\"8\" w:color=\"00FF00\"/></w:tblBorders></w:tblPr>"
        "<w:tblStylePr w:type=\"firstRow\"><w:rPr><w:b/><w:color w:val=\"FFFFFF\"/></w:rPr><w:tcPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"112233\"/></w:tcPr></w:tblStylePr><w:tblStylePr w:type=\"band1Horz\"><w:tcPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"EEEEEE\"/></w:tcPr></w:tblStylePr></w:style>");
    auto cell = [](const std::string& props, const std::string& in) { return "<w:tc><w:tcPr>" + props + "</w:tcPr>" + in + "</w:tc>"; };
    std::string inner = "<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"600\"/></w:tblGrid><w:tr>" + cell("", p("in")) + "</w:tr></w:tbl><w:p/>";
    Report r;
    Document d = opened(package("<w:tbl><w:tblPr><w:tblStyle w:val=\"Grid4\"/><w:tblW w:w=\"0\" w:type=\"auto\"/><w:jc w:val=\"center\"/><w:tblLook w:val=\"04A0\"/></w:tblPr><w:tblGrid><w:gridCol w:w=\"1000\"/><w:gridCol w:w=\"2000\"/><w:gridCol w:w=\"3000\"/></w:tblGrid>"
        "<w:tr><w:trPr><w:cantSplit/><w:trHeight w:val=\"400\"/><w:tblHeader/></w:trPr>" + cell("<w:gridSpan w:val=\"2\"/>", p("head")) + cell("", p("h2")) + "</w:tr>"
        "<w:tr>" + cell("<w:vMerge w:val=\"restart\"/><w:vAlign w:val=\"center\"/>", p("tall")) + cell("", inner) + cell("<w:tcBorders><w:top w:val=\"nil\"/><w:left w:val=\"nil\"/><w:bottom w:val=\"nil\"/><w:right w:val=\"nil\"/></w:tcBorders>", p("c")) + "</w:tr>"
        "<w:tr>" + cell("<w:vMerge/>", "<w:p/>") + cell("", p("e")) + cell("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"ABCDEF\"/>", p("f")) + "</w:tr></w:tbl>" + p("after"), parts), r);
    CHECK_EQ(words(d), std::string("head|h2|tall|in||c|e|f|after"));
    const Table* t = tableAt(d, {}, {0, {0}});
    CHECK(t && t->rows.size() == 3 && t->columns == std::vector<double>({50, 100, 150}));
    if (!t || t->rows.size() != 3) return;
    CHECK(t->headerRows == 1 && t->align == 1 && t->rows[0].height == 20 && t->rows[0].rule == 1);
    const Cell &h = t->rows[0].cells[0], &tall = t->rows[1].cells[0];
    CHECK(h.colSpan == 2 && h.shading == 0x112233 && h.border == 1 && h.borderColor == 0x00FF00 && h.margins[1] == 5.4 && t->rows[0].cells[1].covered);
    CHECK(tall.rowSpan == 2 && tall.vertical == 1 && tall.shading == 0xEEEEEE && t->rows[2].cells[0].covered);
    CHECK(t->rows[1].cells[2].border == 0 && t->rows[2].cells[1].shading == -1 && t->rows[2].cells[2].shading == 0xABCDEF);
    CHECK(t->rows[1].cells[1].content.items[0].index() == 1);
    CHECK(lookAt(d, 0).get(prop::bold) == 1 && lookAt(d, 0).get(prop::color) == 0xFFFFFF && lookAt(d, 2).get(prop::bold) == 0);
}
TEST(docx_pictures) {
    Parts parts;
    parts["media/image1.png"] = png();
    std::string rels = "<Relationship Id=\"image1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/image1.png\"/><Relationship Id=\"web\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"https://example.com/a.png\" TargetMode=\"External\"/>";
    parts["header1.xml"] = root("hdr", "<w:p><w:r>" + drawn("anchor behindDoc=\"1\"", "<wp:positionH relativeFrom=\"page\"><wp:posOffset>127000</wp:posOffset></wp:positionH><wp:positionV relativeFrom=\"page\"><wp:posOffset>254000</wp:posOffset></wp:positionV><wp:wrapNone/>") + "</w:r></w:p>");
    std::string box = "<mc:AlternateContent><mc:Choice Requires=\"wps\"><w:drawing><wp:anchor><wp:extent cx=\"100\" cy=\"100\"/><a:graphic><a:graphicData uri=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\"><wps:wsp><wps:txbx><w:txbxContent>" + p("boxed") + "</w:txbxContent></wps:txbx></wps:wsp></a:graphicData></a:graphic></wp:anchor></w:drawing></mc:Choice><mc:Fallback><w:pict><v:shape><v:textbox><w:txbxContent>" + p("twice") + "</w:txbxContent></v:textbox></v:shape></w:pict></mc:Fallback></mc:AlternateContent>";
    std::string chart = "<w:drawing><wp:inline><wp:extent cx=\"1\" cy=\"1\"/><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"/></a:graphic></wp:inline></w:drawing>";
    Bytes z = package("<w:p><w:r>" + drawn("inline", "") + "</w:r><w:r><w:pict><v:shape style=\"width:30pt;height:.5in\"><v:imagedata r:id=\"image1\" o:title=\"x\"/></v:shape></w:pict></w:r><w:r>" + drawn("inline", "", "web") + "</w:r><w:r>" + chart + "</w:r><w:r>" + box + "</w:r></w:p>" + p("next", "<w:pageBreakBefore/>") +
        "<w:p><w:r><w:t>anchor</w:t>" + drawn("anchor", "<wp:positionH relativeFrom=\"margin\"><wp:align>right</wp:align></wp:positionH><wp:positionV relativeFrom=\"margin\"><wp:posOffset>127000</wp:posOffset></wp:positionV><wp:wrapSquare wrapText=\"bothSides\"/>") + "</w:r></w:p><w:sectPr><w:headerReference w:type=\"default\" r:id=\"header1\"/><w:pgSz w:w=\"12000\" w:h=\"16000\"/><w:pgMar w:top=\"1000\" w:right=\"1000\" w:bottom=\"1000\" w:left=\"1000\" w:header=\"500\" w:footer=\"500\" w:gutter=\"0\"/></w:sectPr>",
        {}, rels + "<Relationship Id=\"header1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/header\" Target=\"header1.xml\"/>");
    {   // the package again, with the parts under names of their own
        ZipReader in;
        CHECK(in.open(z) == ZipReader::Status::ok);
        ZipWriter out;
        for (const std::string& n : in.names()) out.add(n, in.text(n));
        out.add("word/media/image1.png", parts["media/image1.png"]);
        out.add("word/header1.xml", parts["header1.xml"]);
        out.add("word/_rels/header1.xml.rels", "<Relationships>" + rels + "</Relationships>");
        z = out.finish();
    }
    Report r;
    Document d = opened(z, r);
    auto e = lines(d);
    CHECK_EQ(words(d), std::string("\uFFFC\uFFFC|boxed|next|anchor"));
    const auto& o = e[0].paragraph->objects;
    CHECK_EQ(o.size(), 2u);
    if (o.size() == 2) {
        CHECK(o[0]->width == 100 && o[0]->height == 50 && o[0]->alt == "A picture" && o[0]->rotation == 90 && o[0]->crop[3] == 0.1);
        CHECK(o[1]->width == 30 && o[1]->height == 36 && o[1]->asset == o[0]->asset);
    }
    CHECK_EQ(d.pictures.size(), 2u);
    if (d.pictures.size() == 2) {
        const PagePicture &a = d.pictures[0], &b = d.pictures[1];
        CHECK(a.page == -10 && a.behind && a.x == 10 && a.y == 20);
        CHECK(b.page == 2 && b.wrap == 1 && !b.behind);
        CHECK_NEAR(b.x, 450, 1e-6); CHECK_NEAR(b.y, 60, 1e-6);
    }
    CHECK(count(r, "stripped", "externalPicture") == 1 && count(r, "stripped", "chart") == 1 && count(r, "degraded", "textBox") == 1);
    CHECK_EQ(d.assets.size(), 1u);
}
TEST(docx_sections_and_notes) {
    Parts parts;
    parts["header1.xml"] = root("hdr", p("odd")); parts["header2.xml"] = root("hdr", p("even")); parts["header3.xml"] = root("hdr", p("first")); parts["footer1.xml"] = root("ftr", p("new foot"));
    parts["settings.xml"] = root("settings", "<w:mirrorMargins/><w:evenAndOddHeaders/>");
    parts["footnotes.xml"] = root("footnotes", "<w:footnote w:type=\"separator\" w:id=\"-1\"><w:p/></w:footnote><w:footnote w:id=\"2\"><w:p><w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteRef/></w:r><w:r><w:t xml:space=\"preserve\"> The note.</w:t></w:r></w:p></w:footnote>");
    parts["endnotes.xml"] = root("endnotes", "<w:endnote w:id=\"1\">" + p("At the end.") + "</w:endnote>");
    std::string page = "<w:pgSz w:w=\"12240\" w:h=\"15840\"/><w:pgMar w:top=\"1440\" w:right=\"720\" w:bottom=\"1440\" w:left=\"1440\" w:header=\"720\" w:footer=\"720\" w:gutter=\"200\"/>";
    Report r;
    Document d = opened(package("<w:p><w:pPr><w:sectPr><w:headerReference w:type=\"default\" r:id=\"header1\"/><w:headerReference w:type=\"even\" r:id=\"header2\"/><w:headerReference w:type=\"first\" r:id=\"header3\"/>" + page + "<w:pgNumType w:fmt=\"lowerRoman\" w:start=\"3\"/><w:cols w:num=\"2\" w:sep=\"1\" w:space=\"720\"/><w:titlePg/></w:sectPr></w:pPr><w:r><w:t>one</w:t></w:r><w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteReference w:id=\"2\"/></w:r><w:r><w:endnoteReference w:id=\"1\"/></w:r></w:p>" +
        "<w:p><w:r><w:rPr><w:em w:val=\"comma\"/></w:rPr><w:t>a</w:t></w:r><w:r><w:rPr><w:eastAsianLayout w:id=\"1\" w:vert=\"1\"/></w:rPr><w:t>12</w:t></w:r><w:r><w:ruby><w:rubyPr><w:rubyAlign w:val=\"distributeSpace\"/></w:rubyPr><w:rt><w:r><w:t>yomi</w:t></w:r></w:rt><w:rubyBase><w:r><w:t>base</w:t></w:r></w:rubyBase></w:ruby></w:r></w:p><w:sectPr><w:footerReference w:type=\"default\" r:id=\"footer1\"/><w:type w:val=\"oddPage\"/>" + page + "<w:textDirection w:val=\"tbRl\"/></w:sectPr>", parts), r);
    CHECK_EQ(d.sections.size(), 2u);
    if (d.sections.size() != 2) return;
    const Section &a = *d.sections[0], &b = *d.sections[1];
    auto story = [](const Section& s, int f) { return toUtf8(Flat(s.stories[std::size_t(f)]).text({0, 100})); };
    CHECK(story(a, frameRightHeader) == "odd" && story(a, frameLeftHeader) == "even" && story(a, frameFirstHeader) == "first" && story(a, frameRightFooter).empty());
    CHECK(story(b, frameRightHeader) == "odd" && story(b, frameLeftHeader) == "even" && story(b, frameRightFooter) == "new foot");      // goes on from the section before
    CHECK(a.page.differentFirst && a.page.differentSides && a.page.facing && a.page.binding == 10 && !b.page.differentFirst);
    CHECK(a.columns == 2 && a.separator && a.columnSpace == 36 && a.numberFormat == 3 && d.settings.firstPage == 3);
    CHECK(b.start == 3 && b.writing == Writing::verticalRl && !b.firstNumber);
    const Paragraph &one = *lines(d)[0].paragraph, &two = *lines(d)[1].paragraph;
    CHECK(one.objects.size() == 2 && toUtf8(Flat(*one.objects[0]->note).text({0, 100})) == "The note." && toUtf8(Flat(*one.objects[1]->note).text({0, 100})) == "At the end.");
    CHECK(two.runAt(1).props->get(prop::emphasis) == 1 && two.runAt(3).props->get(prop::tateChuYoko) == 1 && two.runAt(4).ruby && two.runAt(4).ruby->text == u"yomi" && two.runAt(4).ruby->align == 1);
    CHECK_EQ(count(r, "degraded", "endnote"), 1);
}
// LibreOffice: start and end instead of left and right; every property spelled out. Google Docs: names like Table1, zero values, controls around tables.
// Pages: no compatibility mode, styles "Body" and "Default", frames of text without theme. Python and others: another prefix for the namespace.
TEST(docx_of_other_programs) {
    Parts lo;
    lo["styles.xml"] = root("styles", "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Liberation Serif\" w:hAnsi=\"Liberation Serif\" w:eastAsia=\"Noto Serif CJK SC\" w:cs=\"Lohit\"/><w:kern w:val=\"2\"/><w:sz w:val=\"24\"/><w:szCs w:val=\"24\"/><w:lang w:val=\"fr-FR\" w:eastAsia=\"zh-CN\" w:bidi=\"hi-IN\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:suppressAutoHyphens w:val=\"true\"/></w:pPr></w:pPrDefault></w:docDefaults><w:style w:type=\"paragraph\" w:styleId=\"Normal\" w:default=\"1\"><w:name w:val=\"Normal\"/><w:qFormat/><w:pPr><w:widowControl/><w:bidi w:val=\"0\"/></w:pPr></w:style>");
    Report r;
    Document d = opened(package("<w:p><w:pPr><w:pStyle w:val=\"Normal\"/><w:bidi w:val=\"0\"/><w:spacing w:before=\"0\" w:after=\"0\"/><w:ind w:start=\"567\" w:end=\"200\" w:hanging=\"0\"/><w:jc w:val=\"end\"/></w:pPr><w:r><w:rPr><w:b/><w:bCs/><w:b w:val=\"false\"/></w:rPr><w:t>LO</w:t></w:r></w:p>", lo), r);
    CHECK_EQ(d.settings.language, 1036);
    CHECK(d.settings.defaults.text(prop::font) == "Liberation Serif" && d.settings.defaults.get(prop::size) == 12);
    CHECK_NEAR(lookAt(d, 0).get(prop::left), 28.35, 1e-9);
    CHECK(lookAt(d, 0).get(prop::align) == 2 && lookAt(d, 0).get(prop::bold) == 0 && lookAt(d, 0).get(prop::right) == 10);
    json::Value fonts = r.toJson()["substitutedFonts"];
    CHECK(fonts.size() == 1 && fonts.items()[0]["requested"].string() == "Liberation Serif");

    d = opened(package("<w:p><w:pPr><w:pageBreakBefore w:val=\"0\"/><w:pBdr><w:top w:space=\"0\" w:sz=\"0\" w:val=\"nil\"/><w:between w:val=\"nil\"/></w:pBdr><w:shd w:fill=\"auto\" w:val=\"clear\"/><w:ind w:left=\"0\" w:firstLine=\"0\"/><w:rPr/></w:pPr><w:r><w:rPr><w:rtl w:val=\"0\"/></w:rPr><w:t xml:space=\"preserve\">Google</w:t></w:r></w:p>"
        "<w:sdt><w:sdtPr><w:lock w:val=\"contentLocked\"/><w:tag w:val=\"goog_rdk_0\"/></w:sdtPr><w:sdtContent><w:tbl><w:tblPr><w:tblStyle w:val=\"Table1\"/><w:tblW w:w=\"9360.0\" w:type=\"dxa\"/><w:tblLayout w:type=\"fixed\"/><w:tblLook w:val=\"0600\"/></w:tblPr><w:tblGrid><w:gridCol w:w=\"4680\"/><w:gridCol w:w=\"4680\"/></w:tblGrid><w:tr><w:trPr><w:cantSplit w:val=\"0\"/></w:trPr><w:tc>" + p("g1") + "</w:tc><w:tc>" + p("g2") + "</w:tc></w:tr></w:tbl></w:sdtContent></w:sdt>" + p("")), r);
    CHECK_EQ(words(d), std::string("Google|g1|g2|"));
    CHECK(lines(d)[0].paragraph->props->empty() && lines(d)[0].paragraph->runs[0].props->empty());

    ZipWriter z;                                  // the main part elsewhere, another prefix, no styles
    z.add("_rels/.rels", "<Relationships><Relationship Id=\"x\" Type=\"http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument\" Target=\"/main/doc.xml\"/></Relationships>");
    z.add("main/doc.xml", "<ns0:document xmlns:ns0=\"http://purl.oclc.org/ooxml/wordprocessingml/main\"><ns0:body><ns0:p><ns0:pPr><ns0:ind ns0:left=\"1in\"/></ns0:pPr><ns0:r><ns0:t>Strict &#x6F22;&amp;</ns0:t></ns0:r></ns0:p></ns0:body></ns0:document>");
    d = opened(z.finish(), r);
    CHECK_EQ(words(d), std::string("Strict 漢&"));
    CHECK_NEAR(lookAt(d, 0).get(prop::left), 72, 1e-9);

    // Pages: a color for an underline that is not there, and strike with dstrike off after it.
    d = opened(package("<w:p><w:r><w:rPr><w:strike w:val=\"1\"/><w:dstrike w:val=\"0\"/><w:u w:color=\"ffffff\"/></w:rPr><w:t>Pages</w:t></w:r></w:p><w:p><w:r><w:rPr><w:u/><w:strike w:val=\"0\"/><w:dstrike w:val=\"0\"/></w:rPr><w:t>x</w:t></w:r></w:p>"), r);
    CHECK(lookAt(d, 0).get(prop::underline) == 0 && lookAt(d, 0).get(prop::strike) == 1);
    CHECK(lookAt(d, 1).get(prop::underline) == 1 && lookAt(d, 1).get(prop::strike) == 0);

    // Paragraphs that share a frame, and a style that takes the space between its paragraphs away.
    std::string frame = "<w:pBdr><w:top w:val=\"single\" w:sz=\"4\" w:space=\"1\" w:color=\"auto\"/><w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"1\" w:color=\"auto\"/></w:pBdr>";
    d = opened(package(p("a", frame + "<w:spacing w:after=\"200\"/><w:contextualSpacing/>") + p("b", frame + "<w:spacing w:after=\"200\"/>")), r);
    CHECK(lookAt(d, 0).get(prop::borderTop) == 1 && lookAt(d, 0).get(prop::borderBottom) == 0 && lookAt(d, 1).get(prop::borderTop) == 0 && lookAt(d, 1).get(prop::borderBottom) == 1);
    CHECK(lookAt(d, 0).get(prop::spaceAfter) == 0 && lookAt(d, 1).get(prop::spaceAfter) == 10 && lookAt(d, 0).get(prop::borderStyle) == 10);
}
TEST(docx_numbers_in_any_locale) {
    std::string old = std::setlocale(LC_NUMERIC, nullptr);
    std::setlocale(LC_NUMERIC, "de_DE.UTF-8");
    Document d = opened(package(p("a", "<w:ind w:left=\"12.5pt\" w:right=\"+100.0\" w:firstLine=\"-1.5e1pt\"/>")));
    Bytes b = writeDocx(sampleDocument(), {}, *std::make_unique<Report>());
    compare(sampleDocument(), opened(b));
    std::setlocale(LC_NUMERIC, old.c_str());
    CHECK_NEAR(lookAt(d, 0).get(prop::left), 12.5, 1e-9);
    CHECK_NEAR(lookAt(d, 0).get(prop::right), 5, 1e-9);
    CHECK_NEAR(lookAt(d, 0).get(prop::indent), -15, 1e-9);
}
TEST(docx_right_to_left) {
    Document d = opened(package(p("a", "<w:bidi/><w:ind w:left=\"200\" w:right=\"400\"/>") + p("b", "<w:bidi/><w:jc w:val=\"right\"/>")));
    CHECK(lookAt(d, 0).get(prop::rtl) == 1 && lookAt(d, 0).get(prop::align) == 2 && lookAt(d, 0).get(prop::left) == 20 && lookAt(d, 0).get(prop::right) == 10);
    CHECK(lookAt(d, 1).get(prop::align) == 0);
}

// ---- changed by another program, and hostile files --------------------------------------------------------------------
namespace {
Bytes changed(const Bytes& b, const std::string& part, const std::function<void(std::string&)>& fn) {
    ZipReader z;
    ZipWriter out;
    if (z.open(b) != ZipReader::Status::ok) return {};
    for (const std::string& n : z.names()) { std::string s = z.text(n); if (n == part) fn(s); out.add(n, s); }
    return out.finish();
}
void swap(std::string& s, const std::string& a, const std::string& b) { std::size_t i = s.find(a); CHECK(i != s.npos); if (i != s.npos) s.replace(i, a.size(), b); }
}  // namespace
TEST(docx_visible_text_counts) {                  // DOC-3
    Bytes b = writeDocx(sampleDocument(), {}, *std::make_unique<Report>());
    Report r;
    Document d = opened(changed(b, "word/document.xml", [](std::string& s) { swap(s, "128,000", "999"); swap(s, "First item", "Edited item"); }), r);
    CHECK_EQ(count(r, "stripped", "changedReference"), 1);
    int fields = 0, expressions = 0;
    eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { fields += o->kind == Object::Kind::field; expressions += o->kind == Object::Kind::expression; });
    CHECK(fields == 0 && expressions == 1);
    CHECK(words(d).find("The end.\uFFFC\uFFFC999\uFFFC") != std::string::npos);

    Report q;                                     // the control is gone
    d = opened(changed(b, "word/document.xml", [](std::string& s) { std::size_t a = s.find("<w:sdt>"), e = s.find("</w:sdt>"); s.erase(a, e + 8 - a); }), q);
    CHECK_EQ(count(q, "stripped", "orphanedReference"), 1);

    Report t;                                     // without the 4D part the values stay as text, never as something live
    d = opened(changed(b, "customXml/item1.xml", [](std::string& s) { s = "<x/>"; }), t);
    eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { CHECK(!o->reference()); });
    CHECK_EQ(count(t, "stripped", "orphanedReference"), 2);
    CHECK(words(d).find("128,000") != std::string::npos);

    Report u;                                     // a page size that was changed wins over the exact one
    d = opened(changed(b, "word/document.xml", [](std::string& s) { swap(s, "w:w=\"11906\"", "w:w=\"10000\""); }), u);
    CHECK_NEAR(d.sections[0]->page.width, 500, 1e-9);
    CHECK_EQ(count(u, "stripped", "outdated4DData"), 1);
}
TEST(docx_codes_and_losses) {
    WriteOptions o;
    o.references = true;
    Report w;
    Bytes b = writeDocx(sampleDocument(), o, w);
    ZipReader z;
    z.open(b);
    CHECK(z.text("word/document.xml").find("\u00AB[Invoices]Total\u00BB") != std::string::npos);
    compare(sampleDocument(), opened(b));         // codes on the page, the same document when it is read

    Document d = sampleDocument();
    d.pictures[0].page = 99;
    d.foreign["word/charts/chart1.xml"] = {1};
    Report v;
    writeDocx(d, {}, v);
    CHECK(count(v, "stripped", "hiddenPicture") == 1 && count(v, "stripped", "foreignPart") == 1);
}
TEST(docx_limits) {
    auto fails = [](const Bytes& b, const char* what) { Report r; Loaded l = readDocx(b, {}, r); CHECK(l.error == Err::limit); CHECK_EQ(l.text, std::string(what)); };
    std::string deep, up;
    for (int i = 0; i < 100000; ++i) { deep += "<w:sdt>"; up += "</w:sdt>"; }
    fails(package(deep + up), "nesting");
    deep.clear(); up.clear();
    for (int i = 0; i < 62; ++i) { deep += "<w:tbl><w:tr><w:tc>"; up += "</w:tc></w:tr></w:tbl>"; }
    { Report r; CHECK(readDocx(package(deep + up), {}, r).error == Err::ok); }          // deep, but allowed
    fails(package("<w:tbl><w:tr><w:tc><w:tcPr><w:gridSpan w:val=\"99999\"/></w:tcPr><w:p/></w:tc></w:tr></w:tbl>"), "table columns");
    std::string rows = "<w:tbl>";
    for (int i = 0; i <= Limits::rows; ++i) rows += "<w:tr/>";
    fails(package(rows + "</w:tbl>"), "table rows");
    std::string sections;
    for (int i = 0; i <= 10000; ++i) sections += "<w:p><w:pPr><w:sectPr/></w:pPr></w:p>";
    fails(package(sections), "sections");
    ZipWriter many;
    for (int i = 0; i < 10001; ++i) many.add("x" + std::to_string(i), "");
    fails(many.finish(), "package size");
    Report r;
    ReadOptions stop;
    stop.stop = [] { return true; };
    std::string text;
    for (int i = 0; i < 100; ++i) text += p("x");
    CHECK(readDocx(package(text), stop, r).error == Err::cancelled);
    CHECK(readDocx({}, {}, r).error != Err::ok);
    CHECK(readDocx({'P', 'K', 3, 4}, {}, r).error != Err::ok);
    CHECK(readDocx(package("<w:p>").size() ? package("<w:p>") : Bytes(), {}, r).error == Err::blob);
    CHECK(readDocx(changed(package(p("x")), "word/document.xml", [](std::string& s) { s.insert(s.find("<w:document"), "<!DOCTYPE x [<!ENTITY a \"b\">]>"); }), {}, r).error == Err::blob);
    // A style based on itself, notes in notes, endless spans.
    Parts odd;
    odd["styles.xml"] = root("styles", "<w:style w:type=\"paragraph\" w:styleId=\"A\"><w:name w:val=\"A\"/><w:basedOn w:val=\"B\"/></w:style><w:style w:type=\"paragraph\" w:styleId=\"B\"><w:name w:val=\"B\"/><w:basedOn w:val=\"A\"/></w:style>");
    odd["footnotes.xml"] = root("footnotes", "<w:footnote w:id=\"1\"><w:p><w:r><w:footnoteReference w:id=\"1\"/><w:t>n</w:t></w:r></w:p></w:footnote>");
    CHECK_EQ(lines(opened(package("<w:p><w:pPr><w:pStyle w:val=\"A\"/></w:pPr><w:r><w:footnoteReference w:id=\"1\"/><w:footnoteReference w:id=\"1\"/></w:r></w:p>", odd))).size(), 1u);
}
TEST(docx_refuses_damage) {
    Bytes b = writeDocx(sampleDocument(), {}, *std::make_unique<Report>());
    Report r;
    for (std::size_t i = 0; i < b.size(); i += 13) { Bytes c = b; c[i] ^= 0x55; readDocx(c, {}, r); }
    for (std::size_t n = 0; n < b.size(); n += 97) CHECK(readDocx(Bytes(b.begin(), b.begin() + std::ptrdiff_t(n)), {}, r).error != Err::ok);
    // Inside the parts, where the checksum of the archive does not catch it.
    ZipReader z;
    z.open(b);
    Dice x{42};
    for (const std::string& part : z.names()) {
        if (!part.ends_with(".xml") && !part.ends_with(".rels")) continue;
        std::string s = z.text(part);
        for (int k = 0; k < 60; ++k) {
            Bytes c = changed(b, part, [&](std::string& t) {
                std::size_t at = x(std::uint32_t(t.size()));
                switch (x(5)) {
                    case 0: t[at] = char(x(256)); break;
                    case 1: t.resize(at); break;
                    case 2: { std::size_t q = t.find('"', at), e = q == t.npos ? q : t.find('"', q + 1); if (e != t.npos) t.replace(q + 1, e - q - 1, x.one(3) ? "-99999999999" : x.one(2) ? "1e308" : "nan"); break; }
                    case 3: { std::size_t q = t.find('<', at), e = q == t.npos ? q : t.find('>', q); if (e != t.npos) t.erase(q, e + 1 - q); break; }
                    default: { std::size_t q = t.find("<w:", at), e = q == t.npos ? q : t.find("/>", q); if (e != t.npos && e - q < 200) t.insert(q, t.substr(q, e + 2 - q)); }
                }
            });
            Loaded l = readDocx(c, {}, r);
            if (l.error == Err::ok) writeDocx(l.document, {}, r);
        }
    }
}
TEST(docx_large) {
    Document d = Document::blank();
    Blocks b;
    for (int i = 0; i < 10000; ++i) b.items.push_back(makeParagraph(u"The quick brown fox jumps over the lazy dog, paragraph after paragraph.", share(Props().set(prop::bold, i % 2)), share(Props().set(prop::spaceAfter, 6))));
    setStoryBlocks(d, {}, 0, b);
    finish(d);
    Report r;
    Bytes z = writeDocx(d, {}, r);
    CHECK_EQ(lines(opened(z)).size(), 10000u);
}
