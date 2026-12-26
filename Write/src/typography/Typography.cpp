#include "Fonts.h"
#include "core/Text.h"

#include "include/core/SkFontMetrics.h"
#include "modules/skshaper/include/SkShaper.h"
#include "modules/skshaper/include/SkShaper_harfbuzz.h"
#include "modules/skshaper/include/SkShaper_skunicode.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#if defined(__APPLE__)
#include "include/ports/SkFontMgr_mac_ct.h"
#elif defined(_WIN32)
#include "include/ports/SkTypeface_win.h"
#else
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#endif
#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace wr {
namespace {

std::recursive_mutex& textMutex() { static auto* m = new std::recursive_mutex; return *m; }      // typeface caches and the shaper are shared
const char* fallbackFamily() {
#if defined(_WIN32)
    return "Arial";
#elif defined(__APPLE__)
    return "Helvetica";
#else
    return "DejaVu Sans";
#endif
}
sk_sp<SkUnicode> unicode() { static auto* u = new sk_sp<SkUnicode>(SkUnicodes::ICU::Make()); return *u; }

bool ideographic(char32_t c) { return (c >= 0x2E80 && c <= 0x30FF) || (c >= 0x3100 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x3FFFF); }
bool complexScript(char32_t c) { return (c >= 0x590 && c <= 0x8FF) || (c >= 0x900 && c <= 0xDFF) || (c >= 0xE00 && c <= 0xEFF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF); }
// UAX #50, coarse: what stands upright in vertical text. The font turns brackets, dashes and small kana by itself.
bool standsUpright(char32_t c) {
    if (c >= 0xFF61 && c <= 0xFFDC) return false;                                // half-width kana
    return ideographic(c) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x2460 && c <= 0x24FF) || (c >= 0x2500 && c <= 0x27BF) || c == 0xA9 || c == 0xAE || c == 0x2121 || c == 0x2030 || c == 0x203B || c >= 0x1F000 ||
           (c >= 0xFE10 && c <= 0xFE4F);
}

struct ICU final : TextBreaks {
    std::vector<std::int32_t> run(const std::u16string& s, SkUnicode::BreakType type, const char* locale) {
        std::lock_guard g(textMutex());
        std::vector<std::int32_t> v;
        auto it = unicode()->makeBreakIterator(locale, type);
        if (it && it->setText(s.data(), int(s.size()))) for (int p = it->first();; p = it->next()) { if (v.empty() || p > v.back()) v.push_back(p); if (it->isDone() || p >= int(s.size())) break; }
        if (v.empty()) v.push_back(0);
        if (v.back() != std::int32_t(s.size())) v.push_back(std::int32_t(s.size()));
        return v;
    }
    std::vector<std::int32_t> graphemes(const std::u16string& s) override {
        if (s != last_) { v_ = run(s, SkUnicode::BreakType::kGraphemes, "en"); last_ = s; }
        return v_;
    }
    std::vector<std::int32_t> words(const std::u16string& s, const std::string& language) override { return run(s, SkUnicode::BreakType::kWords, language.empty() ? "en" : language.c_str()); }
    std::u16string last_;
    std::vector<std::int32_t> v_{0};
};

}  // namespace

sk_sp<SkFontMgr> fontManager() {
#if defined(__APPLE__)
    static auto* m = new sk_sp<SkFontMgr>(SkFontMgr_New_CoreText(nullptr));
#elif defined(_WIN32)
    static auto* m = new sk_sp<SkFontMgr>(SkFontMgr_New_DirectWrite());
#else
    static auto* m = new sk_sp<SkFontMgr>(SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType()));
