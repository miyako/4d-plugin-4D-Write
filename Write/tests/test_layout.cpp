#include "test.h"
#include "core/Text.h"
#include "layout/FormPrint.h"
#include "render/Render.h"
#include "typography/Typography.h"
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
// What stands across a vertical line in a paragraph, with "|" between: by default the short numbers.
static std::string across(const std::string& text, const Run& look = {}) {
    Document d = Document::blank();
    type(d, 0, text, look);
    ShapeOptions o;
    o.vertical = true;
    ShapedPtr s = shape(d, *Flat(d, {}).entries()[0].paragraph, o);
    std::string out;
    for (const Cluster& c : s->clusters) if (c.tate) out += (out.empty() ? "" : "|") + toUtf8(s->insides[std::size_t(c.run)]->text);
    return out;
}
TEST(layout_tate_chu_yoko_is_automatic) {
    CHECK_EQ(across("第12号、平成2026年"), std::string("12|2026"));
    CHECK_EQ(across("12月 第 34 号"), std::string("12|34"));
    for (const char* t : {"第1号", "12345番", "12.5倍", "10:30に", "1,000円", "A12型", "12pt", "Windows 11"}) CHECK_EQ(across(t), std::string());
    CHECK_EQ(across("第12号", styled({{prop::tateChuYoko, 0}})), std::string());
    CHECK_EQ(across("第12号", styled({{prop::orientation, 2}})), std::string());
    CHECK_EQ(across("第A4判", styled({{prop::tateChuYoko, 1}})), std::string("A4"));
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
TEST(layout_hanging_punctuation) {
    for (Writing w : {Writing::horizontal, Writing::verticalRl}) for (double align : {0.0, 3.0}) {
        Document d = Document::blank();
        Section& s = mutableSection(d, 0);
        s.writing = w;
        const double em = 12, ten = 10 * em + 0.5;                                     // ten characters to a line
        if (w == Writing::horizontal) s.page.right = s.page.width - s.page.left - ten; else s.page.bottom = s.page.height - s.page.top - ten;
        Run look = styled({{prop::size, em}}, "Hiragino Mincho ProN");                 // the one that the system chooses can be wider than an em
        type(d, 0, "一二三四五六七八九十、一二三四五六七八九十。」一二三四五六七一二三四五六七八九十。", look);
        Flat f(d, {});
        { Props p = *f.entries()[0].paragraph->props; p.set(prop::align, align); auto q = std::make_shared<Paragraph>(*f.entries()[0].paragraph); q->props = share(p); std::get<ParagraphPtr>(mutableSection(d, 0).stories[0].items[0]) = q; }
        auto plain = Layout::of(d, false);
        d.settings.hanging = true;
        auto l = Layout::of(d, false, plain);     // the setting alone is a reason to lay out again
        const auto& a = plain->page(0).lines;
        const auto& b = l->page(0).lines;
        CHECK_EQ(a[0].to, 9);                     // 十 goes down with its comma
        CHECK_EQ(b[0].to, 11);
        CHECK(b[0].hang && b[0].wrapped);
        CHECK_NEAR(b[0].width, 10 * em, 0.6);
        CHECK(!b[1].hang);                        // no line may end before 」
        CHECK(b.back().hang && b.back().last);
        auto at = Layout::arrange(b[0]);
        const double edge = b[0].box1 - b[0].u;
        if (align == 3) CHECK_NEAR(at.back().u, edge, 0.01); else CHECK(at.back().u <= edge + 0.01);               // justified, the text reaches the edge and the comma is outside
        CHECK(at.back().u + at.back().advance > edge + 1);
        show(std::string("hanging-") + (w == Writing::horizontal ? "h" : "v") + (align == 3 ? "-just" : ""), l);
    }
}
static PagePicture picture(Document& d, std::int32_t page, Rect r, std::uint32_t rgb, std::int32_t wrap = 0) {
    std::vector<std::uint32_t> dots(16, 0xFF000000 | rgb);
    auto a = makeAsset(encodePixels(dots.data(), 4, 4, 16, 1).value);
    d.assets["p" + std::to_string(d.pictures.size())] = a;
    PagePicture p;
    p.id = p.asset = "p" + std::to_string(d.pictures.size());
    p.page = page; p.x = r.x; p.y = r.y; p.width = r.width; p.height = r.height; p.wrap = wrap;
    d.pictures.push_back(p);
    return p;
}
static void showForm(const std::string& name, const FormPages& f) { for (const auto& p : f.parts) { PageLook k; k.height = p.height; if (std::getenv("WRITE_TEST_OUTPUT")) save(name + "-" + std::to_string(p.page + 1) + ".png", pagePng(*f.layout, p.page, 1, k).value); } }
TEST(form_print_pictures) {
    Document d = Document::blank();
    std::string words;
    for (int i = 0; i < 40; ++i) words += "Some words that fill the lines of this letter. ";
    type(d, 0, words + "\r\f" + "SECOND " + words);
    auto paper = Layout::of(d, false);
    CHECK_EQ(paper->pages(), 2);
    picture(d, -10, {72, 30, 100, 30}, 0x2060C0);                                      // a letterhead above the text of every page
    picture(d, 2, {172, 172, 80, 60}, 0xC03020, 1);                                    // on the second page, with text around it
    auto f = formPages(d, 300, 200);
    CHECK_EQ(f.parts.size(), std::size_t(1));
    CHECK_EQ(f.layout->pages(), 1);
    const auto& p = f.layout->document().pictures;
    CHECK_EQ(p.size(), std::size_t(2));
    if (p.size() == 2) {
        CHECK_NEAR(p[0].x, 0, 0.01); CHECK_NEAR(p[0].y, 0, 0.01);
        CHECK_NEAR(f.layout->page(0).lines[0].v, 42, 0.01);                            // the text keeps its distance
        Flat t(f.layout->document(), {});
        auto s = f.layout->find({}, std::int32_t(t.text({0, t.length()}).find(u"SECOND")));
        CHECK_NEAR(p[1].x, 100, 0.01);
        CHECK(std::fabs(p[1].y - f.layout->line(s).v - 100) < 30);                     // the paragraph of the page break may come before it
        for (const LineBox& l : f.layout->page(0).lines) if (l.v < p[1].y + 60 && l.v + l.height > p[1].y) CHECK(l.u + l.width <= p[1].x + 0.5 || l.u >= p[1].x + 80 - 0.5);
    }
    CHECK(f.height > 400 && f.height < 3000);
    showForm("form-pictures", f);
}
TEST(form_print_vertical) {
    Document d = Document::blank();
    mutableSection(d, 0).writing = Writing::verticalRl;
    std::string words;
    for (int i = 0; i < 60; ++i) words += "吾輩は猫である。名前はまだ無い。";
    type(d, 0, words);
    const PageSetup& g = d.sections[0]->page;
    picture(d, 1, {g.width - g.right - 60, g.top + 10, 40, 40}, 0x2060C0);             // 20 points from the right edge of the text
    auto f = formPages(d, 200, 150);
    CHECK(f.parts.size() > 2);
    double y = 0;
    for (const auto& p : f.parts) { CHECK_NEAR(p.top, y, 0.01); CHECK_NEAR(p.height, 150, 0.01); y += p.height; CHECK(f.layout->page(p.page).writing == Writing::verticalRl); }
    CHECK_NEAR(f.height, y, 0.01);
    CHECK_NEAR(f.layout->document().pictures[0].x, 200 - 60, 0.01);
    CHECK_NEAR(f.layout->document().pictures[0].y, 10, 0.01);
    std::int32_t at = 0;                          // all of the text is there, once
    for (const auto& p : f.parts) for (const LineBox& l : f.layout->page(p.page).lines) { CHECK_EQ(l.from, at); at = l.to; }
    CHECK_EQ(at, end(d));
    showForm("form-vertical", f);
}
TEST(form_print_mixed) {                          // and longer than one page of a PDF
    Document d = Document::blank();
    std::string words;
    for (int i = 0; i < 1300; ++i) words += "Line " + std::to_string(i) + "\r";
    type(d, 0, words);
    insertSection(d, end(d), 1);
    mutableSection(d, 1).writing = Writing::verticalRl;
    type(d, end(d), "縦書き");
    auto f = formPages(d, 200, 100);
    CHECK_EQ(f.parts.size(), std::size_t(3));
    CHECK(f.parts[0].height > 14000 && f.parts[1].height < 14000 && f.parts[2].height == 100);
    PdfOptions o;
    o.first = o.last = 1; o.height = f.parts[1].height;
    CHECK(bool(writePdf({f.layout}, o)));
    PageLook k;
    k.from = 14000; k.height = 50;
    int w = 0, h = 0;
    auto b = pageImage(*f.layout, 0, 2, k, &w, &h);
    CHECK(b && w == 400 && h == 100);
}
TEST(form_print_notes) {                          // a footnote comes right after the text, not at the end of a page of 14,400 points
    Document d = Document::blank();
    type(d, 0, "Text with a note");
    Object n;
    n.kind = Object::Kind::footnote;
    auto note = std::make_shared<Blocks>();
    note->items.push_back(makeParagraph(u"This is what the note says."));
    n.note = note;
    insertObject(d, {}, end(d), n);
    auto f = formPages(d, 300, 100);
    CHECK_EQ(f.layout->page(0).lines.size(), std::size_t(2));
    CHECK(f.height > 30 && f.height < 90);
    showForm("form-notes", f);
}
static std::string divided(const std::u16string& word, const std::string& language) {
    std::u16string s;
    std::size_t from = 0;
    for (std::int32_t p : hyphenPoints(word, language)) { s += word.substr(from, std::size_t(p) - from) + u"-"; from = std::size_t(p); }
    return toUtf8(s + word.substr(from));
}
TEST(hyphen_words) {
    CHECK_EQ(divided(u"hyphenation", "en-US"), std::string("hy-phen-ation"));
    CHECK_EQ(divided(u"table", "en-US"), std::string("ta-ble"));                       // an exception of the file
    CHECK_EQ(divided(u"present", "en-US"), std::string("present"));                    // one that is not divided at all
    CHECK_EQ(divided(u"silbentrennung", "de-DE"), std::string("sil-ben-tren-nung"));
    CHECK_EQ(divided(u"österreichische", "de-AT"), std::string("ös-ter-rei-chi-sche"));               // another region of the language
    CHECK_EQ(divided(u"ordinateur", "fr-FR"), std::string("or-di-na-teur"));
    CHECK_EQ(divided(u"ordenador", "es-ES"), std::string("or-de-na-dor"));
    CHECK_EQ(divided(u"collaborazione", "it-IT"), std::string("col-la-bo-ra-zio-ne"));
    CHECK_EQ(divided(u"lettergrepen", "nl-NL"), std::string("let-ter-gre-pen"));
    CHECK_EQ(divided(u"computador", "pt-BR"), std::string("com-pu-ta-dor"));
    CHECK_EQ(divided(u"слово", "ru-RU"), std::string("слово"));                        // no patterns: left whole
}
TEST(layout_hyphenation) {
    Document d = Document::blank();
    std::string words;
    for (int i = 0; i < 30; ++i) words += "Hyphenation considerably improves justification of representative paragraphs. ";
    type(d, 0, words);
    formatParagraphs(d, {}, {0, 0}, [](Paragraph& p) { Props x = *p.props; x.set(prop::align, 3); p.props = share(std::move(x)); });
    PageSetup& g = mutableSection(d, 0).page;
    g.width = g.left + g.right + 180;
    auto broken = [&](const LayoutPtr& l) { int n = 0; for (std::int32_t p = 0; p < l->pages(); ++p) for (const LineBox& x : l->page(p).lines) n += x.hyphen; return n; };
    auto plain = Layout::of(d, false);
    CHECK_EQ(broken(plain), 0);                   // off unless document property 107 is 1
    d.settings.hyphenation = true;
    auto l = Layout::of(d, false);
    CHECK(broken(l) > 5);
    CHECK(l->lineCount() <= plain->lineCount());
    std::int32_t at = 0;
    for (std::int32_t p = 0; p < l->pages(); ++p) for (const LineBox& x : l->page(p).lines) { CHECK_EQ(x.from + l->shift(p), at); at = x.to + l->shift(p); }         // no text is lost or added
    show("hyphenation", l, 1);
}
