#include "test.h"
#include "sample.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "render/Render.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>

using namespace wr;
namespace {

std::string text(const Bytes& b) { return {b.begin(), b.end()}; }
Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }
Bytes file(const std::string& name) {
#ifdef WRITE_TEST_DATA
    std::string folder = WRITE_TEST_DATA;
#else
    std::string folder = std::string(__FILE__).substr(0, std::string(__FILE__).find_last_of("/\\")) + "/data";
#endif
    std::ifstream f(folder + "/rtf/" + name, std::ios::binary);
    Bytes b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(!b.empty());
    return b;
}
struct Read { Loaded l; Report r; const Document& d() const { return l.document; } };
Read read(const Bytes& b) { Read x; x.l = readRtf(b, {}, x.r); return x; }
Read read(const std::string& s) { return read(bytes(s)); }
std::string body(const Document& d) { return toUtf8(Flat(d, {}).text({0, 1 << 30})); }
const Paragraph& at(const Document& d, std::size_t i) { static Flat f; f = Flat(d, {}); return *f.entries().at(i).paragraph; }
const Table& table(const Blocks& b, std::size_t n = 0) { for (const Block& k : b.items) if (auto* t = std::get_if<TablePtr>(&k)) if (!n--) return **t; static const Table none; CHECK(false); return none; }
int count(const Report& r, const char* loss, const std::string& kind) { const json::Value v = r.toJson(); for (const auto& i : v[loss].items()) if (i["kind"].string() == kind) return i["count"].integer(); return 0; }

// IDs in the order they appear, lengths in twips, and without the lists of pictures and fonts, whose order means nothing.
json::Value normal(const json::Value& v, std::map<std::string, std::string>& ids, const std::string& key = {}) {
    using T = json::Value::Type;
    if (v.type() == T::number) return std::round(v.number() * 20) / 20;
    if (v.type() == T::string && (key == "id" || key == "list" || key == "style" || key == "asset")) return ids.try_emplace(v.string(), "#" + std::to_string(ids.size())).first->second;
    if (v.type() == T::array) { json::Value a = json::Value::array(); for (const auto& i : v.items()) a.push(normal(i, ids, key)); return a; }
    if (v.type() != T::object) return v;
    json::Value o = json::Value::object();
    for (const auto& [k, x] : v.members()) if (k != "assets" && k != "fonts" && (k != "id" || !v.has("type") || v.has("name"))) o.set(k, normal(x, ids, k));
    return o;
}
std::vector<std::string> linesOf(const Document& d) {
    std::map<std::string, std::string> ids;
    std::vector<std::string> out(1);
    for (char c : normal(documentToJson(d), ids).dump(1)) if (c == '\n') out.emplace_back(); else out.back() += c;
    return out;
}
// What a document written and read again has in another way: "-was", "+is"
std::vector<std::string> changes(const Document& a, const Document& b) {
    const auto x = linesOf(a), y = linesOf(b);
    std::vector<std::vector<int>> same(x.size() + 1, std::vector<int>(y.size() + 1));
    for (std::size_t i = x.size(); i-- > 0;) for (std::size_t k = y.size(); k-- > 0;) same[i][k] = x[i] == y[k] ? same[i + 1][k + 1] + 1 : std::max(same[i + 1][k], same[i][k + 1]);
    std::vector<std::string> out;
    for (std::size_t i = 0, k = 0; i < x.size() || k < y.size();) {
        if (i < x.size() && k < y.size() && x[i] == y[k]) { ++i; ++k; }
        else if (k >= y.size() || (i < x.size() && same[i + 1][k] >= same[i][k + 1])) out.push_back("-" + trim(x[i++]));
        else out.push_back("+" + trim(y[k++]));
    }
    return out;
}

void same(const Document& a, const Document& b) { const auto c = changes(a, b); CHECK(c.empty()); for (const std::string& s : c) std::printf("  %s\n", s.c_str()); }

}  // namespace

