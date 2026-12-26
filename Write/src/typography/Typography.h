// Shaped text: glyphs with their advances in points at 100%, unhinted, so that zoom and printers never move a line
// break (LAY-1). No Skia types here; layout works on clusters only.
#pragma once
#include "core/Edit.h"
#include <unordered_map>

namespace wr {

struct Look {                                     // the character formatting of a run, resolved
    std::string font, east, complex, language;
    double size = 12, spacing = 0;
    bool bold = false, italic = false, shadow = false, strike = false, kerning = true, ligatures = true;
    std::int32_t underline = 0, script = 0, caps = 0, emphasis = 0, orientation = 0, tate = 0;
    std::int32_t color = -1, back = -1, highlight = -1, strikeColor = -1, underlineColor = -1, shadowColor = -1;
    double alpha = 1;
    double drawnSize() const { return script ? size * 0.65 : size; }
    double raise() const { return script == 1 ? size * 0.35 : script == 2 ? -size * 0.15 : 0; }
    bool operator==(const Look&) const = default;
};
Look lookOf(const Props& effective);
std::string languageTagOf(std::int32_t lcid);     // "ja-JP" for 1041
std::vector<std::pair<std::int32_t, std::string>> knownLanguages();         // LCID and tag, each tag once
std::int32_t lcidOf(const std::string& tag);      // 0: unknown

struct Face;                                      // a typeface at a size
struct GlyphRun {
    std::shared_ptr<const Face> face;
    std::vector<std::uint16_t> glyphs;
    std::vector<float> x, y;                      // from the start of the glyph's cluster, on the baseline
    std::int32_t look = 0;                        // index in Shaped::looks
    std::uint8_t level = 0;                       // bidi
    bool upright = false;                         // in vertical text: not turned with the line
    double ascent = 0, descent = 0;               // positive both
};
struct Cluster {
    enum Kind : std::uint8_t { text, space, tab, picture, lineBreak, pageBreak, columnBreak, softHyphen, hidden } kind = text;
    std::uint8_t level = 0;
    bool breakAfter : 1 = false;                  // a line may end here
    bool ideograph : 1 = false;                   // justified text may widen the gap after it
    bool tate : 1 = false;                        // digits set across a vertical line; run is an index in Shaped::insides
    bool decimal : 1 = false;                     // the decimal separator
    bool hyphenAfter : 1 = false;                 // a word may be divided here
    std::uint16_t length = 1, look = 0;           // look: index in Shaped::looks
    std::int16_t object = -1;                     // index in Paragraph::objects
    std::uint16_t glyphs = 0;
    std::int32_t from = 0;                        // in the paragraph's text; the clusters of a reference share a position
    std::int32_t run = -1, glyph = 0;
    float advance = 0;
};
struct RubyGroup { std::int32_t first = 0, last = 0; std::shared_ptr<const struct Shaped> text; std::int32_t align = 0; };          // clusters
struct Shaped {
    std::vector<Look> looks;
    std::vector<GlyphRun> runs;
    std::vector<Cluster> clusters;                // in logical order
    std::vector<RubyGroup> ruby;
    std::vector<std::shared_ptr<const Shaped>> insides;
    std::unordered_map<std::int32_t, std::u16string> values;                    // what the clusters of a reference show, for the text in a PDF
    std::u16string text;                          // of shapeText
    std::int32_t length = 0;                      // of the paragraph's text
    bool rtl = false;                             // the paragraph's direction
    double ascent = 0, descent = 0;               // of an empty line, or the tallest look
    double width() const { double w = 0; for (const Cluster& c : clusters) w += c.advance; return w; }
};
using ShapedPtr = std::shared_ptr<const Shaped>;

struct ShapeOptions {
    bool vertical = false, references = false, strict = true, hyphenate = false;
    char16_t decimal = u'.';
    // What a page number, page count, footnote mark or table of contents shows now.
    std::function<std::string(const Object&)> value;
};
std::string shownText(const Document&, const Object&, const ShapeOptions&);          // "" for pictures and invisible code
ShapedPtr shape(const Document&, const Paragraph&, const ShapeOptions&);
ShapedPtr shapeText(const std::u16string&, const Look&, bool vertical = false);       // one look: ruby, bullets, headings of the editor
// Automatic tate-chu-yoko takes 2 to 4 half-width digits that are not part of a longer half-width word, such as
// "12.5" or "10:30". The length of the number that starts at `at`, or 0.
std::size_t shortNumber(std::u16string_view, std::size_t at);
// Some short number in these blocks stands across the line only because of that: formats that lack it report it.
bool usesAutomaticTate(const Document&, const Blocks&);
// Where a word may be divided: how many characters come before. Lower case; empty without patterns for the language.
std::vector<std::int32_t> hyphenPoints(std::u16string_view word, const std::string& language);
double hyphenWidth(const Shaped&, std::int32_t look, ShapedPtr* glyphs = nullptr);

std::vector<std::string> fontFamilies();          // sorted
bool fontInstalled(const std::string&);
std::string substituteFor(const std::string&);    // the family used in its place
void installTypography();                         // ICU for TextBreaks and, on Windows, its data. Idempotent
bool setIcuData(const void*);
enum class Case { lower, upper, title, toggle };
std::u16string withCase(std::u16string_view, Case);              // simple mappings: the length stays
std::u16string foldText(std::u16string_view, bool matchCase);     // what is canonically equivalent becomes equal, case too unless it matters
std::string numberText(std::int32_t n, std::int32_t format);      // 0 decimal, 1 a, 2 A, 3 i, 4 I, 5 Japanese

}  // namespace wr