#endif
    return *m;
}
std::vector<std::string> fontFamilies() {
    static const auto* all = [] {
        auto* v = new std::vector<std::string>;
        auto m = fontManager();
        for (int i = 0; i < m->countFamilies(); ++i) { SkString s; m->getFamilyName(i, &s); if (s.size() && s.c_str()[0] != '.' && s.c_str()[0] != '@') v->push_back(s.c_str()); }
        std::sort(v->begin(), v->end(), [](const std::string& a, const std::string& b) { std::string x = lower(a), y = lower(b); return x != y ? x < y : a < b; });
        v->erase(std::unique(v->begin(), v->end()), v->end());
        return v;
    }();
    return *all;
}
bool fontInstalled(const std::string& f) {
    if (f.empty()) return false;
    std::lock_guard g(textMutex());
    static auto* known = new std::unordered_map<std::string, bool>;
    auto [i, isNew] = known->try_emplace(lower(f), false);
    if (isNew) { auto s = fontManager()->matchFamily(f.c_str()); i->second = s && s->count() > 0; }
    return i->second;
}
std::string substituteFor(const std::string& f) {
    if (fontInstalled(f)) return f;
    std::string n = lower(f);
    auto has = [&](const char* s) { return n.find(s) != std::string::npos; };
    auto first = [](std::initializer_list<const char*> l) { for (const char* s : l) if (fontInstalled(s)) return std::string(s); return std::string(fallbackFamily()); };
    if (has("mincho") || has("\xE6\x98\x8E\xE6\x9C\x9D") || has("ryumin")) return first({"Hiragino Mincho ProN", "Yu Mincho", "MS Mincho", "Noto Serif CJK JP"});
    // Names as Japanese systems write them, such as ヒラギノ角ゴ ProN W3 in files from Pages.
    if (has("maru gothic") || has("\xE4\xB8\xB8\xE3\x82\xB4")) return first({"Hiragino Maru Gothic ProN", "Hiragino Sans", "Yu Gothic", "Meiryo", "MS Gothic", "Noto Sans CJK JP"});
    if (has("\xE8\xA7\x92\xE3\x82\xB4") || has("\xE3\x83\x92\xE3\x83\xA9\xE3\x82\xAE\xE3\x83\x8E") || has("\xE3\x83\xA1\xE3\x82\xA4\xE3\x83\xAA\xE3\x82\xAA") || has("gothic") || has("\xE3\x82\xB4\xE3\x82\xB7\xE3\x83\x83\xE3\x82\xAF") || has("osaka") || has("meiryo") || has("hiragino")) return first({"Hiragino Sans", "Yu Gothic", "Meiryo", "MS Gothic", "Noto Sans CJK JP"});
    if (has("times") || has("palatino") || has("garamond") || has("cambria") || has("georgia") || has("serif")) return first({"Times New Roman", "Times", "DejaVu Serif"});
    if (has("courier") || has("consolas") || has("monaco") || has("mono")) return first({"Courier New", "Menlo", "DejaVu Sans Mono"});
    return first({"Arial", "Helvetica", "DejaVu Sans"});
}
static sk_sp<SkTypeface> typeface(const std::string& family, bool bold, bool italic) {
    static auto* cache = new std::unordered_map<std::string, sk_sp<SkTypeface>>;
    std::string key = family + (bold ? "\1" : "\2") + (italic ? "\1" : "\2");
    auto [i, isNew] = cache->try_emplace(key);
    if (isNew) {
        SkFontStyle style(bold ? SkFontStyle::kBold_Weight : SkFontStyle::kNormal_Weight, SkFontStyle::kNormal_Width, italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
        i->second = fontManager()->matchFamilyStyle(substituteFor(family).c_str(), style);
        if (!i->second) i->second = fontManager()->legacyMakeTypeface(nullptr, style);
    }
    return i->second;
}
static SkFont fontFor(sk_sp<SkTypeface> t, double size, bool bold, bool italic) {
    SkFont f(std::move(t), SkScalar(size));
    f.setSubpixel(true);
    f.setHinting(SkFontHinting::kNone);
    f.setLinearMetrics(true);
    f.setEdging(SkFont::Edging::kAntiAlias);
    if (f.getTypeface()) {                        // faces that the family lacks
        if (bold && f.getTypeface()->fontStyle().weight() < SkFontStyle::kSemiBold_Weight) f.setEmbolden(true);
        if (italic && f.getTypeface()->fontStyle().slant() == SkFontStyle::kUpright_Slant) f.setSkewX(-0.25f);
    }
    return f;
}

Look lookOf(const Props& p) {
    Look k;
    k.font = p.text(prop::font); k.east = p.text(prop::fontEast); k.complex = p.text(prop::fontComplex); k.language = p.text(prop::languageTag);
    if (k.font.empty()) k.font = "Arial";
    auto on = [&](int id) { return p.get(id) != 0; };
    auto i = [&](int id) { return std::int32_t(p.get(id)); };
    k.size = p.get(prop::size); k.spacing = p.get(prop::spacing);
    k.bold = on(prop::bold); k.italic = on(prop::italic); k.shadow = on(prop::shadow); k.strike = on(prop::strike); k.kerning = on(prop::kerning); k.ligatures = on(prop::ligatures);
    k.underline = i(prop::underline); k.script = i(prop::script); k.caps = i(prop::caps); k.emphasis = i(prop::emphasis); k.orientation = i(prop::orientation); k.tate = i(prop::tateChuYoko);
    k.color = i(prop::color); k.back = i(prop::backColor); k.highlight = i(prop::highlight); k.strikeColor = i(prop::strikeColor); k.underlineColor = i(prop::underlineColor); k.shadowColor = i(prop::shadowColor);
    k.alpha = p.get(prop::colorAlpha);
    return k;
}

namespace { struct Lang { std::int32_t id; const char* tag; }; }
static const Lang kLanguages[] = {{1033, "en-US"}, {2057, "en-GB"}, {3081, "en-AU"}, {4105, "en-CA"}, {1041, "ja-JP"}, {1036, "fr-FR"}, {3084, "fr-CA"}, {2060, "fr-BE"}, {4108, "fr-CH"}, {1031, "de-DE"}, {2055, "de-CH"}, {3079, "de-AT"},
    {1034, "es-ES"}, {3082, "es-ES"}, {2058, "es-MX"}, {1040, "it-IT"}, {1043, "nl-NL"}, {2067, "nl-BE"}, {2070, "pt-PT"}, {1046, "pt-BR"}, {1053, "sv-SE"}, {1030, "da-DK"}, {1044, "nb-NO"}, {2068, "nn-NO"}, {1035, "fi-FI"}, {1045, "pl-PL"},
    {1029, "cs-CZ"}, {1038, "hu-HU"}, {1049, "ru-RU"}, {1055, "tr-TR"}, {1032, "el-GR"}, {1042, "ko-KR"}, {2052, "zh-CN"}, {1028, "zh-TW"}, {1025, "ar-SA"}, {1037, "he-IL"}, {1027, "ca-ES"}, {1054, "th-TH"}};
std::string languageTagOf(std::int32_t id) { for (const Lang& l : kLanguages) if (l.id == id) return l.tag; return "en-US"; }
std::vector<std::pair<std::int32_t, std::string>> knownLanguages() {
    std::vector<std::pair<std::int32_t, std::string>> v;
    for (const Lang& l : kLanguages) if (l.id != 3082) v.push_back({l.id, l.tag});                                  // 3082 is the other number of es-ES
    return v;
}
std::int32_t lcidOf(const std::string& tag) {
    for (const Lang& l : kLanguages) if (sameName(l.tag, tag)) return l.id;
    for (const Lang& l : kLanguages) if (tag.size() >= 2 && lower(tag.substr(0, 2)) == std::string(l.tag, 2)) return l.id;
    return 0;
}
std::string numberText(std::int32_t n, std::int32_t format) {
    if (format == 5 && n >= 0 && n < 10000) {
        static const char* digit[] = {"\xE3\x80\x87", "\xE4\xB8\x80", "\xE4\xBA\x8C", "\xE4\xB8\x89", "\xE5\x9B\x9B", "\xE4\xBA\x94", "\xE5\x85\xAD", "\xE4\xB8\x83", "\xE5\x85\xAB", "\xE4\xB9\x9D"};
        static const char* unit[] = {"", "\xE5\x8D\x81", "\xE7\x99\xBE", "\xE5\x8D\x83"};
        if (!n) return digit[0];
        std::string s;
        for (int p = 3, d = 1000; p >= 0; --p, d /= 10) if (int k = n / d % 10; k) { if (k > 1 || !p) s += digit[k]; s += unit[p]; }
        return s;
    }
    if (n > 0 && (format == 1 || format == 2)) return std::string(std::size_t((n - 1) / 26 + 1), char((format == 1 ? 'a' : 'A') + (n - 1) % 26));
    if (n > 0 && n < 4000 && (format == 3 || format == 4)) {
        static const std::pair<int, const char*> r[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"}, {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
        std::string s;
        for (auto& [v, t] : r) while (n >= v) { s += t; n -= v; }
        if (format == 4) for (char& c : s) c = char(c - 32);
        return s;
    }
    return std::to_string(n);
}

// ---- shaping ---------------------------------------------------------------------------------------------------------------

namespace {

struct Unit { char16_t c; std::int32_t from; std::int32_t look; Cluster::Kind kind; std::int32_t object; };      // of the text that is shown

class Collector final : public SkShaper::RunHandler {
public:
    struct Part { SkFont font; std::vector<SkGlyphID> glyphs; std::vector<SkPoint> positions, offsets; std::vector<std::uint32_t> clusters; std::uint8_t level = 0; float advance = 0; };
    std::vector<Part> parts;
    void beginLine() override {}
    void runInfo(const RunInfo&) override {}
    void commitRunInfo() override {}
    Buffer runBuffer(const RunInfo& i) override {
        Part p;
        p.font = i.fFont;
        p.level = i.fBidiLevel;
        p.advance = i.fAdvance.x();
        p.glyphs.resize(i.glyphCount); p.positions.resize(i.glyphCount); p.offsets.resize(i.glyphCount); p.clusters.resize(i.glyphCount);
        parts.push_back(std::move(p));
        Part& q = parts.back();
        return {q.glyphs.data(), q.positions.data(), q.offsets.data(), q.clusters.data(), {0, 0}};
    }
    void commitRunBuffer(const RunInfo&) override {}
    void commitLine() override {}
};

struct Piece { std::string utf8; std::vector<std::int32_t> unit; };               // unit: for each byte, and one past the end
Piece piece(const std::vector<Unit>& u, std::size_t a, std::size_t b) {
    Piece p;
    for (std::size_t i = a; i < b; ++i) {
        std::uint32_t c = u[i].c;
        std::size_t at = i;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < b) { c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1].c - 0xDC00u); ++i; }
        appendUtf8(p.utf8, c);
        p.unit.resize(p.utf8.size(), std::int32_t(at));
    }
    p.unit.push_back(std::int32_t(b));
    return p;
}

}  // namespace

