#include "test.h"
#include "sample.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "render/Render.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#ifndef WRITE_TEST_DATA
#define WRITE_TEST_DATA "tests/data"
#endif

using namespace wr;
namespace {
Bytes bytes(std::string_view s) { return {s.begin(), s.end()}; }
Bytes file(const char* name) { Bytes b; if (FILE* f = std::fopen((std::string(WRITE_TEST_DATA "/html/") + name).c_str(), "rb")) { for (int c; (c = std::fgetc(f)) != EOF;) b.push_back(std::uint8_t(c)); std::fclose(f); } return b; }
struct In {                                       // a page that has been read
    Report report;
    Loaded l;
    std::vector<Entry> e;
    explicit In(const Bytes& b, const ReadOptions& o = {}) : l(readHtml(b, o, report)), e(Flat(l.document, {}).entries()) {}
    explicit In(std::string_view s, const ReadOptions& o = {}) : In(bytes(s), o) {}
    std::string text() const { return toUtf8(Flat(l.document, {}).text({0, 1 << 30})); }
    const Paragraph& p(std::size_t i) const { static const Paragraph none; return i < e.size() ? *e[i].paragraph : none; }
    Props look(std::size_t i, std::int32_t at) const { return i < e.size() ? effective(l.document, p(i), &p(i).runAt(at + 1)) : Props(); }
    double prop(std::size_t i, int id) const { return i < e.size() ? effective(l.document, p(i), nullptr).get(id) : -99; }
    const Table* table(std::size_t n = 0) const { for (auto& b : l.document.sections[0]->stories[0].items) if (auto* t = std::get_if<TablePtr>(&b)) if (!n--) return t->get(); return nullptr; }
    int count(const char* loss, const char* kind) const { const json::Value v = report.toJson(); for (auto& i : v[loss].items()) if (i["kind"].string() == kind) return i["count"].integer(); return 0; }
};
// Identifiers are new after reading: compare them by the order in which they appear.
json::Value plain(const json::Value& v, std::vector<std::string>& ids, const std::string& name = {}) {
    if (v.isArray()) { json::Value a = json::Value::array(); for (auto& i : v.items()) a.push(plain(i, ids)); return a; }
    if (v.isObject()) { json::Value o = json::Value::object(); for (auto& [k, i] : v.members()) if (k != "fonts" && (k != "id" || v.has("levels") || v.has("shortcut") || v.has("name"))) o.set(k, plain(i, ids, k)); return o; }
    if (!v.isString() || (name != "id" && name != "list" && name != "style")) return v;
    auto i = std::find(ids.begin(), ids.end(), v.string());
    if (i == ids.end()) { ids.push_back(v.string()); return int(ids.size()) - 1; }
    return int(i - ids.begin());
}
std::string shape(const Document& d) { std::vector<std::string> ids; return plain(documentToJson(d), ids).dump(1); }
void changeAll(Blocks& b, const std::function<void(Paragraph&)>& f) { for (Block& k : b.items) if (auto* p = std::get_if<ParagraphPtr>(&k)) { Paragraph q = **p; f(q); *p = std::make_shared<const Paragraph>(std::move(q)); } }
void differ(const std::string& a, const std::string& b) {
    if (a == b) return;
    std::size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    std::size_t from = i > 300 ? i - 300 : 0;
    std::printf("--- wanted\n%s\n--- got\n%s\n", a.substr(from, 600).c_str(), b.substr(from, 600).c_str());
}
std::string html(const Document& d, Report* to = nullptr) { Report r; Bytes b = writeHtml(d, {}, to ? *to : r); return {b.begin(), b.end()}; }
void sameText(const std::string& got, const std::string& want) { if (got != want) std::printf("  got \"%s\"\n", json::Value(got).dump().c_str()); CHECK(got == want); }
bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// What every reader must hand over (Model.h).
bool sound(const Blocks& b, int depth = 0) {
    if (b.items.empty() || b.items.back().index() != 0 || depth > 40) return false;
    for (const Block& k : b.items) {
        if (auto* pp = std::get_if<ParagraphPtr>(&k)) {
            const Paragraph& p = **pp;
            std::int32_t n = 0;
            for (const Run& r : p.runs) n += r.length;
            if (p.runs.empty() || n != p.length() || std::size_t(std::count(p.text.begin(), p.text.end(), kObject)) != p.objects.size()) return false;
            for (char16_t c : p.text) if (c < 0x20 && c != u'\t' && c != kLineBreak && c != kPageBreak && c != kColumnBreak) return false;
            for (const Bookmark& m : p.bookmarks) if (m.first < 0 || m.last < m.first || m.last > p.length()) return false;
            for (const ObjectPtr& o : p.objects) if (o->note && !sound(*o->note, depth + 1)) return false;
        } else for (const Row& r : std::get<TablePtr>(k)->rows) { if (r.cells.size() != std::get<TablePtr>(k)->columns.size()) return false; for (const Cell& c : r.cells) if (!sound(c.content, depth + 1)) return false; }
    }
    return true;
}
bool sound(const Loaded& l) { if (l.error == Err::limit) return !l.text.empty(); if (l.error != Err::ok) return false; for (auto& s : l.document.sections) for (auto& b : s->stories) if (!sound(b)) return false; return true; }
}

