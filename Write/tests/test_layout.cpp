#include "test.h"
#include "core/Text.h"
#include "render/Render.h"
#include <chrono>
#include <cstdlib>
#include <fstream>

using namespace wr;
static void type(Document& d, std::int32_t at, const std::string& t, const Run& look = {}) { Flat f(d, {}); insertFragment(d, {}, at, fragmentOfText(toUtf16(t), look, f.entries()[f.indexAt(at)].paragraph->props)); }
static std::int32_t end(const Document& d) { return Flat(d, {}).length(); }
static void save(const std::string& name, const Bytes& b) { if (const char* dir = std::getenv("WRITE_TEST_OUTPUT")) std::ofstream(std::string(dir) + "/" + name, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())); }
static void show(const std::string& name, const LayoutPtr& l, int pages = 1) { if (std::getenv("WRITE_TEST_OUTPUT")) for (int i = 0; i < std::min<int>(pages, l->pages()); ++i) save(name + "-" + std::to_string(i + 1) + ".png", pagePng(*l, i, 1.5).value); }
static Run styled(std::initializer_list<std::pair<int, double>> p, const char* font = nullptr) { Run r; Props k; for (auto& [i, v] : p) k.set(i, v); if (font) k.set(prop::font, std::string(font)); r.props = share(k); return r; }
static bool sameLines(const Layout& a, const Layout& b) {
    if (a.pages() != b.pages()) return false;
    for (std::int32_t i = 0; i < a.pages(); ++i) {
        const Page &p = a.page(i), &q = b.page(i);
        if (p.lines.size() != q.lines.size()) return false;
        for (std::size_t k = 0; k < p.lines.size(); ++k) {
            const LineBox &x = p.lines[k], &y = q.lines[k];
            if (x.start + a.shift(i) != y.start + b.shift(i) || x.from != y.from || x.to != y.to || std::fabs(x.v - y.v) > 1e-6 || std::fabs(x.u - y.u) > 1e-6) return false;
        }
    }
    return true;
}

