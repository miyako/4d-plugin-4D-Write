#include "test.h"
#include "sample.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "render/Render.h"

using namespace wr;
TEST(native_round_trip) {
    Document d = sampleDocument();
    json::Value view = json::Value::object();
    view.set("zoom", 150);
    Bytes a = writeNative(d, view);
    CHECK(sniff(a) == Format::native);
    Loaded l = readNative(a);
    CHECK(l.error == Err::ok);
    CHECK_EQ(l.settings["zoom"].integer(), 150);
    CHECK_EQ(documentToJson(l.document).dump(), documentToJson(d).dump());
    CHECK(writeNative(l.document, view) == a);
    CHECK_EQ(l.document.assets.size(), 2u);
}
TEST(native_refuses_damage) {
    Bytes a = writeNative(sampleDocument());
    for (std::size_t i = 0; i < a.size(); i += 97) { Bytes b = a; b[i] ^= 0x55; readNative(b); }
    for (std::size_t n = 0; n < a.size(); n += 301) CHECK(readNative(Bytes(a.begin(), a.begin() + std::ptrdiff_t(n))).error != Err::ok);
}
TEST(fragment_round_trip) {
    Document d = sampleDocument();
    Bytes f = writeFragment(d, d.sections[0]->stories[0]);
    Document e = Document::blank();
    auto r = readFragment(f, e);
    CHECK(bool(r));
    CHECK(Flat(r.value).text({0, 1 << 30}) == Flat(d.sections[0]->stories[0]).text({0, 1 << 30}));
    CHECK_EQ(e.assets.size(), 2u);
}
TEST(document_in_a_picture) {
    Document d = sampleDocument();
    Pixels px{1, 1, {0, 0, 0, 255}};
    Bytes png = encodePixels(px.bgra.data(), 1, 1, 4, 1).value, doc = writeNative(d), both = embedInPng(png, doc);
    CHECK(documentInPng(both) == doc);
    CHECK(documentInPng(png).empty());
    CHECK_EQ(pictureInfo(both).mime, std::string("image/png"));
}
TEST(plain_text) {
    Report r;
    Loaded l = readText({'a', 0xE9, '\r', '\n', 'b'}, Format::text1252, {});
    CHECK_EQ(toUtf8(Flat(l.document, {}).text({0, 99})), std::string("aé\rb"));
    Bytes b = writeText(l.document, Format::textMac, {}, r);
    CHECK((b == Bytes{'a', 0x8E, '\r', 'b'}));
    b = writeText(sampleDocument(), Format::text8, {}, r);
    CHECK(std::string(b.begin(), b.end()).find("r0c0") != std::string::npos);
}
