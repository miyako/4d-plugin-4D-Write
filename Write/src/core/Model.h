// The document: plain values, no 4D, Skia, interface or file-format types (ARC-1). Paragraphs, tables and sections
// are immutable and shared, so a copy of a document is cheap. Undo steps and layout snapshots are such copies.
#pragma once
#include "Props.h"
#include <array>
#include <map>
#include <variant>

namespace wr {

std::string newId(char kind);                     // stable, unique in this process (MOD-1)

struct Asset { Bytes bytes; std::string mime; double width = 0, height = 0; };     // the original bytes; size in points
using AssetPtr = std::shared_ptr<const Asset>;

struct Blocks;
struct Object {                                   // what a U+FFFC in a paragraph stands for
    enum class Kind : std::uint8_t { field, expression, pageNumber, pageCount, dateTime, html, rtf, picture, footnote, toc } kind = Kind::field;
    std::string id;
    std::int32_t table = 0, field = 0;            // field
    std::string tableName, fieldName;
    std::string source;                           // the expression, HTML or RTF code
    std::string format;                           // number format of 4D
    std::int32_t dateFormat = 0, timeFormat = 0;  // 1 to 7, 1 to 5; 0 none
    std::int32_t numberFormat = 0;                // page number: 0 decimal, 1 a, 2 A, 3 i, 4 I, 5 Japanese
    std::string cached;                           // the last value
    std::string asset;                            // picture: its hash
    double width = 0, height = 0, rotation = 0;
    std::array<double, 4> crop{};                 // top, right, bottom, left, as parts of the original
    std::string alt;
    bool lockAspect = true;
    std::shared_ptr<const Blocks> note;           // footnote
    bool operator==(const Object&) const = default;
    bool reference() const { return kind == Kind::field || kind == Kind::expression; }
};
using ObjectPtr = std::shared_ptr<const Object>;

struct Link {
    std::int32_t type = 1;                        // 0 method, 1 URL, 2 document; 3 a bookmark in this document
    std::string target;
    std::int32_t value = 0;                       // $3 of the method
    bool visited = false;
    bool operator==(const Link&) const = default;
};
struct Ruby { std::u16string text; std::int32_t align = 0; bool operator==(const Ruby&) const = default; };        // 0 centre, 1 distribute, 2 start, 3 end

struct Run {
    std::int32_t length = 0;
    PropsPtr props = share({});
    std::shared_ptr<const Link> link;             // one object for each link: neighbours stay apart
    std::shared_ptr<const Ruby> ruby;
    bool sameLook(const Run& o) const { return link == o.link && ruby == o.ruby && (props == o.props || *props == *o.props); }
};
struct Bookmark { std::string id, name; std::int32_t first = 0, last = 0; bool operator==(const Bookmark&) const = default; };

// Characters with a meaning of their own in the text of a paragraph.
inline constexpr char16_t kObject = 0xFFFC, kLineBreak = '\n', kPageBreak = '\f', kColumnBreak = 0x0E, kSoftHyphen = 0xAD;

struct Paragraph {
    std::string id;
    std::u16string text;                          // without the paragraph mark
    std::vector<Run> runs;                        // cover the text; at least one, also when it is empty (what is typed gets that look)
    std::vector<ObjectPtr> objects;               // one for each U+FFFC, in order
    std::vector<Bookmark> bookmarks;
    PropsPtr props = share({});
    std::int32_t length() const { return std::int32_t(text.size()); }
    const Run& runAt(std::int32_t at) const;      // the run of the character before a position; the first one at 0
    ObjectPtr objectAt(std::int32_t at) const;    // null: another character
};
using ParagraphPtr = std::shared_ptr<const Paragraph>;
struct Table;
using TablePtr = std::shared_ptr<const Table>;
using Block = std::variant<ParagraphPtr, TablePtr>;
struct Blocks { std::vector<Block> items; };      // a story, a cell or a footnote; never empty

struct Cell {
    std::string id;
    std::int32_t colSpan = 1, rowSpan = 1;
    bool covered = false;                         // by a cell above it; its content is an empty paragraph that has no positions
    std::int32_t vertical = 0;                    // 0 top, 1 middle, 2 bottom
    std::int32_t shading = -1, borderColor = 0;
    std::array<double, 4> margins{2, 4, 2, 4};    // top, right, bottom, left
    double border = 0.5;
    Blocks content;
};
struct Row { std::string id; double height = 0; std::int32_t rule = 0; std::vector<Cell> cells; };      // rule: 0 automatic, 1 at least, 2 exact
struct Table {
    std::string id;
    std::vector<double> columns;                  // widths, points
    std::vector<Row> rows;
    std::int32_t headerRows = 0, align = 0;
    bool splitRows = true;
    double indent = 0;
    std::string title, description, style;
};

struct PageSetup {
    double width = 595.28, height = 841.89;
    double top = 72, bottom = 72, left = 72, right = 72;     // left is inside, right is outside when pages face each other
    double headerTop = 36, headerBottom = 64, footerTop = 64, footerBottom = 36;       // from the top and from the bottom of the paper
    double binding = 0;
    bool facing = false, differentFirst = false, differentSides = false;
    double firstTop = 72, firstBottom = 72, firstHeaderTop = 36, firstHeaderBottom = 64, firstFooterTop = 64, firstFooterBottom = 36;
    std::array<double, 4> dead{};                 // margins the printer cannot reach: top, right, bottom, left
    bool operator==(const PageSetup&) const = default;
};
enum class Writing : std::uint8_t { horizontal, verticalRl, verticalLr };
enum Frame : std::int32_t { frameText = 0, frameRightHeader, frameRightFooter, frameLeftHeader, frameLeftFooter, frameFirstHeader, frameFirstFooter, frameCount };
struct Section {
    std::string id;
    PageSetup page;
    std::int32_t columns = 1;
    double columnSpace = 18;
    bool separator = false, balance = false;
    Writing writing = Writing::horizontal;
    std::int32_t start = 0;                       // how it begins: 0 next page, 1 continuous, 2 even page, 3 odd page
    std::optional<std::int32_t> firstNumber;      // unset: continues
    std::int32_t numberFormat = 0;
    double grid = 0;
    std::array<Blocks, frameCount> stories;       // [0] the body
};
using SectionPtr = std::shared_ptr<const Section>;

struct Style {
    std::string id, name, shortcut;
    bool paragraph = false, reserved = false;     // applies to paragraphs; cannot be deleted
    Props props;                                  // what is set is applied (STY-7)
    bool operator==(const Style&) const = default;
};
struct ListLevel { std::int32_t format = 0; std::u16string text = u"\u2022"; std::int32_t start = 1; double indent = 0, hanging = 18; bool operator==(const ListLevel&) const = default; };
// format: 0 bullet, 1 decimal, 2 a, 3 A, 4 i, 5 I, 6 Japanese; text: the bullet, or a pattern such as "%1.%2."
struct List { std::string id; std::vector<ListLevel> levels; bool operator==(const List&) const = default; };

struct PagePicture {
    std::string id, asset, alt;
    std::int32_t page = 1;                        // as numbered in the document; -10 every page, -11 right pages, -12 left pages
    bool behind = false;
    double x = 0, y = 0, width = 0, height = 0, rotation = 0;           // from the corner of the paper
    std::array<double, 4> crop{};
    std::int32_t mode = 3;                        // 0 cropped, 1 cropped and centred, 2 tiled, 3 stretched, 4 fitted, 5 fitted and centred
    std::int32_t wrap = 0;                        // 0 none, 1 square, 2 tight, 3 top and bottom
    bool lockAspect = true;
    bool operator==(const PagePicture&) const = default;
};

struct Info { std::string title, subject, author, company, notes; double created = 0, modified = 0; };       // local time, seconds since 1970
struct Settings {
    std::int32_t firstPage = 1, unit = 0, language = 1033;
    double defaultTab = 36;
    bool widow = true, strictKinsoku = true, hyphenation = false, hanging = false, oppositePages = false, rightFirst = true, locked = false;
    std::int32_t linkColor = 0x0563C1, visitedColor = 0x954F72, pageOrder = -1;                                  // -1: follows the writing mode
    Props defaults;                               // font and size of new documents
};
struct Document {
    Info info;
    Settings settings;
    std::vector<Style> styles;
    std::vector<List> lists;
    std::vector<std::string> fonts;               // the font table: number is index + 1 (TYP-5)
    std::map<std::string, AssetPtr> assets;       // by SHA-256 (MOD-5)
    std::vector<SectionPtr> sections;
    std::vector<PagePicture> pictures;
    std::map<std::string, Bytes> foreign;         // DOCX parts kept as they were (DOC-4)