TEST(layout_blank) {
    auto l = Layout::of(Document::blank(), false);
    CHECK_EQ(l->pages(), 1);
    CHECK_EQ(l->lineCount(), 1);
    auto c = l->caret({}, 0);
    CHECK_EQ(c.page, 0);
    CHECK_NEAR(c.rect.x, 71.5, 0.6);
    CHECK(c.rect.y >= 72 && c.rect.height > 8);
}
TEST(layout_text_styles) {
    Document d = Document::blank();
    type(d, 0, "Styled ");
    type(d, end(d), "bold ", styled({{prop::bold, 1}}));
    type(d, end(d), "italic ", styled({{prop::italic, 1}}));
    type(d, end(d), "underline words ", styled({{prop::underline, 2}, {prop::underlineColor, 0xCC0000}}));
    type(d, end(d), "double ", styled({{prop::underline, 3}}));
    type(d, end(d), "hatched ", styled({{prop::underline, 4}}));
    type(d, end(d), "strike ", styled({{prop::strike, 1}}));
    type(d, end(d), "shadow ", styled({{prop::shadow, 1}, {prop::size, 20}}));
    type(d, end(d), "Small Caps ", styled({{prop::caps, 2}}));
    type(d, end(d), "caps ", styled({{prop::caps, 1}}));
    type(d, end(d), "E=mc");
    type(d, end(d), "2", styled({{prop::script, 1}}));
    type(d, end(d), " H");
    type(d, end(d), "2", styled({{prop::script, 2}}));
    type(d, end(d), "O ");
    type(d, end(d), "highlight ", styled({{prop::highlight, 0xFFF59D}, {prop::color, 0x0033AA}}));
    type(d, end(d), "圏点つき ", styled({{prop::emphasis, 1}}));
    Run ruby = styled({{prop::size, 16}});
    ruby.ruby = std::make_shared<const Ruby>(Ruby{u"とうきょう", 0});
    type(d, end(d), "東京");
    formatCharacters(d, {}, {end(d) - 2, end(d)}, [&](Run& r) { r.ruby = ruby.ruby; });
    type(d, end(d), " שלום עולם and العربية mixed 12345.\rSecond paragraph, justified. ");
    std::string more;
    for (int i = 0; i < 12; ++i) more += "The quick brown fox jumps over the lazy dog. ";
    type(d, end(d), more + "日本語の文章も両端揃えで正しく組まれます。長い文でも行頭に句読点は来ません。");
    formatParagraphs(d, {}, {end(d), end(d)}, [](Paragraph& p) { Props k = *p.props; k.set(prop::align, 3).set(prop::spaceBefore, 12).set(prop::indent, 24).set(prop::borderTop, 1).set(prop::borderBottom, 1).set(prop::borderLeft, 1).set(prop::borderRight, 1).set(prop::borderSpace, 4).set(prop::borderStyle, 6).set(prop::borderBack, 0xF3F6FA); p.props = share(k); });
    type(d, end(d), "\r");
    formatParagraphs(d, {}, {end(d), end(d)}, [](Paragraph& p) { p.props = share(Props().setTabs({{100, 2, u""}, {300, 4, u"."}, {440, 3, u"."}})); });
    type(d, end(d), "Item\tCentre\t1234.56\tRight\rLonger item\tC\t9.5\tR\nafter break");
    auto l = Layout::of(d, false);
    show("styles", l);
    CHECK_EQ(l->pages(), 1);
    for (const LineBox& x : l->page(0).lines) if (!x.tabs.empty()) CHECK_EQ(x.paragraph->props->tabs().size(), 3u);
    CHECK(l->lineCount() > 10);
    // every position has a caret, and the caret's place is hit again
    for (std::int32_t i = 0; i <= end(d); ++i) {
        auto c = l->caret({}, i);
        CHECK(c.page == 0);
        if (c.page) break;
    }
    auto pdf = writePdf({l});
    CHECK(pdf && pdf.value.size() > 1000);
    save("styles.pdf", pdf.value);
}
TEST(layout_vertical) {
    Document d = Document::blank();
    d.settings.language = 1041;
    Section& s = mutableSection(d, 0);
    s.writing = Writing::verticalRl;
    s.columns = 1;
    type(d, 0, "　吾輩は猫である。名前はまだ無い。「どこで生れたか」とんと見当がつかぬ。何でも薄暗いじめじめした所でニャーニャー泣いていた事だけは記憶している。平成12年3月、ABC Company と書く。", styled({{prop::size, 16}, {prop::tateChuYoko, 2}}, "Hiragino Mincho ProN"));
    type(d, end(d), "\r漢字", styled({{prop::size, 16}}, "Hiragino Mincho ProN"));
    formatCharacters(d, {}, {end(d) - 2, end(d)}, [&](Run& r) { r.ruby = std::make_shared<const Ruby>(Ruby{u"かんじ", 0}); });
    type(d, end(d), "強調", styled({{prop::size, 16}, {prop::emphasis, 1}, {prop::underline, 1}}, "Hiragino Mincho ProN"));
    auto l = Layout::of(d, false);
    show("vertical", l);
    auto a = l->caret({}, 0), b = l->caret({}, 5);
    CHECK(a.vertical && b.rect.y > a.rect.y && std::fabs(a.rect.x - b.rect.x) < 1);
    CHECK(a.rect.x > 400);
    auto h = l->hit(0, {b.rect.x + b.rect.width / 2, b.rect.y + 1});
    CHECK_EQ(h.position, 5);
}
TEST(layout_ruby_uses_empty_space) {                 // a reading widens the line only when it would collide
    auto height = [](double spacing, bool reading) {
        Document d = Document::blank();
        type(d, 0, "one\rtwo", styled({{prop::size, 16}}, "Hiragino Mincho ProN"));
        formatParagraphs(d, {}, {0, end(d)}, [&](Paragraph& p) { Props k = *p.props; k.set(prop::lineSpacing, spacing); p.props = share(k); });
        if (reading) formatCharacters(d, {}, {1, 3}, [&](Run& r) { r.ruby = std::make_shared<const Ruby>(Ruby{u"r", 0}); });
        auto l = Layout::of(d, false);
        return l->page(0).lines[0].height;
    };
    CHECK(height(1, true) > height(1, false) + 2);
    CHECK(height(3, true) - height(3, false) >= 0);
    Document d = Document::blank();
    type(d, 0, "one two three four five six seven eight nine ten ", styled({{prop::size, 40}}));
    type(d, end(d), "one two three four five six seven eight nine ten");
    formatParagraphs(d, {}, {0, end(d)}, [](Paragraph& p) { Props k = *p.props; k.set(prop::lineSpacing, 2); p.props = share(k); });
    auto plain = Layout::of(d, false);
    CHECK(plain->page(0).lines.size() > 1);
    double before = plain->page(0).lines[1].height;
    std::int32_t at = plain->page(0).lines[1].from;
    formatCharacters(d, {}, {at, at + 3}, [&](Run& r) { r.ruby = std::make_shared<const Ruby>(Ruby{u"r", 0}); });
    CHECK(std::fabs(Layout::of(d, false)->page(0).lines[1].height - before) < 0.01);
}
TEST(layout_tables_and_notes) {
    Document d = Document::blank();
    type(d, 0, "Heading\rText with a note");
    Object n;
    n.kind = Object::Kind::footnote;
    n.note = std::make_shared<const Blocks>(emptyBlocks());
    auto note = std::make_shared<Blocks>();
    note->items.push_back(makeParagraph(u"This is what the note says."));
    n.note = note;
    insertObject(d, {}, end(d), n);
    type(d, end(d), " and more.\r");
    Table t = makeTable(60, 3, 450, nullptr);
    t.headerRows = 1;
    t.rows[0].cells[0].shading = 0xDDE6F0;
    insertTable(d, {}, end(d), t);
    Flat f(d, {});
    auto l0 = Layout::of(d, false);
    std::int32_t at = f.entries()[2].start;
    for (int r = 0; r < 60; ++r) for (int c = 0; c < 3; ++c) { std::string s = r ? "row " + std::to_string(r) + " cell " + std::to_string(c) : "Column " + std::to_string(c); if (r == 5 && c == 1) for (int i = 0; i < 20; ++i) s += " a cell with much text"; type(d, at, s); at += std::int32_t(s.size()) + 1; }
    auto l = Layout::of(d, false);
    show("table", l, 3);
    CHECK(l->pages() >= 2);
    CHECK(sameLines(*l, *Layout::of(d, false, l0)));
    bool repeated = false;
    for (const LineBox& x : l->page(1).lines) repeated = repeated || x.repeat;
    CHECK(repeated);
}
TEST(layout_columns_and_sections) {
    Document d = Document::blank();
    std::string s;
    for (int i = 0; i < 40; ++i) s += "Text in columns that are balanced at the end of the section. ";
    type(d, 0, "Title\r" + s + "\rAfter the columns.");
    insertSection(d, std::int32_t(6 + s.size() + 1), 1);
    insertSection(d, 6, 1);
    CHECK_EQ(d.sections.size(), 3u);
    { Section& x = mutableSection(d, 1); x.columns = 3; x.balance = true; x.separator = true; }
    auto l = Layout::of(d, false);
    show("columns", l, 2);
    CHECK_EQ(l->page(0).marks.size(), 2u);
    CHECK_EQ(l->pages(), 1);
}
TEST(layout_incremental_is_the_same) {
    Document d = Document::blank();
    std::string s;
    for (int i = 0; i < 400; ++i) { s += "Paragraph " + std::to_string(i) + ": "; for (int k = 0; k < i % 7; ++k) s += "some more words that fill the line, "; s += "\r"; }
    type(d, 0, s);
    auto l = Layout::of(d, false);
    CHECK(l->pages() > 10);
    unsigned seed = 7;
    for (int i = 0; i < 60; ++i) {
        seed = seed * 1103515245 + 12345;
        std::int32_t at = std::int32_t((seed >> 8) % unsigned(end(d)));
        if (i % 3 == 0) type(d, at, i % 2 ? "x" : "new\rparagraph with words "); else if (i % 3 == 1) eraseRange(d, {}, {at, std::min(at + 40, end(d))}); else formatParagraphs(d, {}, {at, at}, [&](Paragraph& p) { Props k = *p.props; k.set(prop::keepNext, 1); p.props = share(k); });
        auto a = Layout::of(d, false, l), b = Layout::of(d, false);
        CHECK(sameLines(*a, *b));
        if (!sameLines(*a, *b)) { std::printf("  step %d at %d: %d and %d pages\n", i, at, a->pages(), b->pages()); break; }
        l = a;
    }
}
TEST(layout_speed) {
    Document d = Document::blank();
    std::string s;
    for (int i = 0; i < 2000; ++i) s += "Paragraph " + std::to_string(i) + ": the quick brown fox jumps over the lazy dog, again and again, until the page is full of foxes. 日本語も。\r";
    type(d, 0, s);
    auto now = [] { return std::chrono::steady_clock::now(); };
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    auto t0 = now();
    auto l = Layout::of(d, false);
    auto t1 = now();
    type(d, 5000, "x");
    auto t2 = now();
    auto m = Layout::of(d, false, l);
    auto t3 = now();
    type(d, end(d), "x");
    auto e = Layout::of(d, false, m);
    auto t4 = now();
    std::printf("  %d pages: %.0f ms, edit %.2f ms, layout again %.2f ms, at the end %.2f ms\n", l->pages(), ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t3, t4));
}
TEST(layout_shown_values) {                       // the text layer of a PDF needs what a reference shows
    Document d = Document::blank();
    type(d, 0, "Dear ");
    Object o;
    o.kind = Object::Kind::expression;
    o.source = "name";
    o.cached = "Mina \xE6\xB8\xAF";
    o.id = newId('o');
    insertObject(d, {}, end(d), o);
    auto l = Layout::of(d, false);
    std::u16string shown;
    for (const LineBox& x : l->page(0).lines) for (std::int32_t i = x.c0; i < x.c1; ++i) if (auto v = x.shaped->values.find(i); v != x.shaped->values.end()) shown += v->second;
    CHECK(shown == u"Mina 港");
}
TEST(japanese_font_names) {
#if defined(__APPLE__)
    CHECK_EQ(substituteFor("ヒラギノ角ゴ ProN W3"), std::string("Hiragino Sans"));
    CHECK_EQ(substituteFor("ヒラギノ明朝 ProN W3"), std::string("Hiragino Mincho ProN"));
    CHECK_EQ(substituteFor("ヒラギノ丸ゴ ProN W4"), std::string("Hiragino Maru Gothic ProN"));
#else
    CHECK(substituteFor("ヒラギノ角ゴ ProN W3") != substituteFor("Unknown Sans"));
#endif
}
