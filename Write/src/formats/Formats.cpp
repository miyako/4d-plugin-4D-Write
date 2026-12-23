// What bytes are, plain text, reports, and what every adapter does at the end.
#include "Formats.h"
#include "Zip.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "typography/Typography.h"
#include <algorithm>
#include <cstring>

namespace wr {

void Report::add(Loss l, const std::string& kind, int count) {
    for (auto& i : items_[l]) if (i.first == kind) { i.second += count; return; }
    items_[l].push_back({kind, count});
}
void Report::font(const std::string& a, const std::string& b) { std::pair p{a, b}; if (std::find(fonts_.begin(), fonts_.end(), p) == fonts_.end()) fonts_.push_back(p); }
void Report::converted(const std::string& a, const std::string& b) { std::string k = a + '\n' + b; for (auto& i : converted_) if (i.first == k) { ++i.second; return; } converted_.push_back({k, 1}); }
bool Report::clean() const { for (auto& i : items_) if (!i.empty()) return false; return fonts_.empty() && converted_.empty(); }
json::Value Report::toJson() const {
    using json::Value;
    Value o = Value::object();
    o.set("source", source);
    static const char* names[] = {"stripped", "preserved", "degraded", "unresolvedFields", "warnings"};
    for (std::size_t l = 0; l < 5; ++l) { Value a = Value::array(); for (auto& [k, n] : items_[l]) { Value v = Value::object(); v.set("kind", k); v.set("count", n); a.push(std::move(v)); } o.set(names[l], std::move(a)); }
    Value a = Value::array();
    for (auto& [x, y] : fonts_) { Value v = Value::object(); v.set("requested", x); v.set("used", y); a.push(std::move(v)); }
    o.set("substitutedFonts", std::move(a));
    a = Value::array();
    for (auto& [k, n] : converted_) { Value v = Value::object(); auto cut = k.find('\n'); v.set("from", k.substr(0, cut)); v.set("to", k.substr(cut + 1)); v.set("count", n); a.push(std::move(v)); }
    o.set("convertedResources", std::move(a));
    return o;
}

// ---- which format -----------------------------------------------------------------------------------------------------------

Format sniff(const Bytes& b) {
    auto starts = [&](const char* s, std::size_t n) { return b.size() >= n && !std::memcmp(b.data(), s, n); };
    if (starts("PK\3\4", 4)) {
        ZipReader z;
        if (z.open(b) != ZipReader::Status::ok) return Format::unknown;
        if (z.has("document.json")) return Format::native;
        for (const std::string& n : z.names()) if (n == "word/document.xml" || n == "[Content_Types].xml") return Format::docx;
        return Format::unknown;
    }
    if (starts("{\\rtf", 5)) return Format::rtf;
    if (starts("%PDF-", 5)) return Format::pdf;
    if (starts("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8)) return Format::doc;
    std::string head = lower(decodeText(Bytes(b.begin(), b.begin() + std::ptrdiff_t(std::min<std::size_t>(b.size(), 2048)))));
    std::size_t i = head.find_first_not_of(" \t\r\n");
    if (i != std::string::npos) for (const char* t : {"<!doctype html", "<html", "<head", "<body", "<!--", "<p>", "<p ", "<div", "<table", "<h1", "<meta", "<span"}) if (head.compare(i, std::strlen(t), t) == 0) return Format::html;
    // The files of the original: "4WR" or "WRT" codes in the first bytes, or the resource-like header of 6.x.
    for (const char* t : {"4WR7", "4WT7", "4WR6", "4WR5", "4WRT", "7RW4", "6RW4"}) if (b.size() >= 16) for (std::size_t k = 0; k < 13; ++k) if (!std::memcmp(b.data() + k, t, 4)) return Format::legacy;
    if (starts("\xFF\xFE", 2) || starts("\xFE\xFF", 2)) return Format::text16;
    return Format::unknown;
}
struct Code { const char* code; Format format; };
static const Code kCodes[] = {{"4WWD", Format::native}, {"4WWT", Format::nativeTemplate}, {"4WR7", Format::native}, {"4WT7", Format::nativeTemplate}, {"4WR6", Format::legacy}, {"DOCX", Format::docx}, {"RTF", Format::rtf}, {"HTML", Format::html}, {"HTM3", Format::html},
    {"PDF", Format::pdf}, {"DOC8", Format::doc}, {"DOC6", Format::doc}, {"ASCU", Format::text16}, {"ASC8", Format::text8}, {"ASCW", Format::text1252}, {"ASCM", Format::textMac}, {"TEXT", Format::text8}};
Format formatOf(const std::string& code, bool* known) {
    std::string c = trim(code);
    if (known) *known = true;
    for (const Code& k : kCodes) if (sameName(k.code, c)) return k.format;
    if (known) *known = false;
    return Format::unknown;
}
std::string codeOf(Format f) {
    switch (f) {
        case Format::native: return "4WWD"; case Format::nativeTemplate: return "4WWT"; case Format::docx: return "DOCX"; case Format::rtf: return " RTF  "; case Format::html: return "HTML"; case Format::pdf: return " PDF  ";
        case Format::doc: return "DOC8"; case Format::text16: return "ASCU"; case Format::text8: return "ASC8"; case Format::text1252: return "ASCW"; case Format::textMac: return "ASCM"; case Format::legacy: return "4WR6"; default: return "";
    }
}
std::string extensionOf(Format f) {
    switch (f) {
        case Format::native: return ".4ww"; case Format::nativeTemplate: return ".4wwt"; case Format::docx: return ".docx"; case Format::rtf: return ".rtf"; case Format::html: return ".html"; case Format::pdf: return ".pdf"; case Format::doc: return ".doc";
        case Format::text16: case Format::text8: case Format::text1252: case Format::textMac: return ".txt"; default: return "";
    }
}
Format formatOfExtension(const std::string& path) {
    auto cut = path.find_last_of("./\\:");
    if (cut == std::string::npos || path[cut] != '.') return Format::unknown;
    std::string e = lower(path.substr(cut));
    if (e == ".4ww" || e == ".4w7") return Format::native;
    if (e == ".4wwt" || e == ".4wt") return Format::nativeTemplate;
    if (e == ".docx" || e == ".docm" || e == ".dotx") return Format::docx;
    if (e == ".rtf") return Format::rtf;
    if (e == ".html" || e == ".htm" || e == ".xhtml") return Format::html;
    if (e == ".pdf") return Format::pdf;
    if (e == ".doc") return Format::doc;
    if (e == ".txt" || e == ".text") return Format::text8;
    return Format::unknown;
}

// ---- text ----------------------------------------------------------------------------------------------------------------------

static const char16_t kWindows[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
static const char16_t kMac[129] = u"\u00C4\u00C5\u00C7\u00C9\u00D1\u00D6\u00DC\u00E1\u00E0\u00E2\u00E4\u00E3\u00E5\u00E7\u00E9\u00E8\u00EA\u00EB\u00ED\u00EC\u00EE\u00EF\u00F1\u00F3\u00F2\u00F4\u00F6\u00F5\u00FA\u00F9\u00FB\u00FC\u2020\u00B0\u00A2\u00A3\u00A7\u2022\u00B6\u00DF\u00AE\u00A9\u2122\u00B4\u00A8\u2260\u00C6\u00D8\u221E\u00B1\u2264\u2265\u00A5\u00B5\u2202\u2211\u220F\u03C0\u222B\u00AA\u00BA\u03A9\u00E6\u00F8\u00BF\u00A1\u00AC\u221A\u0192\u2248\u2206\u00AB\u00BB\u2026\u00A0\u00C0\u00C3\u00D5\u0152\u0153\u2013\u2014\u201C\u201D\u2018\u2019\u00F7\u25CA\u00FF\u0178\u2044\u20AC\u2039\u203A\uFB01\uFB02\u2021\u00B7\u201A\u201E\u2030\u00C2\u00CA\u00C1\u00CB\u00C8\u00CD\u00CE\u00CF\u00CC\u00D3\u00D4\uF8FF\u00D2\u00DA\u00DB\u00D9\u0131\u02C6\u02DC\u00AF\u02D8\u02D9\u02DA\u00B8\u02DD\u02DB\u02C7";
std::string decodeText(const Bytes& b, Format f) {
    auto utf16 = [&](std::size_t from, bool big) { std::u16string s; for (std::size_t i = from; i + 1 < b.size(); i += 2) s += char16_t(big ? b[i] << 8 | b[i + 1] : b[i] | b[i + 1] << 8); return toUtf8(s); };
    if (b.size() >= 2 && b[0] == 0xFF && b[1] == 0xFE) return utf16(2, false);
    if (b.size() >= 2 && b[0] == 0xFE && b[1] == 0xFF) return utf16(2, true);
    if (b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) return toUtf8(toUtf16({reinterpret_cast<const char*>(b.data()) + 3, b.size() - 3}));
    std::string_view s(reinterpret_cast<const char*>(b.data()), b.size());
    if (f == Format::text16) return utf16(0, false);
    if (f == Format::text8 || ((f == Format::unknown) && validUtf8(s))) return validUtf8(s) ? std::string(s) : decodeText(b, Format::text1252);
    std::u16string u;
    for (std::uint8_t c : b) u += c < 0x80 ? char16_t(c) : f == Format::textMac ? kMac[c - 0x80] : c < 0xA0 ? kWindows[c - 0x80] : char16_t(c);
    return toUtf8(u);
}
Bytes textOf(const std::u16string& t, Format f, Report& r) {
    Bytes b;
    if (f == Format::text16) { b = {0xFF, 0xFE}; for (char16_t c : t) { b.push_back(std::uint8_t(c)); b.push_back(std::uint8_t(c >> 8)); } return b; }
    if (f != Format::text1252 && f != Format::textMac) { std::string s = toUtf8(t); return {s.begin(), s.end()}; }
    for (std::size_t i = 0; i < t.size(); ++i) {
        char16_t c = t[i];
        int out = -1;
        if (c < 0x80) out = c;
        else if (f == Format::textMac) { for (int k = 0; k < 128; ++k) if (kMac[k] == c) out = k + 128; }
        else if (c >= 0xA0 && c < 0x100) out = c;
        else for (int k = 0; k < 32; ++k) if (kWindows[k] == c && c != 0xFFFD) out = k + 128;
        if (out < 0) { r.add(Report::degraded, "character"); out = '?'; if (c >= 0xD800 && c < 0xDC00) ++i; }
        b.push_back(std::uint8_t(out));
    }
    return b;
}
std::string shownValue(const Object& o, const WriteOptions& w) {
    using K = Object::Kind;
    if (o.kind == K::picture || o.kind == K::html || o.kind == K::rtf) return {};
    if (w.references && o.kind == K::expression) return "\xC2\xAB" + o.source + "\xC2\xBB";
    if (w.references && o.kind == K::field) return "\xC2\xAB[" + o.tableName + "]" + o.fieldName + "\xC2\xBB";
    if (o.kind == K::pageNumber || o.kind == K::pageCount || o.kind == K::footnote || o.kind == K::toc) { if (w.value) return w.value(o); if (o.kind == K::pageCount) return std::to_string(w.pageCount); if (o.kind == K::pageNumber) return "1"; }
    return o.cached;
}
Bytes writeText(const Document& d, Format f, const WriteOptions& w, Report& r) {
    std::u16string out;
    std::function<void(const Blocks&, bool)> blocks = [&](const Blocks& b, bool cell) {
        for (std::size_t n = 0; n < b.items.size(); ++n) {
            if (auto* pp = std::get_if<ParagraphPtr>(&b.items[n])) {
                const Paragraph& p = **pp;
                std::size_t k = 0;
                for (char16_t c : p.text) {
                    if (c != kObject) { if (c == kPageBreak || c == kColumnBreak) c = u'\r'; if (c != kSoftHyphen) out += c; continue; }
                    if (k < p.objects.size()) { const Object& o = *p.objects[k++]; if (o.kind == Object::Kind::picture) r.add(Report::stripped, "picture"); std::u16string s = toUtf16(shownValue(o, w)); for (char16_t& x : s) if (x == u'\n') x = u'\r'; out += s; }
                }
                if (n + 1 < b.items.size()) out += cell ? u' ' : u'\r';
            } else for (const Row& row : std::get<TablePtr>(b.items[n])->rows) {
                bool first = true;
                for (const Cell& c : row.cells) { if (!first) out += u'\t'; first = false; if (!c.covered) blocks(c.content, true); }
                out += u'\r';
            }
        }
    };
    for (std::size_t i = 0; i < d.sections.size(); ++i) { if (i) out += u'\r'; blocks(d.sections[i]->stories[0], false); }
    if (!d.pictures.empty()) r.add(Report::stripped, "picture", int(d.pictures.size()));
    return textOf(out, f, r);
}
Loaded readText(const Bytes& b, Format f, const ReadOptions& o) {
    Loaded l;
    l.document = Document::blank();
    l.document.settings.language = o.language;
    setStoryBlocks(l.document, {}, 0, fragmentOfText(toUtf16(decodeText(b, f)), Run{}, nullptr));
    finish(l.document);
    return l;
}

void finish(Document& d) {
    std::function<void(Blocks&)> tidyBlocks = [&](Blocks& b) {
        for (Block& k : b.items) {
            if (auto* p = std::get_if<ParagraphPtr>(&k)) {
                Paragraph q = **p;
                normalize(q);
                if (q.id.empty()) q.id = newId('p');
                for (const Run& r : q.runs) for (int i : {prop::font, prop::fontEast, prop::fontComplex}) if (std::string f = r.props->text(i); !f.empty()) d.fontNumber(f);
                for (ObjectPtr& o : q.objects) if (o->note || o->id.empty()) { Object x = *o; if (x.id.empty()) x.id = newId('o'); if (x.note) { Blocks n = *x.note; tidyBlocks(n); x.note = std::make_shared<const Blocks>(std::move(n)); } o = std::make_shared<const Object>(std::move(x)); }
                k = std::make_shared<const Paragraph>(std::move(q));
            } else {
                Table t = *std::get<TablePtr>(k);
                if (t.id.empty()) t.id = newId('t');
                for (Row& r : t.rows) for (Cell& c : r.cells) { if (c.id.empty()) c.id = newId('c'); tidyBlocks(c.content); }
                tidy(t);
                k = std::make_shared<const Table>(std::move(t));
            }
        }
        if (b.items.empty() || b.items.back().index() != 0) b.items.push_back(makeParagraph(u""));
    };
    if (d.sections.empty()) d.sections = Document::blank().sections;
    for (SectionPtr& s : d.sections) { auto q = std::make_shared<Section>(*s); if (q->id.empty()) q->id = newId('s'); for (Blocks& b : q->stories) tidyBlocks(b); s = std::move(q); }
}

}  // namespace wr
