// Everything a document can hold; used by the tests of every format.
#include "sample.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "render/Render.h"
#include "typography/Typography.h"

using namespace wr;
Document sampleDocument() {
    Document d = Document::blank();
    d.info = {"Title & more", "Subject", "Author", "Company", "Notes\nline 2", 1.7e9, 1.71e9};
    d.styles.push_back({"y1", "見出し 1", "Alt+1", true, false, Props().set(prop::size, 18.0).set(prop::bold, 1)});
    d.lists.push_back({"l1", {{1, u"%1.", 1, 0, 24}, {2, u"%2)", 3, 24, 24}, {0, u"\u2022", 1, 48, 18}}});
    auto para = [&](const char* t, Props p, Props c = {}) { return makeParagraph(toUtf16(t), share(c), share(p)); };
    Blocks b;
    b.items.push_back(para("見出し", Props().set(prop::style, std::string("y1")).set(prop::outline, 1).set(prop::keepNext, 1).set(prop::spaceAfter, 6), Props().set(prop::size, 18.0).set(prop::bold, 1)));
    {
        Paragraph p = *para("Plain bold\tital\nlink 漢字 x\u00ADy", Props().set(prop::align, 3).set(prop::left, 36).set(prop::indent, -18).set(prop::right, 12).set(prop::lineSpacing, 1.5).setTabs({{100, 1, u""}, {200, 3, u"."}, {300, 4, u"-"}}));
        auto run = [&](std::int32_t n, Props c, std::shared_ptr<const Link> l = nullptr, std::shared_ptr<const Ruby> r = nullptr) { p.runs.push_back({n, share(c), l, r}); };
        p.runs.clear();
        run(6, {});
        run(5, Props().set(prop::bold, 1).set(prop::color, 0xCC0000).set(prop::font, std::string("Times New Roman")).set(prop::fontEast, std::string("Hiragino Mincho ProN")));
        run(5, Props().set(prop::italic, 1).set(prop::underline, 3).set(prop::underlineColor, 0x00AA00).set(prop::highlight, 0xFFFF00));
        run(4, {}, std::make_shared<const Link>(Link{1, "https://example.com/?a=1&b=2", 0, false}));
        run(1, {});
        run(2, {}, nullptr, std::make_shared<const Ruby>(Ruby{u"かんじ", 0}));
        run(4, Props().set(prop::script, 1).set(prop::strike, 1).set(prop::caps, 2).set(prop::spacing, 1.5).set(prop::languageTag, std::string("fr-FR")));
        p.bookmarks.push_back({"b1", "place", 2, 8});
        b.items.push_back(std::make_shared<const Paragraph>(std::move(p)));
    }
    b.items.push_back(para("First item", Props().set(prop::listId, std::string("l1")).set(prop::listLevel, 1)));
    b.items.push_back(para("Nested item", Props().set(prop::listId, std::string("l1")).set(prop::listLevel, 2)));
    b.items.push_back(para("Boxed", Props().set(prop::borderTop, 1).set(prop::borderBottom, 1).set(prop::borderLeft, 1).set(prop::borderRight, 1).set(prop::borderColor, 0x336699).set(prop::borderBack, 0xEEF3F8).set(prop::borderSpace, 4).set(prop::pageBreakBefore, 1)));
    {
        Table t = makeTable(3, 3, 300, nullptr);
        t.headerRows = 1; t.align = 1; t.title = "Prices"; t.description = "A table of prices";
        t.rows[1].height = 30; t.rows[1].rule = 1;
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) t.rows[std::size_t(r)].cells[std::size_t(c)].content.items = {para(("r" + std::to_string(r) + "c" + std::to_string(c)).c_str(), {})};
        t.rows[0].cells[0].shading = 0xDDEEFF; t.rows[1].cells[1].vertical = 1; t.rows[1].cells[1].margins = {5, 6, 7, 8};
        mergeCells(t, 0, 0, 0, 1);
        mergeCells(t, 1, 2, 2, 2);
        b.items.push_back(std::make_shared<const Table>(std::move(t)));
    }
    b.items.push_back(para("The end.", {}));
    setStoryBlocks(d, {}, 0, b);
    std::int32_t at = Flat(d, {}).length();
    auto object = [&](Object o) { at = insertObject(d, {}, at, std::move(o)); };
    Pixels px;
    px.width = px.height = 2;
    px.bgra = {0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 255};
    std::string asset = d.addAsset(makeAsset(encodePixels(px.bgra.data(), 2, 2, 8, 1).value));
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='20'><rect width='40' height='20' fill='teal'/></svg>";
    std::string vector = d.addAsset(makeAsset(Bytes(svg.begin(), svg.end())));
    using K = Object::Kind;
    Object o;
    o.kind = K::picture; o.asset = asset; o.width = 60; o.height = 40; o.alt = "Four \"colours\""; o.crop = {0.1, 0, 0, 0.2}; object(o);
    o = {}; o.kind = K::picture; o.asset = vector; o.width = 40; o.height = 20; o.alt = "Teal"; object(o);
    o = {}; o.kind = K::field; o.table = 3; o.field = 7; o.tableName = "Invoices"; o.fieldName = "Total"; o.format = "###,##0"; o.cached = "128,000"; object(o);
    o = {}; o.kind = K::expression; o.source = "String:C10(1+1)"; o.cached = "2"; object(o);
    o = {}; o.kind = K::pageNumber; o.numberFormat = 4; object(o);
    o = {}; o.kind = K::pageCount; object(o);
    o = {}; o.kind = K::dateTime; o.dateFormat = 1; o.timeFormat = 2; o.cached = "2026-01-02 10:11"; object(o);
    o = {}; o.kind = K::footnote; auto note = std::make_shared<Blocks>(); note->items = {para("A note.", {})}; o.note = note; object(o);
    Section& s = mutableSection(d, 0);
    s.stories[frameRightHeader].items = {para("Header", Props().set(prop::align, 1))};
    s.stories[frameRightFooter].items = {para("Footer", Props().set(prop::align, 2))};
    s.stories[frameFirstHeader].items = {para("First", {})};
    s.page.differentFirst = true;
    insertSection(d, Flat(d, {}).length(), 0);
    insertFragment(d, {}, Flat(d, {}).length(), fragmentOfText(u"縦書きの章。２段組。", Run{}, nullptr));
    Section& v = mutableSection(d, 1);
    v.writing = Writing::verticalRl; v.columns = 2; v.columnSpace = 24; v.separator = true; v.page.width = 841.89; v.page.height = 595.28; v.numberFormat = 3; v.firstNumber = 5; v.grid = 18;
    PagePicture p;
    p.id = newId('g'); p.asset = asset; p.page = 1; p.x = 300; p.y = 100; p.width = 120; p.height = 80; p.wrap = 1; p.alt = "Floating";
    d.pictures.push_back(p);
    finish(d);
    return d;
}

bool cleanButFonts(const wr::Report& r) {
    const wr::json::Value v = r.toJson();
    for (const char* list : {"stripped", "preserved", "degraded", "unresolvedFields", "warnings", "convertedResources"}) if (v[list].size()) return false;
    for (const auto& f : v["substitutedFonts"].items()) if (wr::fontInstalled(f["requested"].string())) return false;
    return true;
}