// Only this changes, and the report says so:
// - title and description of a table, which RTF has no place for: "tableTitle", "tableDescription"
// - references to fields and expressions become their values: "reference"
// - an SVG picture becomes PNG: convertedResources
// - lengths are rounded to twips, 1/20 point, which the comparison allows for
TEST(rtf_round_trip) {
    Document a = sampleDocument();
    Report w;
    Bytes b = writeRtf(a, {}, w);
    Read x = read(b);
    CHECK(x.l.error == Err::ok);
    CHECK(cleanButFonts(x.r));
    CHECK_EQ(count(w, "stripped", "tableTitle"), 1);
    CHECK_EQ(count(w, "stripped", "tableDescription"), 1);
    CHECK_EQ(count(w, "degraded", "reference"), 2);
    CHECK_EQ(w.toJson()["convertedResources"].size(), 1u);
    // The same document with those changes made by hand
    Blocks body = a.sections[0]->stories[0];
    for (Block& k : body.items) {
        if (auto* t = std::get_if<TablePtr>(&k)) { Table q = **t; q.title = q.description = ""; k = std::make_shared<const Table>(std::move(q)); continue; }
        Paragraph p = *std::get<ParagraphPtr>(k);
        for (std::size_t i = 0; i < p.objects.size();) {
            if (!p.objects[i]->reference()) { ++i; continue; }
            std::int32_t at = -1;
            for (std::size_t n = 0; n <= i; ++n) at = std::int32_t(p.text.find(kObject, std::size_t(at + 1)));
            p = spliced(p, at, at + 1, *makeParagraph(toUtf16(p.objects[i]->cached)));
        }
        k = std::make_shared<const Paragraph>(std::move(p));
    }
    setStoryBlocks(a, {}, 0, std::move(body));
    same(a, x.d());
    Report again;
    CHECK(read(writeRtf(x.d(), {}, again)).l.error == Err::ok);
    CHECK_EQ(linesOf(read(writeRtf(x.d(), {}, again)).d()) == linesOf(x.d()), true);
}
// What the sample lacks. Every property here comes back.
TEST(rtf_round_trip_more) {
    Document d = Document::blank();
    d.settings.language = 1041;
    d.settings.defaultTab = 42; d.settings.hyphenation = true; d.settings.oppositePages = true; d.settings.firstPage = 3; d.settings.widow = false;
    d.settings.defaults.set(prop::font, std::string("Hiragino Mincho ProN")).set(prop::size, 10.5);
    d.styles.push_back({"c1", "Loud", "Ctrl+Shift+F5", false, false, Props().set(prop::bold, 1).set(prop::color, 0x112233)});
    d.lists.push_back({"l1", {{1, u"(%1)", 2, 0, 24}, {5, u"%1.%2", 1, 24, 30}, {6, u"%3\u3001", 1, 54, 20}}});
    auto para = [](const std::string& t, Props p, Props c = {}) { return makeParagraph(toUtf16(t), share(std::move(c)), share(std::move(p))); };
    const std::string east = "Hiragino Sans", latin = "Times New Roman", complex = "Geeza Pro";
    Blocks b;
    b.items.push_back(para("Latin 日本語 \xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A x {\\} \xC2\xA0\xE2\x80\x91\xE2\x80\x9C\xF0\x9F\x98\x80", Props().set(prop::lineSpacing, 18).set(prop::spacingRule, 2), Props().set(prop::font, latin).set(prop::fontEast, east).set(prop::fontComplex, complex).set(prop::style, std::string("c1"))));
    for (int i = 1; i < 5; ++i) b.items.push_back(para("underline", Props().set(prop::lineSpacing, 14).set(prop::spacingRule, 1).set(prop::keepLines, 1), Props().set(prop::underline, i).set(prop::emphasis, (i % 3) + 1).set(prop::shadow, 1).set(prop::script, 2).set(prop::caps, 1)));
    for (int i = 1; i < 12; ++i) b.items.push_back(para("border", Props().set(prop::borderStyle, i).set(prop::borderLeft, 1).set(prop::borderInTop, 1).set(prop::borderInBottom, 1).set(prop::borderColor, 0x102030 + i)));
    b.items.push_back(para("rtl", Props().set(prop::rtl, 1).set(prop::align, 2).setTabs({{30, 5, u""}, {60, 2, u"_"}, {90, 1, u"="}, {120, 1, u"\u00B7"}})));
    b.items.push_back(para("bullet", Props().set(prop::bullet, 0x25A0).set(prop::left, 20).set(prop::indent, -20)));
    auto item = [&](int level, bool restart = false) { Props p; p.set(prop::listId, std::string("l1")).set(prop::listLevel, level); if (restart) p.set(prop::listRestart, 1); return p; };
    b.items.push_back(para("two", item(1))); b.items.push_back(para("A", item(2))); b.items.push_back(para("B", item(2))); b.items.push_back(para("deep", item(3))); b.items.push_back(para("A again", item(2, true))); b.items.push_back(para("two again", item(1, true).set(prop::left, 60)));
    Table outer = makeTable(2, 2, 200, nullptr), inner = makeTable(1, 2, 80, nullptr);
    inner.rows[0].cells[1].content.items = {para("inside", {})};
    outer.rows[0].cells[0].content.items = {para("before", {}), std::make_shared<const Table>(inner), para("after", {})};
    outer.rows[1].cells[1].content.items = {para("last", {})};
    outer.rows[1].height = 40; outer.rows[1].rule = 2; outer.splitRows = false; outer.indent = 12; outer.align = 2;
    outer.rows[1].cells[0].border = 0; outer.rows[1].cells[1].vertical = 2; outer.rows[1].cells[1].border = 2; outer.rows[1].cells[1].borderColor = 0xFF0000;
    b.items.push_back(std::make_shared<const Table>(outer));
    b.items.push_back(para("page\ftwo\x0E" "column", {}));
    b.items.push_back(para("on the second page", Props().set(prop::pageBreakBefore, 1)));
    b.items.push_back(para("", {}, Props().set(prop::size, 30)));
    {
        Paragraph p = *para("plain document place mail", {});
        p.runs = {{6, share({}), nullptr, nullptr}, {8, share({}), std::make_shared<const Link>(Link{2, "C:\\Files\\a \"b\".txt", 0, false}), nullptr}, {1, share({}), nullptr, nullptr}, {5, share({}), std::make_shared<const Link>(Link{3, "here", 0, false}), nullptr}, {1, share({}), nullptr, nullptr},
                  {4, share(Props().set(prop::linkLook, 0)), std::make_shared<const Link>(Link{1, "mailto:a@example.com", 0, false}), nullptr}};
        p.bookmarks.push_back({"b", "here", 0, 5});
        b.items.push_back(std::make_shared<const Paragraph>(std::move(p)));
    }
    setStoryBlocks(d, {}, 0, b);
    Section& s = mutableSection(d, 0);
    s.page.differentSides = s.page.facing = true; s.page.binding = 10; s.start = 3; s.numberFormat = 5;
    s.stories[frameRightHeader].items = {para("right", {})}; s.stories[frameLeftHeader].items = {para("left", {})}; s.stories[frameLeftFooter].items = {para("left foot", {})};
    Pixels px{1, 1, {0, 0, 0, 255}};
    const std::string asset = d.addAsset(makeAsset(encodePixels(px.bgra.data(), 1, 1, 4, 1).value));
    for (int page : {-12, -11, -10, 4}) { PagePicture p; p.id = newId('g'); p.asset = asset; p.page = page; p.x = 10 - page; p.y = 20; p.width = 30; p.height = 40; p.wrap = page == 4 ? 3 : 0; p.behind = page != 4; p.crop = {0, 0.25, 0, 0.5}; p.rotation = 90; p.lockAspect = false; d.pictures.push_back(p); }
    finish(d);
    Report w;
    Bytes out = writeRtf(d, {}, w);
    CHECK(w.clean());
    if (!w.clean()) std::printf("  %s\n", w.toJson().dump().c_str());
    Read x = read(out);
    CHECK(x.l.error == Err::ok);
    same(d, x.d());
    CHECK(cleanButFonts(x.r));
}