    static Document blank();
    std::int32_t fontNumber(const std::string&);  // adds it
    std::string addAsset(AssetPtr);
    const Style* style(const std::string& id) const;
    const List* list(const std::string& id) const;
};
bool sameContent(const Document&, const Document&);          // the parts that undo must restore

// ---- stories ---------------------------------------------------------------------------------------------------------

struct StoryRef {                                 // which text positions count in
    std::int32_t frame = frameText;
    std::int32_t section = 0;                     // of a header or footer; the body runs through all sections
    std::string note;                             // the ID of a footnote's object
    bool operator==(const StoryRef&) const = default;
};
struct Path {                                     // where a paragraph is: section, block, then row, cell, block for each table
    std::int32_t section = 0;
    std::vector<std::int32_t> steps;
    bool operator==(const Path&) const = default;
};
struct Entry { ParagraphPtr paragraph; Path path; std::int32_t start = 0; };          // start: position before its first character
class Flat {                                      // the paragraphs of a story in reading order (TXT-3)
public:
    Flat() = default;
    Flat(const Document&, const StoryRef&);
    explicit Flat(const Blocks&);
    const std::vector<Entry>& entries() const& { return e_; }
    std::vector<Entry> entries() && { return std::move(e_); }                            // of a temporary, as in a range-for
    std::int32_t length() const { return length_; }
    std::size_t indexAt(std::int32_t position) const;         // the paragraph a position is in
    std::u16string text(Range, bool raw = false) const;       // CR between paragraphs; U+FFFC for objects and breaks, unless raw
private:
    void add(const Blocks&, Path);
    std::vector<Entry> e_;
    std::int32_t length_ = 0;
};
const Blocks* storyBlocks(const Document&, const StoryRef&, std::int32_t section);    // null: no such story
void setStoryBlocks(Document&, const StoryRef&, std::int32_t section, Blocks);
Blocks emptyBlocks(PropsPtr paragraph = nullptr, PropsPtr characters = nullptr);
ParagraphPtr makeParagraph(std::u16string text, PropsPtr characters = nullptr, PropsPtr paragraph = nullptr);
void normalize(Paragraph&);                       // merges equal neighbours, drops empty runs (MOD-4)
Paragraph slice(const Paragraph&, std::int32_t from, std::int32_t to);
void append(Paragraph&, const Paragraph&);        // keeps the paragraph properties of the first
Paragraph spliced(const Paragraph&, std::int32_t from, std::int32_t to, const Paragraph& in);
void eachObject(const Document&, const std::function<void(const ObjectPtr&, const StoryRef&, std::int32_t position)>&);

}  // namespace wr