static void shapeSpan(Shaped& out, const std::vector<Unit>& u, std::size_t a, std::size_t b, std::uint8_t level, bool upright, const std::string& family, double scale) {
    static auto* shaper = new std::unique_ptr<SkShaper>(SkShapers::HB::ShapeDontWrapOrReorder(unicode(), fontManager()));
    const std::int32_t lookIndex = u[a].look;
    const Look& k = out.looks[std::size_t(lookIndex)];
    Piece p = piece(u, a, b);
    const char* s = p.utf8.data();
    const std::size_t n = p.utf8.size();
    SkFont font = fontFor(typeface(family, k.bold, k.italic), k.drawnSize() * scale, k.bold, k.italic);
    std::string language = k.language.empty() ? "und" : k.language;
    SkShaper::TrivialLanguageRunIterator lang(language.c_str(), n);
    SkFontStyle style(k.bold ? SkFontStyle::kBold_Weight : SkFontStyle::kNormal_Weight, SkFontStyle::kNormal_Width, k.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
    auto fonts = SkShaper::MakeFontMgrRunIterator(s, n, font, fontManager(), fallbackFamily(), style, &lang);
    SkShaper::TrivialBiDiRunIterator bidi(level, n);
    auto scripts = SkShapers::HB::ScriptRunIterator(s, n);
    std::vector<SkShaper::Feature> features;
    auto feature = [&](SkFourByteTag tag, std::uint32_t v) { features.push_back({tag, v, 0, n}); };
    if (upright) { feature(SkSetFourByteTag('v', 'e', 'r', 't'), 1); }
    if (!k.kerning) feature(SkSetFourByteTag('k', 'e', 'r', 'n'), 0);
    if (!k.ligatures || k.spacing != 0) { feature(SkSetFourByteTag('l', 'i', 'g', 'a'), 0); feature(SkSetFourByteTag('c', 'l', 'i', 'g'), 0); }
    Collector c;
    SkShaper::TrivialLanguageRunIterator lang2(language.c_str(), n);
    (*shaper)->shape(s, n, *fonts, bidi, *scripts, lang2, features.data(), features.size(), 1e9f, &c);
    std::vector<Cluster> found;
    for (auto& part : c.parts) {
        if (part.glyphs.empty()) continue;
        GlyphRun r;
        r.look = lookIndex;
        r.level = part.level;
        r.upright = upright;
        SkFont f = part.font;
        if (f.getTypeface() != font.getTypeface()) f = fontFor(sk_ref_sp(f.getTypeface()), k.drawnSize() * scale, false, k.italic);        // fallback keeps the size
        SkFontMetrics m;
        f.getMetrics(&m);
        r.ascent = std::max(0.0f, -m.fAscent);
        r.descent = std::max(0.0f, m.fDescent);
        if (f.isEmbolden()) f.setEmbolden(f.getTypeface()->fontStyle().weight() < SkFontStyle::kSemiBold_Weight);
        r.face = std::make_shared<const Face>(Face{f});
        r.glyphs.assign(part.glyphs.begin(), part.glyphs.end());
        const std::int32_t index = std::int32_t(out.runs.size());
        const std::size_t g = part.glyphs.size();
        for (std::size_t i = 0; i < g;) {
            std::size_t j = i + 1;
            while (j < g && part.clusters[j] == part.clusters[i]) ++j;
            Cluster x;
            x.run = index;
            x.glyph = std::int32_t(i);
            x.glyphs = std::uint16_t(j - i);
            float start = part.positions[i].x(), end = j < g ? part.positions[j].x() : part.advance + part.positions[0].x();
            x.advance = end - start;
            x.level = part.level;
            x.look = std::uint16_t(lookIndex);
            x.from = std::int32_t(part.clusters[i]);                               // still a byte
            for (std::size_t q = i; q < j; ++q) { r.x.push_back(part.positions[q].x() - start + part.offsets[q].x()); r.y.push_back(part.positions[q].y() + part.offsets[q].y()); }
            found.push_back(std::move(x));
            i = j;
        }
        out.runs.push_back(std::move(r));
    }
    std::stable_sort(found.begin(), found.end(), [](const Cluster& x, const Cluster& y) { return x.from < y.from; });
    for (std::size_t i = 0; i < found.size(); ++i) {
        Cluster x = found[i];
        std::size_t first = std::size_t(p.unit[std::size_t(x.from)]), last = i + 1 < found.size() ? std::size_t(p.unit[std::size_t(found[i + 1].from)]) : b;
        const Unit& w = u[first];
        x.from = w.from;
        x.length = std::uint16_t(std::clamp(u[last - 1].from + 1 - w.from, 1, 65535));
        x.object = std::int16_t(w.object);
        x.kind = w.c == u' ' || w.c == 0x3000 ? Cluster::space : Cluster::text;
        x.ideograph = ideographic(w.c) || (w.c >= 0xD840 && w.c < 0xD8C0);
        if (upright) x.advance = float(k.drawnSize() * scale);
        x.advance += float(k.spacing);
        if (w.object >= 0) { std::u16string& t = out.values[std::int32_t(out.clusters.size())]; for (std::size_t q = first; q < last; ++q) t += u[q].c; }
        out.clusters.push_back(std::move(x));
    }
}

static std::u16string upper(char16_t c) {
    if (c == 0xDF) return u"SS";
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return std::u16string(1, char16_t(c - 32));
    if (c == 0xFF) return u"\u0178";
    if (c >= 0x100 && c < 0x250) { SkString s = unicode()->toUpper(SkString(toUtf8(std::u16string(1, c)).c_str())); return toUtf16(s.c_str()); }
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return std::u16string(1, char16_t(c - 32));
    if (c == 0x3C2) return u"\u03A3";
    if (c >= 0x430 && c <= 0x44F) return std::u16string(1, char16_t(c - 32));
    if (c >= 0x450 && c <= 0x45F) return std::u16string(1, char16_t(c - 80));
    return std::u16string(1, c);
}
std::string shownText(const Document&, const Object& o, const ShapeOptions& s) {
    using K = Object::Kind;
    switch (o.kind) {
        case K::field: return s.references ? "\xC2\xAB[" + (o.tableName.empty() ? "Table " + std::to_string(o.table) : o.tableName) + "]" + (o.fieldName.empty() ? "Field " + std::to_string(o.field) : o.fieldName) + "\xC2\xBB" : o.cached;
        case K::expression: return s.references ? "\xC2\xAB" + o.source + "\xC2\xBB" : o.cached;
        case K::html: case K::rtf: return s.references ? "\xC2\xAB" + o.source + "\xC2\xBB" : std::string();
        case K::pageNumber: case K::pageCount: case K::footnote: case K::toc: if (s.value) return s.value(o); return o.kind == K::pageNumber || o.kind == K::pageCount ? "1" : o.cached;
        case K::dateTime: return o.cached;
        default: return {};
    }
}

static bool digit(char16_t c) { return c >= '0' && c <= '9'; }
std::size_t shortNumber(std::u16string_view t, std::size_t at) {
    auto joins = [&](std::size_t i) { return t[i] > 0x20 && t[i] < 0x7F; };
    if (at >= t.size() || (at && joins(at - 1))) return 0;
    std::size_t j = at;
    while (j < t.size() && digit(t[j])) ++j;
    return j - at >= 2 && j - at <= 4 && (j == t.size() || !joins(j)) ? j - at : 0;
}
bool usesAutomaticTate(const Document& d, const Blocks& blocks) {
    Props base = d.settings.defaults;
    for (const Entry& e : Flat(blocks).entries()) {
        const Paragraph& p = *e.paragraph;
        std::size_t at = 0;
        for (const Run& r : p.runs) {
            Props look = base;
            look.merge(*p.props).merge(*r.props);
            if (look.get(prop::tateChuYoko) == 2) for (std::size_t i = at; i < at + std::size_t(r.length); ++i) if (shortNumber(p.text, i)) return true;
            at += std::size_t(r.length);
        }
    }
    return false;
}

static ShapedPtr shapeUnits(std::shared_ptr<Shaped> out, std::vector<Unit> u, bool vertical, bool rtl, bool strict, char16_t decimal) {
    std::lock_guard g(textMutex());
    out->rtl = rtl;
    std::u16string all;
    all.reserve(u.size());
    for (const Unit& x : u) all += x.kind == Cluster::text || x.kind == Cluster::softHyphen ? x.c : x.kind == Cluster::picture ? kObject : x.kind == Cluster::tab ? u'\t' : u'\n';
    std::vector<std::uint8_t> levels(u.size(), rtl ? 1 : 0);
    bool plain = !rtl && std::all_of(all.begin(), all.end(), [](char16_t c) { return c < 0x590 || (c >= 0x2010 && c < 0xD800 && c != 0x2067) || c == kObject; });
    if (!plain && !u.empty()) if (auto it = unicode()->makeBidiIterator(reinterpret_cast<const std::uint16_t*>(all.data()), int(all.size()), rtl ? SkBidiIterator::kRTL : SkBidiIterator::kLTR)) for (std::size_t i = 0; i < u.size(); ++i) levels[i] = it->getLevelAt(int(i));
    std::vector<bool> breakAt(u.size() + 1, false);
    if (!u.empty()) {
        const Look& first = out->looks[std::size_t(u[0].look)];
        std::string locale = (first.language.empty() ? "en" : first.language) + (strict ? "@lb=strict" : "@lb=loose");
        if (auto it = unicode()->makeBreakIterator(locale.c_str(), SkUnicode::BreakType::kLines); it && it->setText(all.data(), int(all.size())))
            for (int p = it->first();; p = it->next()) { if (p >= 0 && p <= int(u.size())) breakAt[std::size_t(p)] = true; if (it->isDone() || p >= int(all.size())) break; }
    }
    auto codeAt = [&](std::size_t i) -> char32_t { char32_t c = u[i].c; if (c >= 0xD800 && c < 0xDC00 && i + 1 < u.size()) c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1].c - 0xDC00u); return c; };
    std::vector<std::size_t> firstCluster;        // for each cluster, the unit after it: found again below
    std::vector<std::size_t> endUnit;
    for (std::size_t i = 0; i < u.size();) {
        const Look& k = out->looks[std::size_t(u[i].look)];
        if (u[i].kind != Cluster::text) {
            Cluster c;
            c.kind = u[i].kind; c.from = u[i].from; c.object = std::int16_t(u[i].object); c.level = levels[i]; c.look = std::uint16_t(u[i].look);
            c.breakAfter = breakAt[i + 1] || c.kind == Cluster::softHyphen || c.kind == Cluster::tab;
            out->clusters.push_back(std::move(c));
            endUnit.push_back(++i);
            continue;
        }
        // On: the half-width run as it is. Automatic: a short number, unless the text is turned sideways on purpose.
        if (vertical && (k.tate == 1 || (k.tate == 2 && k.orientation != 2))) {
            std::size_t j = i, end = k.tate == 1 ? u.size() : i + shortNumber(all, i);
            while (j < end && u[j].kind == Cluster::text && u[j].look == u[i].look && u[j].c > 0x20 && u[j].c < 0x7F) ++j;
            if (j > i && (k.tate == 1 || j == end)) {
                std::u16string t;
                for (std::size_t q = i; q < j; ++q) t += u[q].c;
                Look across = k;
                across.tate = 0;
                across.spacing = 0;
                Cluster c;
                c.from = u[i].from; c.length = std::uint16_t(std::max(1, u[j - 1].from + 1 - u[i].from)); c.look = std::uint16_t(u[i].look); c.object = std::int16_t(u[i].object); c.tate = true;
                c.advance = float(k.drawnSize() + k.spacing);
                c.breakAfter = breakAt[j];
                c.run = std::int32_t(out->insides.size());
                out->insides.push_back(shapeText(t, across));
                out->clusters.push_back(std::move(c));
                endUnit.push_back(i = j);
                continue;
            }
        }
        char32_t c0 = codeAt(i);
        bool up = vertical && (k.orientation == 1 || (k.orientation == 0 && standsUpright(c0)));
        int slot = ideographic(c0) ? 1 : complexScript(c0) ? 2 : 0;
        std::size_t j = i;
        while (j < u.size() && u[j].kind == Cluster::text && u[j].look == u[i].look && levels[j] == levels[i] && u[j].object == u[i].object) {
            char32_t c = codeAt(j);
            bool neutral = c < 0x30 && slot != 1;
            bool joiner = (c >= 0x300 && c <= 0x36F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0x200D || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0x3099 && c <= 0x309A) || (c >= 0xE0100 && c <= 0xE01EF);
            if (j > i && !joiner) {
                if (vertical && up != (k.orientation == 1 || (k.orientation == 0 && standsUpright(c)))) break;
                if (!neutral && slot != (ideographic(c) ? 1 : complexScript(c) ? 2 : 0)) break;
                // A number after spaces starts its own span, unless it goes on a half-width text ("Windows 11").
                if (k.tate == 2 && vertical && all[j - 1] == u' ' && shortNumber(all, j)) { std::size_t q = all.find_last_not_of(u' ', j - 1); if (q == all.npos || all[q] > 0x7E) break; }
                if (k.caps == 2 && (u[j].kind != u[i].kind)) break;
            }
            j += c > 0xFFFF ? 2 : 1;
        }
        const std::string& family = slot == 1 && !k.east.empty() ? k.east : slot == 2 && !k.complex.empty() ? k.complex : k.font;
        std::size_t before = out->clusters.size();
        shapeSpan(*out, u, i, j, levels[i], up, family, 1);
        // which unit each new cluster ends at
        for (std::size_t q = before; q < out->clusters.size(); ++q) {
            std::int32_t next = q + 1 < out->clusters.size() ? out->clusters[q + 1].from : -1;
            std::size_t e = q == before ? i : endUnit.back();
            if (next < 0) e = j;
            else if (u[i].object >= 0) ++e;       // characters of a reference share their position
            else while (e < j && u[e].from < next) ++e;
            endUnit.push_back(e);
            Cluster& c = out->clusters[q];
            c.breakAfter = breakAt[e];
            std::size_t s = q == before ? i : endUnit[q - 1];
            c.decimal = s < u.size() && u[s].c == decimal;
        }
        i = j;
    }
    for (const GlyphRun& r : out->runs) {
        const Look& k = out->looks[std::size_t(r.look)];
        double lift = k.raise();
        out->ascent = std::max(out->ascent, r.ascent + lift);
        out->descent = std::max(out->descent, r.descent - lift);
    }
    if (out->runs.empty() && !out->looks.empty()) {
        const Look& k = out->looks[0];
        SkFontMetrics m;
        fontFor(typeface(k.font, k.bold, k.italic), k.drawnSize(), false, false).getMetrics(&m);
        out->ascent = -m.fAscent;
        out->descent = m.fDescent;
    }
    return out;
}