TEST(html_round_trip) {
    Document d = sampleDocument();
    Report out;
    std::string s = html(d, &out);
    if (const char* p = std::getenv("HTML_OUT")) if (FILE* f = std::fopen(p, "wb")) { std::fwrite(s.data(), 1, s.size(), f); std::fclose(f); }
    In in(s);
    CHECK(in.l.error == Err::ok);
    // What HTML has no place for, each in a report: tab stops, the third level of the list (no paragraph uses it),
    // definitions of references (HTM-4: text), the page picture (a picture in the text now), the line grid, the page number format.
    {
        d.lists[0].levels.pop_back();
        PagePicture g = d.pictures[0];
        d.pictures.clear();
        Section& v = mutableSection(d, 1);
        v.grid = 0; v.numberFormat = 0;
        Paragraph q = *makeParagraph(std::u16string(1, kObject));
        Object o;
        o.kind = Object::Kind::picture; o.id = "x"; o.asset = g.asset; o.alt = g.alt; o.width = g.width; o.height = g.height;
        q.objects.push_back(std::make_shared<const Object>(o));
        v.stories[0].items.push_back(std::make_shared<const Paragraph>(q));
        changeAll(mutableSection(d, 0).stories[0], [](Paragraph& p) {
            p.props = share(Props(*p.props).unset(prop::tabs));
            for (std::int32_t at = 0, n = 0; at < p.length(); ++at) if (p.text[std::size_t(at)] == kObject) {
                const Object x = *p.objects[std::size_t(n)];
                if (x.kind == Object::Kind::picture || x.kind == Object::Kind::footnote) { ++n; continue; }
                p = spliced(p, at, at + 1, *makeParagraph(toUtf16(shownValue(x, {}))));
            }
            normalize(p);
        });
        finish(d);
    }
    differ(shape(d), shape(in.l.document));
    CHECK(shape(d) == shape(in.l.document));
    for (const char* k : {"tabStops", "listDefinition", "pagePicture", "lineGrid", "pageNumberFormat"}) CHECK(has(out.toJson()["degraded"].dump(), k));
    CHECK_EQ(in.count("degraded", "reference"), 5);
    CHECK_EQ(in.l.document.assets.size(), 2u);
    CHECK(html(in.l.document) == html(readHtml(bytes(html(in.l.document)), {}, out).document));         // settled after one round
}
TEST(html_writes_what_it_reads) {                 // formatting that the sample does not have
    Document d = Document::blank();
    d.settings.defaults.set(prop::font, std::string("Times New Roman")).set(prop::size, 11);
    d.settings.language = 1041; d.settings.defaultTab = 24; d.settings.hyphenation = true; d.settings.firstPage = 0; d.settings.linkColor = 0x112233; d.settings.widow = false;
    d.styles.push_back({"q1", "Under \"quoted\" <b>", "", true, false, Props().set(prop::underline, 1).set(prop::left, 20.0).set(prop::spaceBefore, 4.0).set(prop::italic, 1)});
    d.styles.push_back({"q2", "Key word", "", false, false, Props().set(prop::color, 0x00FF00).set(prop::backColor, 0x101010)});
    d.lists.push_back({"n1", {{4, u"(%1)", 2, 0, 40}, {0, u"\u2013", 1, 40, 20}}});
    d.lists.push_back({"n2", {{6, u"%1\u3001", 1, 0, 24}}});
    Blocks b;
    auto add = [&](const char16_t* t, Props p, Props c = {}) { b.items.push_back(makeParagraph(t, share(c), share(p))); };
    add(u"styled", Props().set(prop::style, std::string("q1")).set(prop::left, 20.0).set(prop::spaceBefore, 4.0), Props().set(prop::underline, 1).set(prop::italic, 1));
    add(u"plain in a style", Props().set(prop::style, std::string("q1")));
    add(u"key", {}, Props().set(prop::style, std::string("q2")).set(prop::color, 0x00FF00));
    add(u"two  spaces \t tab \n", {}, Props().set(prop::underline, 4).set(prop::strike, 1).set(prop::shadow, 1).set(prop::shadowColor, 0x999999));
    add(u"", {}, Props().set(prop::size, 30));
    add(u"exact", Props().set(prop::lineSpacing, 14).set(prop::spacingRule, 2).set(prop::keepLines, 1));
    add(u"at least", Props().set(prop::lineSpacing, 15).set(prop::spacingRule, 1).set(prop::outline, 8));
    add(u"\u05D0\u05D1", Props().set(prop::rtl, 1).set(prop::align, 2).set(prop::right, 9.5));
    add(u"i", Props().set(prop::listId, std::string("n1")).set(prop::listLevel, 1));
    add(u"dash", Props().set(prop::listId, std::string("n1")).set(prop::listLevel, 2).set(prop::left, 70).set(prop::indent, -10));
    add(u"ii", Props().set(prop::listId, std::string("n1")).set(prop::listLevel, 1).set(prop::outline, 3));
    add(u"between", {});
    add(u"iii", Props().set(prop::listId, std::string("n1")).set(prop::listLevel, 1));
    add(u"\u4E00", Props().set(prop::listId, std::string("n2")).set(prop::listLevel, 1));
    add(u"box", Props().set(prop::borderTop, 1).set(prop::borderStyle, 6).set(prop::borderSpace, 3).set(prop::indent, -12).set(prop::left, 12));
    add(u"a\fb\x0E" u"c", {}, Props().set(prop::emphasis, 1).set(prop::kerning, 0).set(prop::ligatures, 0).set(prop::caps, 1).set(prop::script, 2).set(prop::colorAlpha, 0.5).set(prop::color, 0x336699).set(prop::backColor, 0xFFEEDD));
    {
        Paragraph p = *makeParagraph(u"off plain red go");
        p.runs.clear();
        auto link = [](int type, const char* to) { return std::make_shared<const Link>(Link{type, to, 0, false}); };
        p.runs.push_back({4, share(Props().set(prop::linkLook, 0)), link(1, "mailto:a@example.com"), nullptr});
        p.runs.push_back({6, share({}), nullptr, nullptr});
        p.runs.push_back({4, share(Props().set(prop::color, 0xFF0000)), link(2, "other file.4ww"), nullptr});
        p.runs.push_back({2, share({}), link(3, "here it is"), nullptr});
        p.bookmarks.push_back({"k", "here it is", 3, 3});
        b.items.push_back(std::make_shared<const Paragraph>(p));
    }
    d.sections[0] = [&] { auto s = std::make_shared<Section>(*d.sections[0]); s->stories[0] = b; s->writing = Writing::horizontal; return s; }();
    finish(d);
    Report out;
    std::string s = html(d, &out);
    if (const char* p = std::getenv("HTML_OUT2")) if (FILE* f = std::fopen(p, "wb")) { std::fwrite(s.data(), 1, s.size(), f); std::fclose(f); }
    In in(s);
    Document want = d;                            // the space in the address is escaped
    want.info.title = "Untitled";
    changeAll(mutableSection(want, 0).stories[0], [](Paragraph& p) { for (Run& r : p.runs) if (r.link && r.link->type == 2) { Link l = *r.link; l.target = "other%20file.4ww"; r.link = std::make_shared<const Link>(l); } });
    want.styles[1].props = {};
    differ(shape(want), shape(in.l.document));
    CHECK(shape(want) == shape(in.l.document));
}
TEST(html_word) {
    In in(file("word.html"));
    CHECK(in.l.error == Err::ok);
    const Document& d = in.l.document;
    sameText(in.text(), std::string("Report\rChapter\rText with a term,\ta tab and marker\xEF\xBF\xBC.\r\rOne\rBelow\rTwo\rLeft\rRight\rgone"));
    CHECK_NEAR(d.sections[0]->page.left, 85.05, 0.01); CHECK_NEAR(d.sections[0]->page.headerTop, 35.4, 0.01);
    CHECK_EQ(d.style(in.p(0).props->text(prop::style))->name, std::string("Title"));
    CHECK_EQ(in.prop(0, prop::align), 1); CHECK_EQ(in.look(0, 0).get(prop::size), 20); CHECK_EQ(in.look(0, 0).get(prop::bold), 1);
    CHECK_EQ(in.prop(1, prop::outline), 1); CHECK_EQ(in.prop(1, prop::keepNext), 1); CHECK_EQ(in.look(1, 0).get(prop::size), 16);
    CHECK_EQ(in.prop(2, prop::lineSpacing), 1.5); CHECK_EQ(in.look(2, 0).get(prop::size), 10.5); CHECK_EQ(in.look(2, 0).text(prop::fontEast), std::string("Hiragino Mincho ProN"));
    CHECK_EQ(in.look(2, 13).get(prop::color), 0x1F4E79); CHECK_EQ(in.look(2, 28).get(prop::highlight), 0xFFFF00);
    CHECK_EQ(in.p(2).objects.size(), 1u);
    if (in.p(2).objects.size() == 1) CHECK(Flat(*in.p(2).objects[0]->note).text({0, 99}) == u"The note.");
    const List* l = d.list(in.p(4).props->text(prop::listId));
    CHECK(l && l->levels.size() == 2 && l->levels[0].text == u"%1." && l->levels[0].indent == 18 && l->levels[1].format == 2 && l->levels[1].text == u"%2)");
    CHECK_EQ(in.prop(5, prop::listLevel), 2); CHECK(!in.p(4).props->has(prop::left)); CHECK(!in.p(4).props->has(prop::indent));
    CHECK(in.p(6).props->text(prop::listId) == in.p(4).props->text(prop::listId));
    const Table* t = in.table();
    CHECK(t && t->columns.size() == 2 && t->rows[0].cells[1].border == 1 && t->rows[0].cells[0].margins[1] == 5.4);
    if (t) CHECK_NEAR(t->columns[0], 225.4 + 10.8 + 1, 8);
    CHECK_EQ(in.count("degraded", "revision"), 1);
}
TEST(html_google_docs) {
    In in(file("google-docs.html"));
    sameText(in.text(), std::string("Plan\rSome  bold2\r\rItem\rSub"));
    CHECK_EQ(in.prop(0, prop::outline), 2); CHECK_EQ(in.look(0, 0).get(prop::bold), 0); CHECK_EQ(in.look(0, 0).get(prop::size), 16);
    CHECK_NEAR(in.prop(0, prop::lineSpacing), 1.15, 0.001); CHECK_EQ(in.prop(0, prop::spaceBefore), 18);
    Props k = in.look(1, 7);
    CHECK_EQ(k.get(prop::color), 0xCC0000); CHECK_EQ(k.get(prop::backColor), 0xFFFF00); CHECK_EQ(k.get(prop::underline), 1); CHECK_EQ(k.get(prop::italic), 1); CHECK_EQ(k.get(prop::bold), 1);
    CHECK_EQ(in.look(1, 10).get(prop::script), 1); CHECK_EQ(in.look(1, 10).get(prop::size), 12);
    CHECK_EQ(in.prop(4, prop::listLevel), 2); CHECK(in.p(3).props->text(prop::listId) == in.p(4).props->text(prop::listId));
}
TEST(html_cocoa) {
    In in(file("cocoa.html"));
    sameText(in.text(), std::string("Plain bold red\tafter\rCentred\r\rA\rB\rEnd"));
    CHECK_EQ(in.look(0, 7).get(prop::bold), 1); CHECK_EQ(in.look(0, 0).text(prop::font), std::string("Helvetica")); CHECK_EQ(in.prop(1, prop::align), 1); CHECK(in.table() != nullptr);
}
TEST(html_cascade) {
    In in("<style>p{color:red} .a{color:blue} #x{color:green} p.a{color:#123} div > p{margin-left:1in} div p span[title~=two]{font-weight:700} p{color:gray !important;} @media print{p{display:none}} "
          "@media (max-width:100px){p{display:none}} h1+p{text-align:right} li:first-child{color:hsl(120,100%,25%)} p em{color:rgb(100% 0 0 / 50%)}</style>"
          "<h1>T</h1><p class=a id=x style='color:pink'>one</p><div><p>two <span title='one two'>b</span> <em>e</em></p></div><ul><li>g<li>h</ul>");
    CHECK_EQ(in.look(1, 0).get(prop::color), 0x808080); CHECK_EQ(in.prop(1, prop::align), 2);
    CHECK_EQ(in.prop(2, prop::left), 72); CHECK_EQ(in.look(2, 4).get(prop::bold), 1); CHECK_EQ(in.look(2, 0).get(prop::bold), 0);
    CHECK_EQ(in.look(2, 6).get(prop::color), 0xFF0000); CHECK_NEAR(in.look(2, 6).get(prop::colorAlpha), 0.5, 0.01);
    CHECK_EQ(in.look(3, 0).get(prop::color), 0x008000); CHECK_EQ(in.look(4, 0).get(prop::color), -1);
    CHECK_EQ(in.look(0, 0).get(prop::size), 24);
    CHECK_EQ(In("<p style='widows:1;orphans:1'>x").prop(0, prop::widow), 0);
    In colors("<i style='color:lightgoldenrodyellow'>a</i><i style='color:DarkSlateGrey'>a</i><i style='color:yellowgreen'>a</i><i style='color:aliceblue'>a</i><i style='color:#abc'>a</i><i style='color:nonsense'>a</i>");
    CHECK_EQ(colors.look(0, 0).get(prop::color), 0xFAFAD2); CHECK_EQ(colors.look(0, 1).get(prop::color), 0x2F4F4F); CHECK_EQ(colors.look(0, 2).get(prop::color), 0x9ACD32); CHECK_EQ(colors.look(0, 3).get(prop::color), 0xF0F8FF); CHECK_EQ(colors.look(0, 4).get(prop::color), 0xAABBCC); CHECK_EQ(colors.look(0, 5).get(prop::color), -1);
    In sizes("<p style='font-size:2em'><span style='font-size:50%'>a</span><span style='font-size:1cm'>b</span><font size=5>c</font><small>d</small></p><p style='font:italic bold 10pt/20pt Georgia,serif;text-indent:2em'>f</p>");
    CHECK_EQ(sizes.look(0, 0).get(prop::size), 12); CHECK_NEAR(sizes.look(0, 1).get(prop::size), 28.35, 0.01); CHECK_EQ(sizes.look(0, 2).get(prop::size), 18); CHECK_EQ(sizes.look(0, 3).get(prop::size), 20);
    CHECK_EQ(sizes.look(1, 0).get(prop::italic), 1); CHECK_EQ(sizes.prop(1, prop::indent), 20); CHECK_EQ(sizes.prop(1, prop::spacingRule), 1); CHECK_EQ(sizes.look(1, 0).text(prop::font), std::string("Georgia"));
}
TEST(html_space) {
    sameText(In("<p>  a \n b<b> c </b> d </p>\n <p> e<br> f <br></p><pre>x\n  y\tz\n</pre>").text(), std::string("a b c d\re\nf\rx\n  y\tz"));
    sameText(In("<p>\xE6\xBC\xA2\n\xE5\xAD\x97 \xE6\xBC\xA2</p>").text(), std::string("\xE6\xBC\xA2\xE5\xAD\x97 \xE6\xBC\xA2"));
    sameText(In("a<p>b</p>c<div><div>d</div></div><p></p><p><br></p><p>&nbsp;</p>").text(), std::string("a\rb\rc\rd\r\r\xC2\xA0"));
    CHECK_EQ(In("<p>x <span style='display:none'>secret</span><!-- c -->y<wbr>z</p>").count("stripped", "hiddenText"), 1);
    In gap("<p>a</p><div style='margin:20pt 0'><p>b</p></div>");
    CHECK_EQ(gap.prop(0, prop::spaceAfter), 12); CHECK_EQ(gap.prop(1, prop::spaceBefore), 8); CHECK_EQ(gap.prop(1, prop::spaceAfter), 20);
}
TEST(html_blocks) {
    In in("<ol start=3><li>c<ul><li>x</ul><li value=7>g</ol><p>t</p><ol start=8 type=1><li>h</ol><ol type=A><li>i</ol><blockquote>q</blockquote><hr><div style='border:1px solid red;background:#eee;padding:4pt'><p>1<p>2</div><p style='page-break-before:always'>n</p>");
    const Document& d = in.l.document;
    sameText(in.text(), std::string("c\rx\rg\rt\rh\ri\rq\r\r1\r2\rn"));
    auto id = [&](std::size_t i) { return in.p(i).props->text(prop::listId); };
    CHECK(!id(0).empty() && id(0) == id(1) && id(0) == id(2) && id(4) == id(0) && id(5) != id(0));
    CHECK(d.list(id(0)) && d.list(id(0))->levels[0].start == 3 && d.list(id(0))->levels[1].format == 0 && d.list(id(5))->levels[0].format == 3);
    CHECK_EQ(in.count("degraded", "listNumber"), 1);
    CHECK_EQ(in.prop(6, prop::left), 30); CHECK_EQ(in.prop(7, prop::borderTop), 1);
    CHECK_EQ(in.prop(8, prop::borderTop), 1); CHECK_EQ(in.prop(8, prop::borderBottom), 0); CHECK_EQ(in.prop(9, prop::borderBottom), 1); CHECK_EQ(in.prop(9, prop::borderBack), 0xEEEEEE); CHECK_EQ(in.prop(9, prop::borderColor), 0xFF0000);
    CHECK_EQ(in.prop(10, prop::pageBreakBefore), 1);
    In t("<table border=1 cellpadding=4 width=400><caption>Cap</caption><colgroup><col width=100><col></colgroup><tfoot><tr><td>f<td>f2</tfoot><thead><tr><th>A<th>B</thead><tbody><tr><td rowspan=9 bgcolor=ffeedd>1<td><table><tr><td>in</table><tr><td align=right valign=bottom>2</table>after");
    const Table* k = t.table();
    CHECK(k && k->rows.size() == 4 && k->columns.size() == 2 && k->headerRows == 1);
    if (k) {
        CHECK_EQ(k->title, std::string("Cap")); CHECK_NEAR(k->columns[0], 75, 0.1); CHECK_NEAR(k->columns[1], 225, 0.1);
        CHECK_EQ(k->rows[1].cells[0].rowSpan, 2); CHECK_EQ(k->rows[1].cells[0].shading, 0xFFEEDD); CHECK_EQ(k->rows[1].cells[0].border, 0.75); CHECK_EQ(k->rows[1].cells[0].margins[0], 3); CHECK_EQ(k->rows[2].cells[1].vertical, 2);
        CHECK(k->rows[1].cells[1].content.items[0].index() == 1);
    }
    sameText(t.text(), std::string("A\rB\r1\rin\r\r2\rf\rf2\rafter"));
    In v("<body style='writing-mode:vertical-rl'><p style='margin-block-start:5pt;margin-inline-start:7pt'>\xE7\xB8\xA6<ruby>\xE6\xBC\xA2<rp>(<rt>kan<rp>)</rp>\xE5\xAD\x97<rt>ji</ruby><span style='-webkit-text-combine:horizontal'>12</span></p>");
    CHECK(v.l.document.sections[0]->writing == Writing::verticalRl); CHECK_EQ(v.prop(0, prop::left), 7); CHECK_EQ(v.prop(0, prop::spaceBefore), 5); CHECK_EQ(v.look(0, 3).get(prop::tateChuYoko), 1);
    sameText(v.text(), std::string("\xE7\xB8\xA6\xE6\xBC\xA2\xE5\xAD\x97" "12")); CHECK(v.p(0).runs.size() == 4 && v.p(0).runs[1].ruby && v.p(0).runs[1].ruby->text == u"kan" && v.p(0).runs[2].ruby->text == u"ji");
}
TEST(html_tate_chu_yoko) {                           // nothing said: automatic, as in a new document
    In a("<p>12</p>"), b("<p style='text-combine-upright:none'>12</p>"), c("<p style='text-combine-upright:digits'>12</p>");
    CHECK_EQ(a.look(0, 0).get(prop::tateChuYoko), 2); CHECK_EQ(b.look(0, 0).get(prop::tateChuYoko), 0); CHECK_EQ(c.look(0, 0).get(prop::tateChuYoko), 2);
}
TEST(html_is_cleaned) {
    int asked = 0;
    ReadOptions o;
    const char* page = "<base href='https://example.com/a/b.html'><script>alert(1)</script><style>@import 'x.css';p::before{content:'x'}</style><p onclick='x()' onmouseover=y>a<a href=' java\tscript:alert(1)'>b</a><a href='https://e.com/'>c</a></p>"
                       "<iframe src=x>no</iframe><form action=x><input value=1>kept<select><option>o</select><button>b</button></form><object>fallback</object><img src='http://e.com/p.png' alt='pic'><img src='q.png'><svg onload=x()><script>1</script><rect width=9 height=9 /></svg><span data-wr-kind='expression' data-wr-source='QUIT 4D'>5</span><a data-wr-method=\"Boom\">m</a>";
    In in(page, o);
    sameText(in.text(), std::string("abc\rkept\rpic\xEF\xBF\xBC" "5m"));
    CHECK_EQ(in.count("stripped", "script"), 2); CHECK_EQ(in.count("stripped", "eventHandler"), 3); CHECK_EQ(in.count("stripped", "frame"), 1); CHECK_EQ(in.count("stripped", "scriptLink"), 1); CHECK_EQ(in.count("stripped", "blockedResource"), 3); CHECK_EQ(in.count("degraded", "reference"), 2); CHECK(in.count("stripped", "form") >= 3);
    eachObject(in.l.document, [](const ObjectPtr& x, const StoryRef&, std::int32_t) { CHECK(x->kind == Object::Kind::picture); });
    for (auto& e : in.e) for (const Run& r : e.paragraph->runs) if (r.link) CHECK(r.link->type != 0 && r.link->target == "https://e.com/");
    o.fetch = [&](const std::string& url) { ++asked; CHECK_EQ(url, std::string("https://example.com/a/q.png")); return Bytes{}; };
    In again(page, o);
    CHECK_EQ(asked, 1);
}
TEST(html_character_sets) {
    sameText(In("<meta charset=Shift_JIS><p>\x93\xFA\x96{\x8C\xEA").text(), std::string("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"));
    sameText(In("<meta http-equiv=Content-Type content='text/html; charset=EUC-JP'><p>\xC6\xFC\xCB\xDC").text(), std::string("\xE6\x97\xA5\xE6\x9C\xAC"));
    sameText(In("<p>caf\xE9 \x93q\x94").text(), std::string("caf\xC3\xA9 \xE2\x80\x9Cq\xE2\x80\x9D"));
    sameText(In("\xEF\xBB\xBF<meta charset=Shift_JIS><p>\xC3\xA9").text(), std::string("\xC3\xA9"));
    Bytes wide{0xFF, 0xFE};
    for (char c : std::string("<p>hi")) { wide.push_back(std::uint8_t(c)); wide.push_back(0); }
    sameText(In(wide).text(), std::string("hi"));
    sameText(In("Version:0.9\r\nStartHTML:00000097\r\nEndHTML:1\r\n<html><body>no<!--StartFragment--><b>yes</b><!--EndFragment-->no</body>").text(), std::string("yes"));
}
TEST(html_expressions) {                          // HTM-6
    Document d = Document::blank();
    Object o;
    o.kind = Object::Kind::html; o.source = "<script>go(\"<p>\")</script>";
    insertObject(d, {}, 0, o);
    CHECK(has(html(d), "\n<script>go(\"<p>\")</script>\n"));
    o.kind = Object::Kind::rtf; o.source = "{\\b x}";
    insertObject(d, {}, 0, o);
    Report r;
    CHECK(!has(html(d, &r), "\\b x")); CHECK(has(r.toJson().dump(), "rtfExpression"));
    Link l{1, "javascript:alert(1)", 0, false};
    Paragraph p = *makeParagraph(u"x</style><script>");
    p.runs[0].link = std::make_shared<const Link>(l);
    mutableSection(d, 0).stories[0].items = {std::make_shared<const Paragraph>(p)};
    d.styles.push_back({"z", "</style><script>", "", true, false, {}});
    std::string s = html(d);
    CHECK(!has(s, "javascript:")); CHECK(!has(s, "<script>")); CHECK_EQ(s.find("</style>"), s.rfind("</style>"));
}
TEST(html_damage) {
    std::string s = html(sampleDocument());
    for (std::size_t i = 0; i < s.size(); i += 61) { std::string t = s; t[i] = char(t[i] ^ 0x15); CHECK(sound(In(t).l)); }
    for (std::size_t n = 0; n < s.size(); n += 97) CHECK(sound(In(s.substr(0, n)).l));
    for (const char* f : {"word.html", "google-docs.html", "cocoa.html"}) {
        Bytes b = file(f);
        CHECK(!b.empty());
        for (std::size_t i = 0; i < b.size(); i += 23) { Bytes t = b; t[i] ^= std::uint8_t(1 + i % 255); CHECK(sound(In(t).l)); }
        for (std::size_t n = 0; n < b.size(); n += 41) CHECK(sound(In(Bytes(b.begin(), b.begin() + std::ptrdiff_t(n))).l));
    }
}
TEST(html_soup) {                                 // tags, styles and attributes in any order; what comes out can be written and read again
    static const char* tags[] = {"p", "div", "span", "table", "tr", "td", "th", "thead", "tfoot", "caption", "col", "ul", "ol", "li", "a", "b", "i", "sup", "ruby", "rt", "rb", "pre", "h2", "br", "hr", "img", "svg", "header", "section", "select", "option", "form", "template", "font", "mark", "del", "q", "math", "textarea", "o:p"};
    static const char* attributes[] = {"id=a", "href='#a'", "name=b", "role=doc-noteref href='#a'", "role=doc-backlink", "class=page-break", "data-wr-frame=left", "data-wr-end=b", "data-wr-bookmark=b", "colspan=3", "rowspan=0", "rowspan=4", "start=-5", "value=9", "width=50%", "width=30", "border=1", "align=center", "dir=rtl", "lang=ja", "src='data:image/svg+xml,<svg xmlns=%22http://www.w3.org/2000/svg%22 width=%225%22 height=%225%22/>'", "hidden"};
    static const char* styles[] = {"display:block", "display:none", "display:inline", "display:list-item", "page:s", "break-after:page", "break-before:column", "white-space:pre-wrap", "margin:auto", "margin:-9pt 3em", "padding:5%", "border:1px solid red", "border-left:none", "font-size:0", "font-size:200%", "writing-mode:vertical-lr", "list-style:none", "list-style-type:\"x\"", "mso-list:l1 level3 lfo2", "mso-tab-count:2", "mso-element:footnote", "float:left", "vertical-align:sub", "width:1e9px", "line-height:0", "line-height:1e99", "text-indent:-20pt", "background:#eee"};
    std::uint32_t seed = 7;
    auto next = [&](std::size_t n) { seed = seed * 1664525u + 1013904223u; return std::size_t(seed >> 8) % n; };
    for (int round = 0; round < 1500; ++round) {
        std::string s = round % 3 ? "" : "<meta name=generator content='4D Write'>";
        s += "<style>@page s{size:300pt 400pt;margin:20pt}</style>";
        for (int i = 0; i < 60; ++i) {
            const char* t = tags[next(std::size(tags))];
            if (!next(3)) { s += std::string("</") + t + ">"; continue; }
            s += std::string("<") + t;
            if (!next(2)) s += std::string(" ") + attributes[next(std::size(attributes))];
            if (!next(2)) s += std::string(" style='") + styles[next(std::size(styles))] + ";" + styles[next(std::size(styles))] + "'";
            s += next(2) ? "> x y\n" : ">";
        }
        In in(s);
        CHECK(sound(in.l));
        if (in.l.error != Err::ok) continue;
        In again(html(in.l.document));
        CHECK(sound(again.l));
        CHECK(again.l.error == Err::ok);
        if (round % 10 == 0) CHECK(readNative(writeNative(in.l.document)).error == Err::ok);
        if (gFailures) { std::printf("%d: %s\n", round, s.c_str()); break; }
    }
}
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SLOW_BUILD
#endif
#endif
TEST(html_bombs) {
    const double most = 60;                       // 1 to 20 s, by the computer and its load; the sanitizers cost more. This must find what never ends
    auto many = [](const char* s, int n) { std::string r; for (int i = 0; i < n; ++i) r += s; return r; };
    auto timed = [&](const char* name, const std::string& s, Err want, const char* limit = "") {
        auto t = std::chrono::steady_clock::now();
        In in(s);
        double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        if (std::getenv("HTML_TIMES")) std::printf("  %s %.2f s\n", name, seconds);
        if (in.l.error != want || in.l.text != limit || seconds > most) { std::printf("  %s: error %d \"%s\", %.1f s\n", name, int(in.l.error), in.l.text.c_str(), seconds); ++gFailures; }
    };
    timed("nested div", many("<div>", 100000), Err::limit, "nesting depth");
    timed("nested table", many("<table><tr><td>", 100000), Err::limit, "nesting depth");
    timed("nested span", many("<span>", 200) + "x", Err::ok);
    timed("open formatting", many("<p><font a=1 b=2>", 3000), Err::ok);
    timed("open formatting that differs", [&] { std::string r; for (int i = 0; i < 3000; ++i) r += "<p><font a" + std::to_string(i) + "=1>"; return r; }(), Err::limit, "nesting depth");
    timed("attributes", "<p " + [&] { std::string r; for (int i = 0; i < 200000; ++i) r += "a" + std::to_string(i) + " "; return r; }() + ">x", Err::ok);
    timed("body attributes", [&] { std::string r; for (int i = 0; i < 100000; ++i) r += "<body b" + std::to_string(i) + ">"; return r; }(), Err::ok);
    timed("wide table", "<table><tr>" + many("<td colspan=1000>", 3), Err::limit, "table columns");
    timed("big table", "<table><tr><td>" + many("<td>", 999) + many("<tr><td>x", 5000), Err::limit, "table cells");
    timed("rows", "<table>" + many("<tr>", 100001), Err::limit, "table rows");
    timed("rowspan", "<table>" + many("<tr><td rowspan=65534>", 300), Err::ok);
    timed("rules", "<style>" + many("*{color:red}", 30000) + "</style>" + many("<p>x", 30000), Err::limit, "style rules");
    timed("selectors", "<style>x " + many("div ", 40) + "p{color:red}</style>" + many("<div>", 150) + many("<p>x</p>", 2000), Err::ok);
    timed("braces", "<style>" + many("{[(", 200000) + "</style>x", Err::ok);
    timed("options", "<select>" + many("<option>", 100000), Err::ok);
    timed("siblings", "<style>x ~ p{color:red}</style>" + many("<p>x", 20000), Err::ok);
    timed("lists", many("<ul><li>x</ul><ol><li>y</ol>", 20000), Err::ok);
    timed("footnotes", "<ol><li id=n>" + many("word ", 20000) + "</ol>" + many("<a role=doc-noteref href='#n'>1</a>", 20000), Err::ok);
    timed("ruby", "<ruby>" + many("a<rt>b", 20000), Err::ok);
    timed("ruby in ruby", many("<ruby>a<rt>", 100), Err::ok);
    timed("bookmarks", many("<a name=a href='#a'>x</a>", 20000), Err::ok);
    int calls = 0;
    ReadOptions o;
    o.stop = [&] { return ++calls > 3; };
    CHECK(In(many("<p>x", 100000), o).l.error == Err::cancelled);
}
