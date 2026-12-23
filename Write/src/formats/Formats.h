// Documents to and from bytes. Files, dialogs and 4D belong to the host. Input is hostile (section 18 of DESIGN.md).
#pragma once
#include "core/Json.h"
#include "core/Model.h"

namespace wr {

struct Report {                                   // what a conversion could not keep: WR Get import report (12.1)
    enum Loss { stripped, preserved, degraded, unresolvedFields, warnings };         // left out; kept though it is not shown; shown differently
    std::string source;                           // "DOCX", "RTF", "HTML", ...
    void add(Loss, const std::string& kind, int count = 1);      // kind: a short camelCase name: "comment", "lineGrid", "chart"
    void font(const std::string& requested, const std::string& used);
    void converted(const std::string& from, const std::string& to);
    bool clean() const;                           // nothing to tell
    json::Value toJson() const;
private:
    std::array<std::vector<std::pair<std::string, int>>, 5> items_;
    std::vector<std::pair<std::string, std::string>> fonts_;
    std::vector<std::pair<std::string, int>> converted_;
};
struct ReadOptions {
    std::int32_t language = 1033;
    std::function<Bytes(const std::string& url)> fetch;          // empty: nothing is fetched (LIM-5)
    std::function<bool()> stop;                   // true: give up with Err::cancelled
};
struct WriteOptions {
    bool references = false;                      // show codes instead of values
    std::int32_t pageCount = 1;
    std::function<std::string(const Object&)> value;             // for page counts, footnote marks and tables of contents
};
struct Loaded { Document document; Err error = Err::ok; std::string text; json::Value settings; };         // text: more about the error, such as the limit

enum class Format { unknown, native, nativeTemplate, docx, rtf, html, pdf, doc, text16, text8, text1252, textMac, legacy };
Format sniff(const Bytes&);                       // by content (11.2)
Format formatOf(const std::string& code, bool* known = nullptr);                    // "DOCX", " RTF  ", ...
std::string codeOf(Format);
Format formatOfExtension(const std::string& path);
std::string extensionOf(Format);                  // ".docx"

Bytes writeNative(const Document&, const json::Value& settings = {}, const Bytes& preview = {}, bool asTemplate = false);
Loaded readNative(const Bytes&);
json::Value documentToJson(const Document&);      // document.json
Bytes writeFragment(const Document&, const Blocks&);             // WR Get styled text: no style sheets
Result<Blocks> readFragment(const Bytes&, Document& into);       // adds the pictures and lists it needs

Bytes writeText(const Document&, Format, const WriteOptions&, Report&);
Bytes textOf(const std::u16string&, Format, Report&);
std::string decodeText(const Bytes&, Format = Format::unknown);  // UTF-8, by the byte order mark first
Loaded readText(const Bytes&, Format, const ReadOptions&);

Bytes writeRtf(const Document&, const WriteOptions&, Report&);
Loaded readRtf(const Bytes&, const ReadOptions&, Report&);
Bytes writeHtml(const Document&, const WriteOptions&, Report&);  // one file, pictures inside
Loaded readHtml(const Bytes&, const ReadOptions&, Report&);
Bytes writeDocx(const Document&, const WriteOptions&, Report&);
Loaded readDocx(const Bytes&, const ReadOptions&, Report&);

Loaded readAny(const Bytes&, Format forced, const ReadOptions&, Report&);           // forced: unknown reads what it is

Bytes embedInPng(const Bytes& png, const Bytes& document);       // the wrDC chunk
Bytes documentInPng(const Bytes& png);            // empty: none

// Shared by the adapters.
struct Limits { static constexpr int nesting = 256, columns = 1000, rows = 100000; static constexpr std::size_t total = std::size_t(1) << 30; };
std::string shownValue(const Object&, const WriteOptions&);      // of a reference, as text
void finish(Document&);                           // after import: every story ends in a paragraph, equal runs joined, tables tidy, fonts listed

}  // namespace wr
