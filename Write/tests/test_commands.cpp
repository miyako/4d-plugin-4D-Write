// The WR language, with a host that is not 4D. Every command runs at least once.
#include "host.h"
#include "sample.h"
#include "render/Render.h"
#include "test.h"
#include <set>

using namespace wr;

namespace {
struct Fixture { TestHost host; Caller wr{host, {}}; std::int32_t a = 0; Fixture() { wr("WR New offscreen area"); a = std::int32_t(wr.number()); } ~Fixture() { wr("WR DELETE OFFSCREEN AREA", {I(a)}); wr("WR ON ERROR", {S("")}); } void text(const char* t) { wr("WR INSERT TEXT", {I(a), S(t)}); } void select(int x, int y) { wr("WR SET SELECTION", {I(a), I(x), I(y)}); } std::string all() { wr("WR Get text", {I(a), I(0), I(1 << 30)}); return wr.text(); } };
Bytes picture() { std::vector<std::uint8_t> p(20 * 10 * 4, 0x80); return encodePixels(p.data(), 20, 10, 80, 1).value; }
}

TEST(commands_table) {
    CHECK_EQ(commandTable().size(), std::size_t(173));
    Fixture f;
    // No command is without a handler: with an area that does not exist each says 1022, or does its work.
    for (const CommandInfo& c : commandTable()) {
        if (c.parameters.empty() || std::string(c.parameters[0].name) != "area" || c.selector == 26 - 2) continue;
        std::vector<Arg> a{I(99999)};
        CallResult r = call(f.host, c.selector, a);
        bool fine = r.error == Err::area || std::string(c.name) == "WR Error number";
        if (!fine) std::printf("  %s: %d\n", c.name, int(r.error));
        CHECK(fine);
    }
}
TEST(commands_text) {
    Fixture f;
    f.text("Hello world.\rSecond  paragraph");
    CHECK_EQ(f.all(), std::string("Hello world.\rSecond  paragraph"));
    f.select(0, 5);
    f.wr("WR Get selected text", {I(f.a)});
    CHECK_EQ(f.wr.text(), std::string("Hello"));
    f.wr("WR SET SELECTION", {I(f.a), I(5), I(2)});
    CHECK(f.wr.error() == Err::selection);
    f.wr("WR Error number", {I(f.a)});
    CHECK_NEAR(f.wr.number(), 1013, 0);
    f.wr("WR Error text", {I(1013)});
    CHECK(!f.wr.text().empty());
    f.wr("WR GET SELECTION", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 0, 0);
    CHECK_NEAR(f.wr.num(2), 5, 0);
    f.wr("WR Error number", {I(f.a)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.select(2, 2);
    f.wr("WR GET WORDS", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 0, 0); CHECK_NEAR(f.wr.num(2), 6, 0); CHECK_NEAR(f.wr.num(3), 1, 0);
    f.wr("WR GET PARAGRAPHS", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 0, 0); CHECK_NEAR(f.wr.num(2), 13, 0);
    f.select(0, 0);
    f.wr("WR Find", {I(f.a), S("SECOND"), I(0), I(0), I(0)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR GET SELECTION", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 13, 0);
    f.wr("WR Find", {I(f.a), S("SECOND"), I(0), I(1), I(1)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR Find", {I(77777), S("x"), I(0), I(0), I(0)});
    CHECK_NEAR(f.wr.number(), -1, 0);
    f.select(0, 0);
    f.wr("WR Replace", {I(f.a), S("o"), S("00"), I(0), I(0), I(1), I(0)});
    CHECK_NEAR(f.wr.number(), 3, 0);
    CHECK_EQ(f.all(), std::string("Hell00 w00rld.\rSec00nd  paragraph"));
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(1)});
    CHECK_EQ(f.all(), std::string("Hello world.\rSecond  paragraph"));       // one step
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(2)});
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(1)});
    f.select(5, 5);
    f.wr("WR BACKSPACE", {I(f.a)});
    f.select(0, 1);
    f.wr("WR DELETE SELECTION", {I(f.a)});
    CHECK_EQ(f.all(), std::string("ell world.\rSecond  paragraph"));
    f.wr("WR SELECT", {I(f.a), I(2), I(2)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR Get selected text", {I(f.a)});
    CHECK_EQ(f.wr.text(), std::string("Second  paragraph"));
    f.wr("WR Get styled text", {I(f.a)});
    Bytes styled = f.wr.bytes();
    f.select(0, 0);
    f.wr("WR INSERT STYLED TEXT", {I(f.a), Arg{styled}});
    CHECK_EQ(f.all(), std::string("Second  paragraphell world.\rSecond  paragraph"));
    f.wr("WR INSERT STYLED TEXT", {I(f.a), Arg{Bytes{1, 2, 3}}});
    CHECK(f.wr.error() == Err::blob);
    f.wr("WR Area to blob", {I(f.a), I(1)});
    Bytes b = f.wr.bytes();
    f.wr("WR Direct find", {Arg{b}, S("ell"), I(0), I(0)});
    CHECK(f.wr.number() > 0);
    f.wr("WR Direct find", {Arg{b}, S("zzz"), I(0), I(0)});
    CHECK_NEAR(f.wr.number(), -1, 0);
    f.wr("WR Direct find", {Arg{Bytes{1}}, S("zzz"), I(0), I(0)});
    CHECK_NEAR(f.wr.number(), -2, 0);
}
TEST(commands_format) {
    Fixture f;
    f.text("one two three\rfour");
    f.select(4, 7);
    f.wr("WR SET TEXT PROPERTY", {I(f.a), I(0), I(1)});
    f.wr("WR Get text property", {I(f.a), I(0)});
    CHECK_NEAR(f.wr.number(), 1, 0); CHECK_NEAR(f.wr.num(2), 1, 0);
    f.select(0, 7);
    f.wr("WR Get text property", {I(f.a), I(0)});
    CHECK_NEAR(f.wr.num(2), 0, 0);
    f.wr("WR GET COMMAND INFO", {I(f.a), I(502)});
    CHECK_NEAR(f.wr.num(2), 2, 0); CHECK_NEAR(f.wr.num(5), 1, 0);
    f.wr("WR SET TEXT PROPERTY", {I(f.a), I(999), I(1)});
    CHECK(f.wr.error() == Err::textProperty);
    f.wr("WR SET TEXT PROPERTY", {I(f.a), I(8), I(-4)});
    CHECK(f.wr.error() == Err::textValue);
    // Margins count from the edge of the paper: a new paragraph's is that of the text.
    f.wr("WR Get doc property", {I(f.a), I(29)});
    double left = f.wr.number();
    f.wr("WR Get text property", {I(f.a), I(35)});
    CHECK_NEAR(f.wr.number(), left, 1e-6);
    f.wr("WR SET TEXT PROPERTY", {I(f.a), I(35), D(left + 2)});
    f.wr("WR Get text property", {I(f.a), I(35)});
    CHECK_NEAR(f.wr.number(), left + 2, 1e-6);
    f.wr("WR SET FONT", {I(f.a), S("No Such Font 123")});
    CHECK(f.wr.error() == Err::font);
    f.wr("WR FONTS TO ARRAY", {Arg{TextArray{}}});
    const auto names = std::get<TextArray>(f.wr.out(0)->v).items;
    CHECK(names.size() > 3);
    f.wr("WR SET FONT", {I(f.a), Arg{names[0]}});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR Get font", {I(f.a)});
    CHECK_EQ(f.wr.text(), names[0]);
    // Tabs
    f.wr("WR ADD TAB", {I(f.a), D(5), I(3), S(".")});
    f.wr("WR ADD TAB", {I(f.a), D(2), I(1), S("")});
    f.wr("WR GET TAB", {I(f.a), I(2)});
    CHECK_NEAR(f.wr.num(2), 5, 1e-6); CHECK_NEAR(f.wr.num(3), 3, 0); CHECK_EQ(f.wr.str(4), std::string("."));
    f.wr("WR SET TAB", {I(f.a), I(2), D(-1), I(4), S("-")});
    f.wr("WR GET TAB", {I(f.a), I(2)});
    CHECK_NEAR(f.wr.num(2), 5, 1e-6); CHECK_NEAR(f.wr.num(3), 4, 0);
    f.wr("WR DELETE TAB", {I(f.a), I(1)});
    f.wr("WR Get text property", {I(f.a), I(64)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR GET TAB", {I(f.a), I(2)});
    CHECK(f.wr.error() == Err::tabNumber);
    f.wr("WR ADD TAB", {I(f.a), D(5), I(9), S("")});
    CHECK(f.wr.error() == Err::tabAlignment);
}
TEST(commands_styles) {
    Fixture f;
    f.text("alpha beta\rgamma");
    f.wr("WR Create stylesheet", {I(f.a), S("Strong"), I(0), S("k")});
    std::int32_t n = std::int32_t(f.wr.number());
    CHECK(n >= 1);
    f.wr("WR SET STYLESHEET TEXT PROP", {I(f.a), I(n), I(0), I(1), I(1)});
    f.wr("WR SET STYLESHEET TEXT PROP", {I(f.a), I(n), I(8), I(20), I(1)});
    f.wr("WR Get stylesheet text prop", {I(f.a), I(n), I(8)});
    CHECK_NEAR(f.wr.number(), 20, 0); CHECK_NEAR(f.wr.num(3), 1, 0);
    f.select(0, 5);
    f.wr("WR APPLY STYLESHEET", {I(f.a), I(n)});
    f.wr("WR Get text property", {I(f.a), I(8)});
    CHECK_NEAR(f.wr.number(), 20, 0);
    f.wr("WR SET STYLESHEET TEXT PROP", {I(f.a), I(n), I(8), I(30), I(1)});
    f.wr("WR UPDATE STYLESHEET", {I(f.a), I(n)});
    f.wr("WR Get text property", {I(f.a), I(8)});
    CHECK_NEAR(f.wr.number(), 30, 0);
    f.wr("WR GET STYLESHEET INFO", {I(f.a), I(n)});
    CHECK_EQ(f.wr.str(2), std::string("Strong")); CHECK_EQ(f.wr.str(5), std::string("k"));
    f.wr("WR SET STYLESHEET INFO", {I(f.a), I(n), S("Stronger"), I(-1), S("")});
    f.wr("WR ADD STYLESHEET TAB", {I(f.a), I(n), D(3), I(2), S("_")});
    f.wr("WR GET STYLESHEET TAB", {I(f.a), I(n), I(1)});
    CHECK_NEAR(f.wr.num(3), 3, 1e-6);
    f.wr("WR SET STYLESHEET TAB", {I(f.a), I(n), I(1), D(4), I(-1), S("")});
    f.wr("WR DELETE STYLESHEET TAB", {I(f.a), I(n), I(1)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR SET STYLESHEET FONT", {I(f.a), I(n), S("")});
    f.wr("WR Get stylesheet font", {I(f.a), I(n)});
    CHECK(f.wr.text().empty());
    f.wr("WR DELETE STYLESHEET", {I(f.a), I(n)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR APPLY STYLESHEET", {I(f.a), I(99)});
    CHECK(f.wr.error() == Err::stylesheet);
}
TEST(commands_references) {
    Fixture f;
    f.wr("WR INSERT FIELD", {I(f.a), I(1), I(1)});
    CHECK(f.wr.error() == Err::ok);
    CHECK_EQ(f.host.computed, 1);
    f.wr("WR INSERT FIELD", {I(f.a), I(1), I(3)});
    CHECK(f.wr.error() == Err::blobField);
    f.wr("WR INSERT FIELD", {I(f.a), I(9), I(1)});
    CHECK(f.wr.error() == Err::field);
    f.text(" ");
    f.wr("WR INSERT EXPRESSION", {I(f.a), S("Current date"), S("###"), I(1), I(2)});
    f.wr("WR SELECT", {I(f.a), I(1), I(2)});
    f.wr("WR GET REFERENCE", {I(f.a)});
    CHECK_EQ(f.wr.str(3), std::string("Current date")); CHECK_NEAR(f.wr.num(4), 2, 0); CHECK_NEAR(f.wr.num(6), 1, 0);
    f.wr("WR SELECT", {I(f.a), I(1), I(1)});
    f.wr("WR GET REFERENCE", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 1, 0); CHECK_NEAR(f.wr.num(4), 1, 0);
    f.wr("WR Count", {I(f.a), I(4)});
    CHECK_NEAR(f.wr.number(), 2, 0);
    // Merge: one document for each record, and the source stays as it is.
    f.wr("WR Area to blob", {I(f.a), I(0)});
    Bytes before = f.wr.bytes();
    f.wr("WR PRINT MERGE", {I(f.a), I(1), I(0)});
    CHECK(f.wr.error() == Err::ok);
    CHECK_EQ(f.host.printedDocuments, 3);
    f.wr("WR Area to blob", {I(f.a), I(0)});
    CHECK(f.wr.bytes() == before);
    // Freezing makes text, in one step.
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(9010)});
    CHECK_EQ(f.all(), std::string("Ada <Current date>"));
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(1)});
    f.wr("WR Count", {I(f.a), I(4)});
    CHECK_NEAR(f.wr.number(), 2, 0);
    // Trust 0: expressions are not computed, fields are.
    f.wr("WR SET AREA PROPERTY", {I(f.a), I(104), I(0)});
    f.host.computed = 0;
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(803)});
    CHECK(f.wr.error() == Err::untrusted);
    CHECK_EQ(f.host.computed, 1);
    f.wr("WR Validate references", {I(f.a)});
    CHECK(f.wr.text().find("untrusted") != std::string::npos);
    f.host.coop = false;
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(803)});
    CHECK(f.wr.error() == Err::cooperative);
    f.host.coop = true;
    f.select(0, 0);
    f.wr("WR INSERT PAGE NUMBER", {I(f.a), I(4), I(1)});
    f.select(0, 1);
    f.wr("WR GET PAGE NUMBER FORMAT", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 4, 0); CHECK_NEAR(f.wr.num(2), 1, 0);
    f.select(0, 0);
    f.wr("WR INSERT DATE AND TIME", {I(f.a), I(2), I(3)});
    f.select(0, 1);
    f.wr("WR GET DATE AND TIME FORMAT", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 2, 0); CHECK_NEAR(f.wr.num(2), 3, 0);
    f.select(0, 0);
    f.wr("WR INSERT HTML EXPRESSION", {I(f.a), S("<b>x</b>")});
    f.select(0, 1);
    f.wr("WR Get HTML expression", {I(f.a)});
    CHECK_EQ(f.wr.text(), std::string("<b>x</b>"));
    f.select(0, 0);
    f.wr("WR INSERT RTF EXPRESSION", {I(f.a), S("\\b x")});
    f.select(0, 1);
    f.wr("WR Get RTF expression", {I(f.a)});
    CHECK_EQ(f.wr.text(), std::string("\\b x"));
    f.select(0, 0);
    f.wr("WR INSERT HYPERLINK", {I(f.a), I(1), I(1), S("4D"), S("https://4d.com"), I(7)});
    f.select(1, 1);
    f.wr("WR GET HYPERLINK", {I(f.a)});
    CHECK_EQ(f.wr.str(3), std::string("4D")); CHECK_EQ(f.wr.str(4), std::string("https://4d.com")); CHECK_NEAR(f.wr.num(5), 7, 0);
}
TEST(commands_pictures) {
    Fixture f;
    f.text("a");
    f.wr("WR INSERT PICTURE", {I(f.a), Arg{Picture{picture()}}});
    CHECK(f.wr.error() == Err::ok);
    f.select(1, 2);
    f.wr("WR GET PICTURE SIZE", {I(f.a)});
    double w = f.wr.num(1);
    CHECK(w > 0);
    f.wr("WR SET PICTURE SIZE", {I(f.a), D(w * 2), D(1)});
    f.wr("WR GET PICTURE SIZE", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), w * 2, 1e-5); CHECK_NEAR(f.wr.num(3), w, 1e-5);
    f.wr("WR Get selected picture", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 0, 0);
    CHECK(f.wr.bytes() == picture());
    f.wr("WR INSERT PICTURE", {I(f.a), Arg{Picture{picture()}}, I(1), D(2), D(3), I(1)});
    f.wr("WR GET PICTURE IN PAGE INFO", {I(f.a), I(1)});
    CHECK_NEAR(f.wr.num(2), 1, 0); CHECK_NEAR(f.wr.num(3), 1, 0); CHECK_NEAR(f.wr.num(5), 2, 1e-6); CHECK_NEAR(f.wr.num(6), 3, 1e-6);
    f.wr("WR SET PICTURE IN PAGE INFO", {I(f.a), I(1), I(-4), I(-1), I(0), D(-1), D(4), D(-1), D(-1)});
    f.wr("WR GET PICTURE IN PAGE INFO", {I(f.a), I(1)});
    CHECK_NEAR(f.wr.num(5), 2, 1e-6); CHECK_NEAR(f.wr.num(6), 4, 1e-6);
    f.wr("WR SELECT PICTURE IN PAGE", {I(f.a), I(1)});
    f.wr("WR Get selected picture", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 1, 0);
    f.wr("WR DELETE PICTURE IN PAGE", {I(f.a), I(1)});
    f.wr("WR DELETE PICTURE IN PAGE", {I(f.a), I(1)});
    CHECK(f.wr.error() == Err::pictureNumber);
    f.wr("WR INSERT PICTURE", {I(f.a), Arg{Picture{Bytes{1, 2, 3}}}});
    CHECK(f.wr.error() == Err::pictureFormat);
}
TEST(commands_area) {
    Fixture f;
    f.text("Page one");
    f.wr("WR Area to picture", {I(f.a), I(0), I(1)});
    Bytes pic = f.wr.bytes();
    f.wr("WR New offscreen area");
    std::int32_t b = std::int32_t(f.wr.number());
    CHECK(b != f.a);
    f.wr("WR PICTURE TO AREA", {I(b), Arg{Picture{pic}}});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR Insert picture area", {I(b), Arg{Picture{pic}}, I(1)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR Get text", {I(b), I(0), I(100)});
    CHECK_EQ(f.wr.text(), std::string("Page onePage one"));
    f.wr("WR PICTURE TO AREA", {I(b), Arg{Picture{picture()}}});
    CHECK(f.wr.error() == Err::noDocument);
    f.wr("WR DELETE OFFSCREEN AREA", {I(b)});
    f.wr("WR Get text", {I(b), I(0), I(100)});
    CHECK(f.wr.error() == Err::area);
    f.wr("WR Build preview", {I(f.a), I(1)});
    PictureInfo i = pictureInfo(f.wr.bytes());
    CHECK_EQ(i.mime, std::string("image/png")); CHECK_NEAR(i.width, 595.28, 1);
    for (int k = 1; k <= 3; ++k) { f.wr("WR SET AREA PROPERTY", {I(f.a), I(109), I(k)}); f.wr("WR Build preview", {I(f.a), I(1)}); CHECK(f.wr.bytes().size() > 100); }
    f.wr("WR Build preview", {I(f.a), I(9)});
    CHECK(f.wr.error() == Err::page);
    f.wr("WR SET AREA PROPERTY", {I(f.a), I(13), I(1000)});
    CHECK(f.wr.error() == Err::optionValue);
    f.wr("WR SET AREA PROPERTY", {I(f.a), I(6), I(1), S("Letter")});
    f.wr("WR GET AREA PROPERTY", {I(f.a), I(6)});
    CHECK_EQ(f.wr.str(3), std::string("Letter"));
    f.wr("WR SET CURSOR POSITION", {I(f.a), I(1), I(1), I(1), I(3)});
    f.wr("WR GET CURSOR POSITION", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 1, 0); CHECK_NEAR(f.wr.num(2), 1, 0); CHECK_NEAR(f.wr.num(3), 1, 0); CHECK_NEAR(f.wr.num(4), 3, 0);
    f.wr("WR SET CURSOR POSITION", {I(f.a), I(1), I(1), I(7), I(1)});
    CHECK(f.wr.error() == Err::line);
    f.wr("WR GET CURSOR COORDINATES", {I(f.a)});
    CHECK(f.wr.num(1) > 2 && f.wr.num(3) > 0.2);
    f.wr("WR SET FRAME", {I(f.a), I(1)});
    f.text("Header");
    f.wr("WR Get frame", {I(f.a)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    CHECK_EQ(f.all(), std::string("Header"));
    f.wr("WR SET FRAME", {I(f.a), I(0)});
    CHECK_EQ(f.all(), std::string("Page one"));
    f.wr("WR SET DOC PROPERTY", {I(f.a), I(24), I(2)});
    f.wr("WR Get doc property", {I(f.a), I(24)});
    CHECK_NEAR(f.wr.number(), 2, 0);
    f.wr("WR SET DOC PROPERTY", {I(f.a), I(4711), I(2)});
    CHECK(f.wr.error() == Err::docProperty);
    f.wr("WR COLOR TO RGB", {I(0xFF8000)});
    CHECK_NEAR(f.wr.num(1), 65535, 0);
    f.wr("WR RGB to color", {I(65535), I(32896), I(0)});
    CHECK_NEAR(f.wr.number(), 0xFF8000, 0);
    f.wr("WR RGB to color", {I(70000), I(0), I(0)});
    CHECK(f.wr.error() == Err::parameter1);
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(208)});
    CHECK(f.wr.error() == Err::needsForm);
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(4242)});
    CHECK(f.wr.error() == Err::command);
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(500)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR LOCK COMMAND", {I(f.a), I(502), I(1)});
    f.wr("WR GET COMMAND INFO", {I(f.a), I(502)});
    CHECK_NEAR(f.wr.num(5), 0, 0);
    f.wr("WR UPDATE MODE", {I(f.a), I(0)});
    f.wr("WR REDRAW", {I(f.a)});
    f.wr("WR UPDATE MODE", {I(f.a), I(1)});
    f.wr("WR SCROLL TO SELECTION", {I(f.a)});
    f.wr("WR Mouse to selection", {I(f.a), I(3), I(3)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR TEXT ACCESS", {I(f.a), I(1)});
    f.wr("WR Get doc property", {I(f.a), I(10)});
    CHECK_NEAR(f.wr.number(), 0, 0);
}
TEST(commands_files) {
    Fixture f;
    f.text("Saved text");
    f.wr("WR SET DOCUMENT INFO", {I(f.a), S("T"), S("S"), S("A"), S("C"), S("N")});
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/Report.RTF"), S("4WWD")});
    CHECK_EQ(f.wr.str(1), std::string("/x/Report.4ww"));
    CHECK(f.host.ok);
    f.wr("WR GET AREA PROPERTY", {I(f.a), I(3)});
    CHECK_NEAR(f.wr.num(2), 0, 0);
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/Old.4W7"), S("4WR7")});
    CHECK_EQ(f.wr.str(1), std::string("/x/Old.4W7"));
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/t.txt"), S("ASC8")});
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/t.pdf"), S(" PDF  ")});
    CHECK(sniff(f.host.files["/x/t.pdf"]) == Format::pdf);
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/t"), S("NOPE")});
    CHECK(f.wr.error() == Err::fileType);
    f.wr("WR SAVE DOCUMENT", {I(f.a), S(""), S("")});
    CHECK(f.wr.error() == Err::path && !f.host.ok);
    f.host.files["/x/legacy.4w7"] = Bytes{'4', 'W', 'R', '7', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    f.wr("WR SAVE DOCUMENT", {I(f.a), S("/x/legacy.4w7"), S("4WR7")});
    CHECK(f.wr.error() == Err::fileType);           // never overwritten
    f.wr("WR OPEN DOCUMENT", {I(f.a), S("/x/legacy.4w7")});
    CHECK(f.wr.error() == Err::legacy);
    f.wr("WR OPEN DOCUMENT", {I(f.a), S("/x/missing.docx")});
    CHECK(f.wr.error() == Err::notFound);
    CHECK_EQ(f.all(), std::string("Saved text"));
    f.wr("WR OPEN DOCUMENT", {I(f.a), S("/x/t.txt")});
    CHECK_EQ(f.wr.str(2), std::string("ASC8"));
    f.wr("WR OPEN DOCUMENT", {I(f.a), S("/x/Report.4ww")});
    CHECK_EQ(f.wr.str(2), std::string("4WWD"));
    f.wr("WR GET DOCUMENT INFO", {I(f.a)});
    CHECK_EQ(f.wr.str(1), std::string("T")); CHECK_EQ(f.wr.str(5), std::string("N"));
    CHECK(std::get<Date>(f.wr.out(8)->v).year >= 2024);
    f.wr("WR LOCK DOCUMENT", {I(f.a), I(1)});
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(405)});
    CHECK(f.wr.error() == Err::unavailable);
    f.wr("WR LOCK DOCUMENT", {I(f.a), I(0)});
    f.wr("WR Get styled text", {I(f.a)});
    f.wr("WR SELECT", {I(f.a), I(2), I(1)});
    f.wr("WR Get styled text", {I(f.a)});
    Bytes fragment = f.wr.bytes();
    f.wr("WR BLOB TO AREA", {I(f.a), Arg{fragment}});
    CHECK(f.wr.error() == Err::blob);
    f.wr("WR GET DRAG SOURCE", {I(f.a)});
    CHECK(f.wr.error() == Err::noEvent);
    f.wr("WR GET DROP TARGET", {I(f.a)});
    f.wr("WR GET DROP INFO", {I(f.a)});
    CHECK(f.wr.error() == Err::noEvent);
}
TEST(commands_print) {
    Fixture f;
    f.text("Print me");
    f.wr("WR PRINT", {I(f.a), I(0), I(2)});
    CHECK_EQ(f.host.printedPages, 1);
    f.wr("WR SET PRINT OPTION", {I(f.a), I(9), I(3), I(0), S("/x/out.pdf")});
    f.wr("WR PRINT", {I(f.a), I(1), I(1)});
    CHECK(sniff(f.host.files["/x/out.pdf"]) == Format::pdf);
    f.wr("WR SET PRINT OPTION", {I(f.a), I(1), I(0), I(0), S("A5")});
    f.wr("WR GET PRINT OPTION", {I(f.a), I(1)});
    CHECK_NEAR(f.wr.num(2), 595.28, 0.1); CHECK_EQ(f.wr.str(4), std::string("A5"));
    f.wr("WR SET PRINT OPTION", {I(f.a), I(2), I(2)});
    f.wr("WR GET PRINT OPTION", {I(f.a), I(2)});
    CHECK_NEAR(f.wr.num(2), 2, 0);
    f.wr("WR SET PRINT OPTION", {I(f.a), I(8), I(7)});
    CHECK(f.wr.error() == Err::optionValue && !f.host.ok);
    f.wr("WR SET PRINT OPTION", {I(f.a), I(4), I(5)});
    f.wr("WR Print settings to BLOB", {I(f.a)});
    Bytes b = f.wr.bytes();
    f.wr("WR SET PRINT OPTION", {I(f.a), I(4), I(1)});
    f.wr("WR BLOB TO PRINT SETTINGS", {I(f.a), Arg{b}, I(1)});
    f.wr("WR GET PRINT OPTION", {I(f.a), I(4)});
    CHECK_NEAR(f.wr.num(2), 5, 0);
    f.wr("WR BLOB TO PRINT SETTINGS", {I(f.a), Arg{Bytes{1, 2}}, I(1)});
    CHECK(f.wr.error() == Err::blob);
}
TEST(commands_extensions) {
    Fixture f;
    f.text("Intro\rEnd");
    f.select(5, 5);
    f.wr("WR INSERT TABLE", {I(f.a), I(2), I(3)});
    CHECK(f.wr.error() == Err::ok);
    f.text("cell");
    f.wr("WR Get table property", {I(f.a), I(2)});
    CHECK_NEAR(f.wr.number(), 3, 0);
    f.wr("WR SET TABLE PROPERTY", {I(f.a), I(10), I(0xFFCC00)});
    f.wr("WR Get table property", {I(f.a), I(10)});
    CHECK_NEAR(f.wr.number(), 0xFFCC00, 0);
    f.wr("WR SET ATTRIBUTE", {I(f.a), S("table"), S("tableTitle"), S("Prices")});
    f.wr("WR Get attribute", {I(f.a), S("table"), S("tableTitle")});
    CHECK_EQ(f.wr.text(), std::string("Prices"));
    f.wr("WR Count", {I(f.a), I(100)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.select(0, 0);
    f.wr("WR Get table property", {I(f.a), I(2)});
    CHECK(f.wr.error() == Err::notInTable);
    f.select(0, 5);
    f.wr("WR SET RUBY", {I(f.a), S("reading"), I(1)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR INSERT FOOTNOTE", {I(f.a), S("A note")});
    f.wr("WR INSERT BOOKMARK", {I(f.a), S("here")});
    f.wr("WR INSERT BOOKMARK", {I(f.a), S("Here")});
    f.wr("WR Count", {I(f.a), I(103)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR Count", {I(f.a), I(102)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR INSERT TOC", {I(f.a)});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR GET SELECTION", {I(f.a)});
    f.wr("WR INSERT SECTION BREAK", {I(f.a), I(0)});
    f.wr("WR Count", {I(f.a), I(101)});
    CHECK_NEAR(f.wr.number(), 2, 0);
    f.wr("WR SET SECTION PROPERTY", {I(f.a), I(2), I(1), I(1)});
    f.wr("WR Get section property", {I(f.a), I(2), I(1)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR Get section property", {I(f.a), I(1), I(1)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR SET ATTRIBUTE", {I(f.a), S("text"), S("nonsense"), S("")});
    CHECK(f.wr.error() == Err::parameter3);
    f.wr("WR SET ATTRIBUTE", {I(f.a), S("paragraph"), S("lineSpacingRule"), S("exact")});
    f.wr("WR Get attribute", {I(f.a), S("paragraph"), S("lineSpacingRule")});
    CHECK_EQ(f.wr.text(), std::string("exact"));
    f.wr("WR Get import report", {I(f.a)});
    json::Value v;
    CHECK(json::parse(f.wr.text(), v) && v.has("warnings"));
    f.wr("WR Get event info", {I(f.a)});
    CHECK(f.wr.error() == Err::noEvent);
    // The document with all this is still one that can be saved and opened.
    f.wr("WR Area to blob", {I(f.a)});
    Bytes b = f.wr.bytes();
    std::string t = f.all();
    f.wr("WR BLOB TO AREA", {I(f.a), Arg{b}});
    CHECK(f.wr.error() == Err::ok);
    CHECK_EQ(f.all(), t);
}
TEST(commands_events) {
    Fixture f;
    f.wr("WR ON EVENT", {I(f.a), I(-1), S("Watch")});
    f.wr("WR Get on event method", {I(f.a), I(0)});
    CHECK_EQ(f.wr.text(), std::string("Watch"));
    f.wr("WR Get on event method", {I(f.a), I(100)});
    CHECK(f.wr.text().empty());                     // not for extension events
    f.wr("WR ON EVENT", {I(f.a), I(6), S("x")});
    CHECK(f.wr.error() == Err::event);
    AreaPtr area = Registry::shared().get(f.a);
    f.host.answers["Watch"] = 1;
    f.host.onCall = [&](const std::string&, const std::vector<Arg>&) { Caller inner{f.host, {}}; auto keep = std::move(f.host.onCall); inner("WR Get event info", {I(f.a)}); CHECK(inner.error() == Err::ok); inner("WR INSERT TEXT", {I(f.a), S("!")}); f.host.onCall = std::move(keep); };
    CHECK(fire(f.host, area, event::key, 65, withShift));
    CHECK_EQ(f.host.calls.back().second.size(), std::size_t(6));
    f.host.onCall = {};
    CHECK_EQ(f.all(), std::string("!"));
    f.wr("WR ON COMMAND", {I(f.a), S("Menu")});
    f.wr("WR Get on command method", {I(f.a)});
    CHECK_EQ(f.wr.text(), std::string("Menu"));
    f.host.calls.clear();
    CHECK(userCommand(f.host, area, 7, nullptr) == Err::ok);
    CHECK_EQ(f.host.calls.size(), std::size_t(1));
    f.wr("WR EXECUTE COMMAND", {I(f.a), I(7)});
    CHECK_EQ(f.host.calls.size(), std::size_t(1));  // not for the language
    f.wr("WR ON ERROR", {S("Failed")});
    f.wr("WR Get on error method");
    CHECK_EQ(f.wr.text(), std::string("Failed"));
    f.wr("WR SET FRAME", {I(f.a), I(12)});
    CHECK_EQ(f.host.calls.back().first, std::string("Failed"));
    CHECK_EQ(std::get<std::int32_t>(f.host.calls.back().second[1].v), 1091);
}
TEST(commands_obsolete) {
    Fixture f;
    f.text("Some old text");
    f.select(0, 4);
    f.wr("WR O CHANGE STYLE", {I(f.a), I(0), I(3)});
    f.wr("WR O GET ATTRIBUTES", {I(f.a)});
    CHECK_NEAR(f.wr.num(3), 3, 0);
    std::int32_t font = std::int32_t(f.wr.num(1));
    f.wr("WR O Font name", {I(font)});
    std::string name = f.wr.text();
    f.wr("WR O Font number", {Arg{name}});
    CHECK_NEAR(f.wr.number(), font, 0);
    f.wr("WR O SET ATTRIBUTES", {I(f.a), I(-1), I(24), I(1), I(0xFF0000)});
    f.wr("WR O GET ATTRIBUTES", {I(f.a)});
    CHECK_NEAR(f.wr.num(2), 24, 0); CHECK_NEAR(f.wr.num(3), 2, 0); CHECK_NEAR(f.wr.num(4), 0xFF0000, 0);
    f.wr("WR O SET MARGINS", {I(f.a), I(120), I(-1), I(-1)});
    f.wr("WR O GET MARGINS", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 120, 0);
    f.wr("WR O SET TABS", {I(f.a), I(-1), I(200), I(1), I(3)});
    f.wr("WR O GET TABS", {I(f.a), Arg{Integers2D{}}});
    const auto t = std::get<Integers2D>(f.wr.out(1)->v).rows;
    CHECK_EQ(t[1][0], 1); CHECK_EQ(t[1][1], 200); CHECK_EQ(t[2][1], 3); CHECK_EQ(t[3][1], 1);
    f.wr("WR O LINE SPACING", {I(f.a), I(9)});
    f.wr("WR O TEXT ALIGNMENT", {I(f.a), I(2)});
    f.wr("WR O GET RULER", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 9, 0); CHECK_NEAR(f.wr.num(2), 2, 0);
    f.wr("WR Get text property", {I(f.a), I(33)});
    CHECK_NEAR(f.wr.number(), 5.5, 0);
    f.wr("WR O SET PREFERENCES", {I(f.a), I(2), I(1), I(0)});
    f.wr("WR O GET PREFERENCES", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 2, 0); CHECK_NEAR(f.wr.num(2), 1, 0); CHECK_NEAR(f.wr.num(3), 0, 0);
    f.select(2, 2);
    f.wr("WR O INSERT HYPHEN", {I(f.a)});
    f.wr("WR O Is Hyphen", {I(f.a)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR O REMOVE HYPHEN", {I(f.a)});
    f.wr("WR O REMOVE HYPHEN", {I(f.a)});
    CHECK(f.wr.error() == Err::noHyphen);
    f.wr("WR O CREATE STYLESHEET", {I(f.a), I(1), S("Old style"), I(font), I(18), I(1), I(0)});
    f.wr("WR O GET STYLESHEET", {I(f.a), I(1)});
    CHECK_EQ(f.wr.str(2), std::string("Old style")); CHECK_NEAR(f.wr.num(4), 18, 0); CHECK_NEAR(f.wr.num(5), 1, 0);
    f.wr("WR O SET STYLESHEET", {I(f.a), I(1), S("Renamed"), I(-1), I(0), I(0), I(-1)});
    f.wr("WR O Count Stylesheet", {I(f.a)});
    CHECK(f.wr.number() >= 1);
    f.wr("WR O DELETE STYLESHEET", {I(f.a), I(1)});
    f.wr("WR O DISPLAY MENUBAR", {I(f.a), I(1)});
    f.wr("WR Get doc property", {I(f.a), I(10)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR O DISPLAY RULER", {I(f.a), I(0)});
    f.wr("WR O DISPLAY SCROLLBARS", {I(f.a), I(0)});
    f.wr("WR O Get ScrollBars", {I(f.a)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.select(0, 0);
    f.wr("WR O Find", {I(f.a), S("OLD")});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR O Replace", {I(f.a), S("e"), S("E"), I(0), I(0), I(1)});
    CHECK_NEAR(f.wr.number(), 2, 0);
    f.wr("WR O INSERT PICTURE", {I(f.a), Arg{Picture{picture()}}});
    f.wr("WR SELECT", {I(f.a), I(4), I(1)});
    f.wr("WR O RESIZE PICTURE", {I(f.a), I(30), I(40)});
    f.wr("WR O GET PICTURE", {I(f.a)});
    CHECK_NEAR(f.wr.num(1), 30, 0); CHECK_NEAR(f.wr.num(2), 40, 0);
    f.wr("WR O MOVE PICTURE", {I(f.a), I(100)});
    f.wr("WR O RESIZE PICTURE", {I(f.a), I(0), I(0)});
    f.wr("WR O RESIZE PICTURE", {I(f.a), I(5), I(5)});
    CHECK(f.wr.error() == Err::noPicture);
    f.wr("WR O STATISTICS", {I(f.a)});
    CHECK_NEAR(f.wr.num(2), 1, 0); CHECK_NEAR(f.wr.num(5), 1, 0);
    f.wr("WR O Save to picture", {I(f.a)});
    Bytes p = f.wr.bytes();
    f.wr("WR O Picture to offscreen area", {Arg{Picture{p}}});
    std::int32_t b = std::int32_t(f.wr.number());
    CHECK(b > 0);
    f.wr("WR DELETE OFFSCREEN AREA", {I(b)});
    f.wr("WR O PICTURE TO AREA", {I(f.a), Arg{Picture{p}}});
    CHECK(f.wr.error() == Err::ok);
    f.wr("WR O Area to picture", {I(f.a)});
    CHECK(!f.wr.bytes().empty());
    f.wr("WR O OPTIONS", {I(f.a), S(""), I(0), I(-1), I(1), I(1)});
    f.wr("WR GET AREA PROPERTY", {I(f.a), I(2)});
    CHECK_NEAR(f.wr.num(2), 0, 0);
    f.wr("WR O SET PACK OPTIONS", {I(4), I(0)});
    f.wr("WR O Get pack options", {I(4)});
    CHECK_NEAR(f.wr.number(), 0, 0);
    f.wr("WR O SET PACK OPTIONS", {I(4), I(1)});
    f.wr("WR O Get page", {I(f.a), I(0)});
    CHECK_NEAR(f.wr.number(), 1, 0);
    f.wr("WR O Page number", {I(f.a)});
    f.wr("WR O STRUCTURE ACCESS", {I(f.a), I(1)});
    f.wr("WR O COMPUTE NOW", {I(f.a)});
    f.wr("WR O AUTO SAVE", {I(f.a)});
    CHECK(f.wr.error() == Err::ok);
    for (const char* n : {"WR O DO COMMAND", "WR O EXPERT COMMAND", "WR O MENU STATUS", "WR O ON MENU"}) { f.wr(n, {I(f.a), I(1)}); CHECK(f.wr.error() == Err::command); }
}
TEST(commands_menu) {
    // Every command of the menus runs or refuses politely, on a rich document, and undo brings it all back.
    TestHost host;
    AreaPtr a = Registry::shared().create(true);
    { std::lock_guard g(a->mutex); a->replaceDocument(sampleDocument()); a->select(0, 12); }
    Document before = a->document;
    int ran = 0;
    for (std::int32_t c : allCommands()) {
        if (c == 101 || c == 102 || c == 1 || c == 2) continue;
        { std::lock_guard g(a->mutex); a->select(0, 12); }
        Err e = runCommand(host, a, c);
        bool polite = e == Err::ok || e == Err::unavailable || e == Err::needsForm || e == Err::path || (c == 803 && (e == Err::expression || e == Err::field));
        if (!polite) std::printf("  command %d: %d\n", int(c), int(e));
        CHECK(polite);
        ran += e == Err::ok;
    }
    CHECK(ran > 120);
    while (a->canUndo()) a->undo();
    Registry::shared().remove(a->id);
}
TEST(commands_untrusted_code_stays_out) {             // raw HTML and RTF of a document that may not run code are not written
    for (bool trusted : {true, false}) {
        Fixture f;
        f.wr("WR INSERT HTML EXPRESSION", {I(f.a), S("<script>steal()</script>")});
        f.wr("WR INSERT RTF EXPRESSION", {I(f.a), S("\\field steal")});
        f.wr("WR SET AREA PROPERTY", {I(f.a), I(104), I(trusted ? 1 : 0)});
        for (const char* e : {"/x/t.html", "/x/t.rtf"}) {
            f.wr("WR SAVE DOCUMENT", {I(f.a), S(e), S(e[5] == 'h' ? "HTML" : "RTF")});
            const Bytes& b = f.host.files[e];
            CHECK_EQ(std::string(b.begin(), b.end()).find("steal") != std::string::npos, trusted);
        }
    }
}
TEST(commands_templates) {                        // area properties 10 and 11
    TestHost h;
    h.dialogs = true;
    AreaPtr a = Registry::shared().create(false);
    { std::lock_guard g(a->mutex); a->name = "Letter"; a->change("undo.typing", [&] { a->insertText(u"Dear reader"); }); }
    CHECK_EQ(int(runCommand(h, a, 110)), int(Err::unavailable));                       // off: the user chooses a file; this host cannot ask
    CHECK(h.files.empty());
    { std::lock_guard g(a->mutex); a->options.set(areaProp::saveTemplates, 1); }
    CHECK_EQ(int(runCommand(h, a, 110)), 0);
    CHECK_EQ(h.files.count("Letter_.4wwt"), std::size_t(1));
    const Bytes first = h.files["Letter_.4wwt"];
    CHECK_EQ(int(sniff(first)), int(Format::native));
    { std::lock_guard g(a->mutex); CHECK(a->path.empty()); CHECK(a->options.get(areaProp::modified) != 0); a->insertText(u"!"); }           // the document itself is not saved by that
    h.answer = false;
    CHECK_EQ(int(runCommand(h, a, 110)), int(Err::cancelled));                         // asks before it replaces
    CHECK(h.files["Letter_.4wwt"] == first);
    h.answer = true;
    CHECK_EQ(int(runCommand(h, a, 110)), 0);
    CHECK(h.files["Letter_.4wwt"] != first);
    std::string path = "Other_";
    CHECK_EQ(int(saveFile(h, a, path, Format::nativeTemplate)), 0);                    // WR SAVE DOCUMENT with a bare name
    CHECK_EQ(path, std::string("Other_.4wwt"));
    CHECK(bool(h.readTemplate("Other_.4wwt", true)));
    Registry::shared().remove(a->id);
}
