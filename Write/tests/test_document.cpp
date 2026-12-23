#include "test.h"
#include "core/Edit.h"
#include "core/Text.h"

using namespace wr;
static std::string all(const Document& d) { Flat f(d, {}); return toUtf8(f.text({0, f.length()})); }
static void type(Document& d, std::int32_t at, const char* t) { insertFragment(d, {}, at, fragmentOfText(toUtf16(t), Run{}, nullptr)); }

TEST(blank_document) {
    Document d = Document::blank();
    CHECK_EQ(Flat(d, {}).length(), 0);
    CHECK_EQ(d.styles.size(), 2u);
}
TEST(insert_and_read_back_exact) {
    Document d = Document::blank();
    const char* s = "請求書 👨‍👩‍👧 café";
    type(d, 0, s);
    CHECK_EQ(all(d), std::string(s));
    eraseRange(d, {}, {0, Flat(d, {}).length()});
    CHECK_EQ(all(d), std::string());
}
TEST(paragraph_marks_are_positions) {
    Document d = Document::blank();
    type(d, 0, "one\rtwo\r\nthree\nfour");
    CHECK_EQ(all(d), std::string("one\rtwo\rthree\nfour"));
    CHECK_EQ(Flat(d, {}).entries().size(), 3u);
    type(d, 3, "X");
    type(d, 5, "Y");
    CHECK_EQ(all(d), std::string("oneX\rYtwo\rthree\nfour"));
    eraseRange(d, {}, {2, 7});
    CHECK_EQ(all(d), std::string("onwo\rthree\nfour"));
}
TEST(clusters_are_not_cut) {
    Document d = Document::blank();
    type(d, 0, "a👨‍👩‍👧e\u0301b");
    Flat f(d, {});
    CHECK((snapped(f, {3, 4}) == Range{1, 9}));
    CHECK_EQ(nextCluster(f, 1, false), 9);
    CHECK_EQ(nextCluster(f, 11, true), 9);
}
TEST(runs_split_and_merge) {
    Document d = Document::blank();
    type(d, 0, "abcdef");
    auto bold = [&](Range r, double v) { formatCharacters(d, {}, r, [&](Run& x) { Props p = *x.props; if (v < 0) p.unset(prop::bold); else p.set(prop::bold, v); x.props = share(p); }); };
    bold({2, 4}, 1);
    CHECK_EQ(Flat(d, {}).entries()[0].paragraph->runs.size(), 3u);
    bold({2, 4}, -1);
    CHECK_EQ(Flat(d, {}).entries()[0].paragraph->runs.size(), 1u);
}
TEST(tables_hold_positions) {
    Document d = Document::blank();
    type(d, 0, "before\rafter");
    Table t = makeTable(2, 2, 200, nullptr);
    insertTable(d, {}, 7, t);
    Flat f(d, {});
    CHECK_EQ(f.entries().size(), 6u);
    CHECK_EQ(f.length(), 6 + 1 + 4 + 5);
    type(d, 7, "A1");
    type(d, 10, "B1");
    CHECK_EQ(all(d), std::string("before\rA1\rB1\r\r\rafter"));
    auto c = cellAt(d, {}, 10);
    CHECK(c && c->row == 0 && c->column == 1);
    updateTable(d, {}, c->table, [](Table& x) { mergeCells(x, 0, 0, 0, 1); });
    CHECK_EQ(all(d), std::string("before\rA1\rB1\r\r\rafter"));
    updateTable(d, {}, c->table, [](Table& x) { insertRows(x, 1, 2); insertColumns(x, 1, 1); });
    const Table* k = tableAt(d, {}, c->table);
    CHECK(k && k->rows.size() == 4 && k->columns.size() == 3 && k->rows[0].cells[0].colSpan == 3);
    updateTable(d, {}, c->table, [](Table& x) { deleteColumns(x, 0, 1); });
    k = tableAt(d, {}, c->table);
    CHECK(k && k->columns.size() == 2 && k->rows[0].cells[0].colSpan == 2);
    CHECK_EQ(all(d).substr(0, 12), std::string("before\rA1\rB1"));
    Range whole{7, Flat(d, {}).length() - 5};
    eraseRange(d, {}, {6, whole.last});
    CHECK_EQ(all(d), std::string("beforeafter"));
}
TEST(partly_selected_tables_only_lose_text) {
    Document d = Document::blank();
    insertTable(d, {}, 0, makeTable(1, 2, 200, nullptr));
    type(d, 0, "left");
    type(d, 5, "right");
    eraseRange(d, {}, {2, 7});
    CHECK_EQ(all(d), std::string("le\right\r").size() ? std::string("le\r") + "ght\r" : "");
}
TEST(copy_and_paste_a_part) {
    Document d = Document::blank();
    type(d, 0, "one\rtwo\rthree");
    Fragment f = copyRange(d, {}, {1, 6});
    CHECK_EQ(f.items.size(), 2u);
    insertFragment(d, {}, 13, f);
    CHECK_EQ(all(d), std::string("one\rtwo\rthreene\rtw"));
    f = copyRange(d, {}, {0, 4});
    CHECK_EQ(f.items.size(), 2u);
}
TEST(sections_split_and_join) {
    Document d = Document::blank();
    type(d, 0, "abcdef");
    insertSection(d, 3, 0);
    CHECK_EQ(d.sections.size(), 2u);
    CHECK_EQ(all(d), std::string("abc\rdef"));
    eraseRange(d, {}, {3, 4});
    CHECK_EQ(d.sections.size(), 1u);
    CHECK_EQ(all(d), std::string("abcdef"));
}
TEST(tabs_become_a_table) {
    Document d = Document::blank();
    type(d, 0, "a\tb\tc\r1\t2\rend");
    CHECK(tabbedToTable(d, {}, {0, 9}, 300));
    CHECK_EQ(all(d), std::string("a\rb\rc\r1\r2\r\rend"));
}