// Divides the words of the text itself. Not: what has a soft hyphen, a number or a sign of an address in it, and capitals alone.
static void markHyphens(Shaped& s, const std::u16string& text) {
    auto letter = [](char16_t c) { return c != '\'' && c != '_' && !(c >= '0' && c <= '9') && c < 0x2000 && wordCharacter(c); };
    auto& c = s.clusters;
    for (std::size_t i = 0; i < c.size();) {
        auto good = [&](std::size_t k) {
            if (c[k].kind != Cluster::text || c[k].object >= 0 || c[k].tate || c[k].look != c[i].look) return false;
            for (std::int32_t q = c[k].from; q < c[k].from + c[k].length; ++q) if (std::size_t(q) >= text.size() || !letter(text[std::size_t(q)])) return false;
            return true;
        };
        if (!good(i)) { ++i; continue; }
        std::size_t e = i + 1;
        while (e < c.size() && good(e)) ++e;
        const std::int32_t first = c[i].from, last = c[e - 1].from + c[e - 1].length;
        auto odd = [&](std::int32_t at) { if (at < 0 || std::size_t(at) >= text.size()) return false; char16_t x = text[std::size_t(at)]; return x == kSoftHyphen || x == '_' || x == '@' || x == '/' || x == '\\' || (x < 0x80 && x >= '0' && x <= '9') || letter(x); };
        const std::u16string word = text.substr(std::size_t(first), std::size_t(last - first)), low = withCase(word, Case::lower);
        bool capitals = low != word && withCase(word, Case::upper) == word;
        if (word.size() >= 5 && !capitals && !odd(first - 1) && !odd(last)) {
            std::size_t k = i;
            for (std::int32_t p : hyphenPoints(low, s.looks[c[i].look].language)) {
                while (k < e && c[k].from + c[k].length < first + p) ++k;
                if (k + 1 < e && c[k].from + c[k].length == first + p) c[k].hyphenAfter = true;           // not inside a ligature
            }
        }
        i = e;
    }
}
ShapedPtr shape(const Document& d, const Paragraph& p, const ShapeOptions& s) {
    auto out = std::make_shared<Shaped>();
    out->length = p.length();
    Props base = d.settings.defaults;
    base.merge(*p.props);
    std::vector<Unit> u;
    std::vector<std::pair<std::pair<std::int32_t, std::int32_t>, std::shared_ptr<const Ruby>>> ruby;
    std::int32_t at = 0, object = -1;
    auto lookIndex = [&](const Look& k) { for (std::size_t i = 0; i < out->looks.size(); ++i) if (out->looks[i] == k) return std::int32_t(i); out->looks.push_back(k); return std::int32_t(out->looks.size()) - 1; };
    for (const Run& r : p.runs) {
        Props e = base;
        e.merge(*r.props);
        Look k = lookOf(e);
        if (r.link && r.link->type != 3) {
            std::int32_t look = std::int32_t(e.get(prop::linkLook));
            if (look || !r.props->has(prop::linkLook)) { if (k.color < 0) k.color = r.link->visited || look == 2 ? d.settings.visitedColor : d.settings.linkColor; if (!k.underline) k.underline = 1; }
        }
        if (k.language.empty()) k.language = languageTagOf(d.settings.language);
        const std::int32_t look = lookIndex(k);
        std::int32_t small = -1;
        if (k.caps == 2) { Look x = k; x.size *= 0.8; x.caps = 1; small = lookIndex(x); }
        if (r.ruby && !r.ruby->text.empty() && r.length) ruby.push_back({{at, at + r.length}, r.ruby});
        for (std::int32_t i = at; i < at + r.length; ++i) {
            char16_t c = p.text[std::size_t(i)];
            auto put = [&](char16_t x, std::int32_t obj) {
                Cluster::Kind kind = x == u'\t' ? Cluster::tab : x == u'\n' || x == u'\r' ? Cluster::lineBreak : Cluster::text;
                if (k.caps && x < 0xD800) { std::u16string w = upper(x); std::int32_t l = k.caps == 2 && w != std::u16string(1, x) ? small : look; for (char16_t y : w) u.push_back({y, i, l, kind, obj}); return; }
                u.push_back({x, i, look, kind, obj});
            };
            if (c == kObject) {
                ++object;
                if (std::size_t(object) >= p.objects.size()) continue;
                const Object& o = *p.objects[std::size_t(object)];
                if (o.kind == Object::Kind::picture || (o.reference() && !s.references && !o.asset.empty())) { u.push_back({c, i, look, Cluster::picture, object}); continue; }
                std::u16string t = toUtf16(shownText(d, o, s));
                if (t.empty()) { u.push_back({c, i, look, Cluster::hidden, object}); continue; }
                std::int32_t l = look;
                if (o.kind == Object::Kind::footnote) { Look x = k; x.script = 1; l = lookIndex(x); }
                for (char16_t x : t) { put(x, object); if (l != look) u.back().look = l; }
            } else if (c == kPageBreak) u.push_back({c, i, look, Cluster::pageBreak, -1});
            else if (c == kColumnBreak) u.push_back({c, i, look, Cluster::columnBreak, -1});
            else if (c == kSoftHyphen) u.push_back({c, i, look, Cluster::softHyphen, -1});
            else put(c, -1);
        }
        at += r.length;
    }
    if (p.props->get(prop::bullet) == 0 && out->looks.empty()) lookIndex(lookOf(base));
    shapeUnits(out, std::move(u), s.vertical, p.props->get(prop::rtl) != 0, s.strict, s.decimal);
    if (s.hyphenate) markHyphens(*out, p.text);
    for (Cluster& c : out->clusters) if (c.kind == Cluster::picture && c.object >= 0) { const Object& o = *p.objects[std::size_t(c.object)]; c.advance = float(s.vertical ? o.height : o.width); }
    for (auto& [range, text] : ruby) {            // the base makes room for a longer reading
        RubyGroup g;
        g.first = g.last = -1;
        for (std::size_t i = 0; i < out->clusters.size(); ++i) if (out->clusters[i].from >= range.first && out->clusters[i].from < range.second) { if (g.first < 0) g.first = std::int32_t(i); g.last = std::int32_t(i) + 1; }
        if (g.first < 0) continue;
        Look k = out->looks[std::size_t(out->clusters[std::size_t(g.first)].look)];
        k.size = k.drawnSize() / 2;
        k.script = k.underline = k.emphasis = k.tate = 0;
        k.strike = k.shadow = false;
        k.back = k.highlight = -1;
        k.spacing = 0;
        g.text = shapeText(text->text, k, s.vertical);
        g.align = text->align;
        double w = 0;
        for (std::int32_t i = g.first; i < g.last; ++i) { w += out->clusters[std::size_t(i)].advance; if (i + 1 < g.last) out->clusters[std::size_t(i)].breakAfter = false; }
        if (double more = g.text->width() - w; more > 0) for (std::int32_t i = g.first; i < g.last; ++i) out->clusters[std::size_t(i)].advance += float(more / (g.last - g.first));
        out->ruby.push_back(std::move(g));
    }
    return out;
}
ShapedPtr shapeText(const std::u16string& t, const Look& k, bool vertical) {
    auto out = std::make_shared<Shaped>();
    out->length = std::int32_t(t.size());
    out->text = t;
    out->looks.push_back(k);
    std::vector<Unit> u;
    for (std::size_t i = 0; i < t.size(); ++i) u.push_back({t[i], std::int32_t(i), 0, t[i] == u'\t' ? Cluster::tab : t[i] == u'\n' || t[i] == u'\r' ? Cluster::lineBreak : Cluster::text, -1});
    return shapeUnits(std::move(out), std::move(u), vertical, false, true, u'.');
}
double hyphenWidth(const Shaped& s, std::int32_t look, ShapedPtr* glyphs) {
    ShapedPtr h = shapeText(u"-", s.looks[std::size_t(look)]);
    double w = h->width();
    if (glyphs) *glyphs = std::move(h);
    return w;
}
#if defined(_WIN32)
void loadIcu();                                   // Icu_win.cpp
#endif
void installTypography() {
    static std::once_flag once;
    std::call_once(once, [] {
#if defined(_WIN32)
        loadIcu();                                // RTF's code pages and case folding may come before any shaped text
#endif
        setTextBreaks(new ICU);
    });
}

}  // namespace wr
