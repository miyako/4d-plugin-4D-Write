// What the DOCX reader and writer share: an XML tree, the tables between OOXML and the model, and the 4D part.
#pragma once
#include "Formats.h"
#include "Xml.h"
#include "core/Text.h"
#include "layout/Layout.h"
#include <deque>
#include <set>
#include <string_view>

namespace wr::docx {

inline constexpr const char* kNamespace = "https://github.com/miyako/4d-plugin-4D-Write/ns/1";
struct Bad { Err e; std::string text; };          // stays inside the adapter

// ---- XML ------------------------------------------------------------------------------------------------------------------

// A whole part, read into flat arrays. Names are without prefix; the kind of namespace tells apart what would clash.
enum Space : char { plain = 0, relation = 'r', word14 = '4', math = 'm' };
class Tree;
struct El {                                       // an element, or none
    const Tree* t = nullptr;
    std::uint32_t i = 0;
    explicit operator bool() const { return t != nullptr; }
    bool operator==(const El&) const = default;
    std::string_view name() const, text() const;
    char space() const;
    bool is(std::string_view n) const { return t && !space() && name() == n; }
    El first() const, next() const;
    El child(std::string_view name, char space = plain) const;
    El find(std::string_view name) const;         // anywhere below, in document order
    std::string_view at(std::string_view name, char space = plain) const;
    bool has(std::string_view name, char space = plain) const;
    std::string_view val() const { return at("val"); }
    struct Iterator;
    Iterator begin() const, end() const;
};
struct El::Iterator { El e; El operator*() const { return e; } Iterator& operator++() { e = e.next(); return *this; } bool operator!=(const Iterator& o) const { return !(e == o.e); } };
inline El::Iterator El::begin() const { return {t ? first() : El{}}; }
inline El::Iterator El::end() const { return {}; }

class Tree {
public:
    Tree() = default;
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;
    bool parse(std::string source);               // false: not well formed. Throws Bad for a crossed limit
    El root() const { return nodes_.empty() ? El{} : El{this, 0}; }
private:
    friend struct El;
    struct Node { std::string_view name, text; std::uint32_t first = 0, next = 0, attributes = 0, count = 0; char space = plain; };
    struct Attribute { std::string_view name, value; char space = plain; };
    std::string_view decoded(std::string_view);
    std::string source_;
    std::deque<std::string> pool_;                // texts that hold entities
    std::vector<Node> nodes_;
    std::vector<Attribute> attributes_;
};

double number(std::string_view, double other = 0);
double twips(std::string_view, double other = 0);             // to points; also "2.5cm"
bool on(El);                                      // a toggle: absent value is true
std::string text(double);                         // of a number
std::string fnv(std::string_view);                // 16 digits: tells whether something is as it was

// ---- tables between the two ------------------------------------------------------------------------------------------

const char* highlightName(std::int32_t rgb);      // null: none of the sixteen
std::int32_t highlightColor(std::string_view name);           // -1: none
std::int32_t hexColor(std::string_view);          // -1: automatic
std::string colorHex(double);                     // "auto" below 0
extern const char* const kNumbering[7];           // by ListLevel::format
extern const char* const kPageNumbers[6];         // by numberFormat
struct Line { const char* name; int eighths; };
extern const Line kLines[12];                     // by borderStyle
std::string datePicture(std::int32_t date, std::int32_t time, std::int32_t language);
bool readDatePicture(std::string_view, std::int32_t& date, std::int32_t& time);     // false: only similar

bool isToggle(int id);
// What Word shows before direct formatting. Toggles of paragraph and character styles cancel each other (17.7.3).
Props styleLook(const Props& defaults, const Props* table, const Props* paragraph, const Props* character);
Props turned(Props);                              // right-to-left paragraphs: left and right change places
LayoutPtr quickLayout(const Document&, bool references, const std::function<bool()>& stop);        // to find the page of a floating picture; null when it takes too long
bool sameValue(int id, const Props&, const Props&);

// ---- the 4D part --------------------------------------------------------------------------------------------------------

// Word keeps lengths in twentieths of a point and does not know all of our properties. The writer reads its own
// output, and where that differs from the document it stores the exact values, with a mark of what is visible. The
// reader takes them over only while the visible part still has that mark (DOC-2, DOC-3).
struct Definition { Object object; std::shared_ptr<const Link> link; std::string shown; bool used = false; };         // of a content control, by tag
struct Names { std::function<std::string(const std::string&)> style, list; };                                  // from the model to what stands in the file, or back

std::string packProps(const Props&, const Names&);            // <wr:set/> elements
Props unpackProps(El, const Names&);
std::string pack(const std::vector<double>&);
std::vector<double> unpack(std::string_view, std::size_t count);                      // count values, all finite, or none
std::string attribute(const char* name, std::string_view value);
std::vector<double> sectionNumbers(const Section&);
void setSection(Section&, const std::vector<double>&);
inline constexpr std::size_t kSectionNumbers = 36;
std::string markOf(const Props&, const Names&);
std::string markOf(const Table&);
std::string markOf(const Section&);
std::string markOf(const PagePicture&);
std::string markOf(const Settings&, const Info&);
std::string markOf(const List&);
std::string markOfRuns(const Paragraph&, const Names&);
std::string markOfObjects(const Paragraph&);

// Told of each thing the reader has made. When reading, it puts back the exact values; when writing, it finds out which are needed.
class Exact {
public:
    virtual ~Exact() = default;
    virtual void paragraph(const std::string&, Paragraph&, const Names&) {}
    virtual void table(const std::string&, Table&) {}
    virtual void section(const std::string&, Section&) {}
    virtual void style(const std::string&, Style&, const Names&) {}
    virtual void list(const std::string&, List&) {}
    virtual bool keepsList(const std::string&) { return false; }                      // though no paragraph uses it
    virtual void settings(Document&, const Names&) {}
    virtual bool picture(const std::string& /*name*/, const std::string& /*anchor*/, PagePicture&) { return false; }        // true: the page is known too
};

struct Source {                                   // the parts of a package
    std::function<bool(const std::string&, Bytes&)> part;
    std::vector<std::string> names;
    std::function<std::string(const std::string&)> asset;     // the hash of a picture that is known already
};
// exact: null for a file: what its 4D part says. definitions: null: from the 4D part.
Document read(const Source&, const ReadOptions&, Report&, Exact* exact, std::map<std::string, Definition>* definitions);

}  // namespace wr::docx