TEST(rtf_word_japanese) {                         // as Word writes it: code page 932, theme fonts, revisions, two kinds of picture
    Read x = read(file("word-ja.rtf"));
    CHECK(x.l.error == Err::ok);
    const Document& d = x.d();
    CHECK_EQ(d.info.title, std::string("報告"));
    CHECK_EQ(d.settings.language, 1041);
    CHECK_EQ(d.sections.size(), 2u);
    const std::string t = body(d);
    CHECK(t.find("見出し\rEnglish ソ能 日😀itsite漢hi new\xEF\xBF\xBC\rone\rdot\ragain\r\xEF\xBF\xBC\r") == 0);
    CHECK(t.find("gone") == std::string::npos && t.find("secret") == std::string::npos && t.find("comment") == std::string::npos);
    const Paragraph& head = at(d, 0);
    CHECK_EQ(d.style(head.props->text(prop::style))->name, std::string("heading 1"));
    CHECK_EQ(head.runs[0].props->text(prop::fontEast), std::string("ＭＳ 明朝"));
    CHECK_EQ(head.runs[0].props->get(prop::size), 16.0);
    CHECK_EQ(head.props->get(prop::outline), 1.0);
    const Paragraph& p = at(d, 1);
    CHECK_EQ(p.bookmarks.size(), 1u);
    CHECK_EQ(p.bookmarks[0].name, std::string("mark"));
    bool link = false, ruby = false;
    for (const Run& r : p.runs) { if (r.link) { link = true; CHECK_EQ(r.link->target, std::string("http://example.com/a#b")); } if (r.ruby) { ruby = true; CHECK(r.ruby->text == u"かん"); CHECK_EQ(r.length, 1); } }
    CHECK(link && ruby);
    CHECK_EQ(p.objects.size(), 1u);
    CHECK_EQ(body(d).substr(0, 9), std::string("見出し"));
    CHECK_EQ(toUtf8(Flat(*p.objects[0]->note).text({0, 99})), std::string("A note"));
    CHECK_EQ(at(d, 2).props->text(prop::listId), at(d, 4).props->text(prop::listId));
    CHECK_EQ(at(d, 3).props->get(prop::listLevel), 2.0);
    CHECK_EQ(at(d, 4).props->get(prop::listRestart), 1.0);
    CHECK(!at(d, 2).props->has(prop::left));
    CHECK_EQ(at(d, 5).objects[0]->alt, std::string("Dot"));
    CHECK_EQ(at(d, 5).objects[0]->width, 30.0);
    const Table& k = table(d.sections[0]->stories[0]);
    CHECK_EQ(k.columns.size(), 3u);
    CHECK_EQ(k.headerRows, 1);
    CHECK_EQ(k.rows[0].cells[0].rowSpan, 2);
    CHECK_EQ(k.rows[0].cells[0].shading, 0xFFFF00);
    CHECK_EQ(k.rows[0].cells[1].colSpan, 2);
    CHECK_NEAR(k.rows[0].cells[1].margins[3], 2.85, 0.001);      // clpadt: Word's left
    CHECK_EQ(table(k.rows[1].cells[1].content).columns.size(), 2u);
    CHECK(d.sections[0]->page.differentSides);
    CHECK(d.sections[1]->writing == Writing::verticalRl);
    CHECK_EQ(d.sections[1]->grid, 18.0);
    CHECK_EQ(d.sections[1]->columns, 2);
    CHECK_EQ(count(x.r, "stripped", "comment"), 1);
    CHECK_EQ(count(x.r, "stripped", "deletedRevision"), 1);
    CHECK_EQ(count(x.r, "stripped", "hiddenText"), 1);
    CHECK_EQ(count(x.r, "stripped", "metafile"), 1);
    CHECK_EQ(count(x.r, "stripped", "documentInfo"), 1);
    CHECK_EQ(count(x.r, "stripped", "unknownDestination"), 0);
    CHECK_EQ(count(x.r, "degraded", "insertedRevision"), 1);
}
TEST(rtf_wordpad_japanese) {                      // second bytes that look like letters, a backslash or a brace; lists of the old kind
    Read x = read(file("wordpad-ja.rtf"));
    const Document& d = x.d();
    CHECK_EQ(body(d), std::string("日本語ソ表示テスト\rRed bold plain\rfirst\rsecond\rone\rtwo\r"));
    CHECK_EQ(at(d, 2).props->get(prop::bullet), double(0x2022));
    CHECK_EQ(at(d, 3).props->get(prop::indent), -18.0);
    CHECK_EQ(at(d, 4).props->text(prop::listId), at(d, 5).props->text(prop::listId));
    CHECK(d.list(at(d, 4).props->text(prop::listId))->levels[0].text == u"%1.");
    CHECK(x.r.toJson()["stripped"].size() == 0);
}
TEST(rtf_textedit) {
    Read x = read(file("textedit.rtf"));
    const Document& d = x.d();
    CHECK(body(d).find("見出し\rHello bold it un red link 日本語テキスト x2\rone\rnested\rtwo\rfirst\ra\rb\rin\rner\r\rc\rend") == 0);
    CHECK_EQ(d.settings.defaults.text(prop::font), std::string("Times"));
    CHECK_EQ(at(d, 3).props->get(prop::listLevel), 2.0);
    const Table& k = table(d.sections[0]->stories[0]);
    CHECK_EQ(k.rows[0].cells[0].colSpan, 2);
    CHECK_EQ(table(k.rows[1].cells[0].content).columns.size(), 2u);
    x = read(file("textedit-ja.rtf"));
    CHECK(body(x.d()).find("第１回　会議\r本日は晴天なり。「表示」ソ能十予申。太字と下線、ﾊﾝｶｸ、①②③、髙﨑。\r項目\r金額\r合計\r１２８，０００円\rりんご\rみかん") == 0);
    CHECK_EQ(x.d().info.author, std::string("田中"));
    CHECK_EQ(x.d().settings.defaults.text(prop::font), std::string("Hiragino Sans"));
}
TEST(rtf_code_pages) {
    auto one = [](const char* charset, const char* hex) {
        std::string s = "{\\rtf1\\ansi{\\fonttbl{\\f0\\fcharset" + std::string(charset) + " X;}}\\f0 ";
        for (; hex[0]; hex += 2) s += std::string("\\'") + hex[0] + hex[1];
        Read x = read(s + "}");
        CHECK(count(x.r, "degraded", "codePage") == 0);
        return body(x.d());
    };
    CHECK_EQ(one("128", "93FA967B8CEA"), std::string("日本語"));
    CHECK_EQ(one("134", "D6D0CEC4"), std::string("中文"));
    CHECK_EQ(one("134", "80"), std::string("€"));
    CHECK_EQ(one("136", "A4A4A4E5"), std::string("中文"));
    CHECK_EQ(one("129", "C7D1B1DB"), std::string("한글"));
    CHECK_EQ(one("129", "8141"), std::string("갂"));             // only in the extended code page
    CHECK_EQ(one("238", "A3F3B3"), std::string("Łół"));
    CHECK_EQ(one("204", "CFF0E8E2E5F2"), std::string("Привет"));
    CHECK_EQ(one("161", "C1E8DEEDE1"), std::string("Αθήνα"));
    CHECK_EQ(one("162", "DDFE"), std::string("İş"));
    CHECK_EQ(one("177", "F9ECE5ED"), std::string("שלום"));
    CHECK_EQ(one("178", "D3E1C7E3"), std::string("سلام"));
    CHECK_EQ(one("186", "E0E8"), std::string("ąč"));
    CHECK_EQ(one("163", "F0FE"), std::string("đ₫"));
    CHECK_EQ(one("222", "E4B7C2"), std::string("ไทย"));
    CHECK_EQ(one("77", "8E"), std::string("é"));
    CHECK_EQ(one("0", "80E993"), std::string("€é“"));
    CHECK_EQ(one("255", "82D5"), std::string("éı"));
    Read x = read("{\\rtf1\\ansi\\ansicpg936{\\fonttbl{\\f0 X;}{\\f1\\fcharset2 Symbol;}{\\f2\\fcharset2 Wingdings;}}\\f0\\'d6\\'d0\\f1 ab\\'b7\\f2\\'fc\\u-3844 ?}");
    CHECK_EQ(body(x.d()), std::string("中αβ•✓✓"));
}
TEST(rtf_words) {
    auto t = [](const std::string& s) { return body(read("{\\rtf1\\ansi\\uc1 " + s + "}").d()); };
    CHECK_EQ(t("a\\par b\\line c\\tab d\\~e\\_f\\-g"), std::string("a\rb\nc\td\xC2\xA0" "e\xE2\x80\x91" "f\xC2\xADg"));
    CHECK_EQ(t("\\{\\\\\\}\\\nx"), std::string("{\\}\rx"));
    CHECK_EQ(t("{\\uc2\\u26085 ??\\u26412\\'93\\'fa}\\u233 ?x"), std::string("日本éx"));
    CHECK_EQ(t("\\u26085\\par x"), std::string("日\rx"));          // nothing stands for it
    CHECK_EQ(t("{\\*\\unknown lost {deep}}kept{\\odd too}"), std::string("kepttoo"));
    CHECK_EQ(t("{\\upr{ansi}{\\*\\ud{\\u26085 ?}}}"), std::string("日"));
    CHECK_EQ(t("a{\\pict\\pngblip\\bin5 {{}}\\}b"), std::string("ab"));
    CHECK_EQ(t("{\\field{\\*\\fldinst PAGE}}{\\field{\\*\\fldinst{SEQ x}}{\\fldrslt 7}}"), std::string("\xEF\xBF\xBC" "7"));
    CHECK_EQ(t("\\ls9{\\listtext 4.\\tab}no such list"), std::string("4.\tno such list"));
    CHECK(sniff(bytes("{\\rtf1 x}")) == Format::rtf);
    CHECK(read("plain").l.error != Err::ok);

    // Styles: written in full they stand alone, written as a difference they take the rest from their base
    Read x = read("{\\rtf1{\\fonttbl{\\f0 Arial;}{\\f1 Courier New;}}{\\stylesheet{\\f0\\fs20 Normal;}{\\s1\\i\\f1\\fs40 Big;}{\\s2\\b\\sbasedon1 Bold big;}{\\s3\\sbasedon3 Loop;}{\\*\\cs4\\ul Under;}}\\pard\\plain\\s2\\qc\\b\\i\\f1\\fs40 x\\plain\\cs4\\ul y\\par\\pard z}");
    CHECK_EQ(x.d().styles.size(), 6u);
    for (const Style& s : x.d().styles) if (s.name == "Bold big") { CHECK_EQ(s.props.get(prop::size), 20.0); CHECK_EQ(s.props.get(prop::italic), 1.0); CHECK_EQ(s.props.text(prop::font), std::string("Courier New")); CHECK_EQ(at(x.d(), 0).props->text(prop::style), s.id); }
    CHECK_EQ(at(x.d(), 0).runs.size(), 2u);
    CHECK(!at(x.d(), 0).runs[1].props->has(prop::bold));
    CHECK(!at(x.d(), 1).props->has(prop::align));

    // Only addresses that open a page or a file; nothing becomes live code (SEC-2, LIM-4)
    for (const char* bad : {"javascript:alert(1)", "JAVA\tSCRIPT:x", "vbscript:x", "data:text/html,x"}) { x = read(std::string("{\\rtf1{\\field{\\*\\fldinst{HYPERLINK \"") + bad + "\"}}{\\fldrslt x}}}"); CHECK(!at(x.d(), 0).runs[0].link); CHECK_EQ(count(x.r, "stripped", "link"), 1); }
    // Tables without \intbl, with cells that no \cellx describes, and rows of different widths
    x = read("{\\rtf1\\trowd\\cellx1000\\cellx2000 a\\cell b\\cell c\\cell\\row\\trowd\\trleft500\\cellx1500 d\\cell\\row\\pard end}");
    const Table& k = table(x.d().sections[0]->stories[0]);
    CHECK_EQ(k.rows.size(), 2u);
    CHECK_EQ(k.columns.size(), 5u);
    CHECK_EQ(k.rows[1].cells[1].colSpan, 2);
    CHECK_EQ(toUtf8(Flat(k.rows[1].cells[1].content).text({0, 9})), std::string("d"));
    // A bitmap as the clipboard gives it
    x = read("{\\rtf1{\\pict\\dibitmap0\\picwgoal200\\pichgoal200 280000000100000001000000010018000000000004000000000000000000000000000000000000000000ff00}}");
    CHECK_EQ(at(x.d(), 0).objects.size(), 1u);
    CHECK_EQ(x.r.toJson()["convertedResources"].size(), 1u);
}
TEST(rtf_expressions) {                           // RTF-4
    auto with = [](const std::string& code, Report& r) {
        Document d = Document::blank();
        Object o; o.kind = Object::Kind::rtf; o.source = code;
        insertFragment(d, {}, 0, fragmentOfText(u"ab", Run{}, nullptr));
        insertObject(d, {}, 1, o);
        Bytes b = writeRtf(d, {}, r);
        CHECK(text(b).find(code) != std::string::npos || !r.clean());
        return body(readRtf(b, {}, r).document);
    };
    Report r;
    CHECK_EQ(with("{\\b bold}", r), std::string("aboldb"));
    CHECK_EQ(with("x\\par", r), std::string("ax\rb"));
    CHECK_EQ(with("\\{open", r), std::string("a{openb"));
    CHECK_EQ(with("{\\*\\zzz\\bin3 }}}}", r), std::string("ab"));
    CHECK_EQ(count(r, "stripped", "rtfExpression"), 0);
    for (const char* bad : {"{", "}", "}{", "{\\}", "a\\", "\\bin99 x"}) { Report q; CHECK_EQ(with(bad, q), std::string("ab")); CHECK_EQ(count(q, "stripped", "rtfExpression"), 1); }
    Document d = sampleDocument();
    WriteOptions o;
    o.references = true;
    Report q;
    CHECK(text(writeRtf(d, o, q)).find("[Invoices]Total") != std::string::npos);
}
TEST(rtf_damage) {
    // A second destination in one group
    for (const char* first : {"info{\\title", "header", "footnote", "stylesheet{\\s1", "field", "info{\\creatim", "shp{\\shptxt"}) for (const char* second : {"info", "stylesheet", "field", "header", "pict", "footnote", "*\\pn", "shp", "*\\defchp"})
        CHECK(read(std::string("{\\rtf1 a{\\") + first + "\\" + second + " x}}b\\par c}").l.error == Err::ok);
    CHECK_EQ(body(read("{\\rtf1 a{\\header x\\field y}b}").d()), std::string("ab"));
    for (const char* name : {"word-ja.rtf", "wordpad-ja.rtf", "textedit.rtf"}) {
        const Bytes a = file(name);
        for (std::size_t i = 0; i < a.size(); i += 23) { Bytes b = a; b[i] ^= std::uint8_t(1 + i % 127); read(b); }
        for (std::size_t n = 0; n < a.size(); n += 61) read(Bytes(a.begin(), a.begin() + std::ptrdiff_t(n)));
    }
    Report r;
    const Bytes a = writeRtf(sampleDocument(), {}, r);
    for (std::size_t i = 0; i < a.size(); i += 97) { Bytes b = a; b[i] = "\\{}'*09 "[i / 97 % 8]; read(b); }
    for (std::size_t n = 0; n < a.size(); n += 499) read(Bytes(a.begin(), a.begin() + std::ptrdiff_t(n)));
}
TEST(rtf_limits) {
    auto times = [](std::size_t n, const std::string& s) { std::string t; for (std::size_t i = 0; i < n; ++i) t += s; return t; };
    auto limit = [](const std::string& s) { Read x = read("{\\rtf1 " + s); CHECK(x.l.error == Err::limit); return x.l.text; };
    CHECK_EQ(limit(times(100000, "{")), std::string("nesting"));
    CHECK_EQ(limit("\\intbl\\itap900 x\\nestcell"), std::string("nesting"));
    CHECK_EQ(limit("\\trowd" + times(1001, "\\cellx9")), std::string("table columns"));
    CHECK_EQ(limit(times(1001, "x\\cell ")), std::string("table columns"));
    std::string wide = "\\trowd";
    for (int i = 1; i <= 1000; ++i) wide += "\\cellx" + std::to_string(i * 40);
    CHECK_EQ(limit(wide + times(100000, "\\cell\\row") + "}"), std::string("table cells"));
    CHECK_EQ(limit(times(100001, "\\cell\\row")), std::string("table rows"));
    CHECK(read("{\\rtf1 " + times(200, "{") + "x" + times(201, "}")).l.error == Err::ok);
    ReadOptions o;
    o.stop = [] { return true; };
    Report r;
    CHECK(readRtf(file("textedit.rtf"), o, r).error == Err::cancelled);
    // Much of one thing takes time in proportion
    for (const char* s : {"{}", "\\tx9", "{\\*\\x y}", "{\\field}", "{\\*\\bkmkstart a}", "{\\footnote x}", "\\trowd", "{\\shp}", "{\\pict}", "\\par", "{\\header x}", "\\sect", "{\\info{\\title x}}", "\\u1 ", "{\\fonttbl{\\f1 a;}}", "\\'81"}) CHECK(read("{\\rtf1 " + times(20000, s) + "}").l.error == Err::ok);
}
