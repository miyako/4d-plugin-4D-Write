// One area: its document, selection, undo steps, view and print settings. Nothing here calls 4D or draws.
// Callers hold the mutex, except where a function says that it takes it.
#pragma once
#include "core/Edit.h"
#include "formats/Formats.h"
#include "layout/Layout.h"
#include <mutex>
#include <set>

namespace wr {

// Numbers of the language, as in contracts/.
namespace areaProp { enum { confirm = 0, savePreview, allowUndo, modified, fixedPrintSize, convertDialog, buttonTitle, windowTitle, minWidth, minHeight, saveTemplates, loadTemplates, convertByToken, zoom, allowDrag, allowDrop, spelling, timer, savedZoom,
    language = 100, appearance, saveFormat, fetch, trust, gestureZoom, dimPage, autosave, unused, previewFormat }; }
namespace docProp { enum { firstPage = 0, viewMode, rulers, frames, headers, footers, pictures, hScroll, vScroll, statusBar, menuBar, standardBar, formatBar, styleBar, bordersBar, invisibles, references, columnSeparators, differentFirst, differentSides, widow, unit, defaultTab, language,
    columns, columnSpace, binding, opposite, rightFirst, leftMargin, rightMargin, topMargin, bottomMargin, headerTop, headerBottom, footerTop, footerBottom, paperWidth, paperHeight, deadLeft, deadTop, printableWidth, printableHeight, dataSize, undoSize, hSplitter, vSplitter,
    linkColor, visitedColor, areaFrame, firstHeaderView, firstFooterView, firstTop, firstBottom, firstHeaderTop, firstHeaderBottom, firstFooterTop, firstFooterBottom, draft, columnWidth, count,
    writing = 100, fit = 102, strictKinsoku, lineGrid, pageOrder = 106, hyphenation, hanging }; }
namespace event { enum { all = -1, key = 0, doubleClick, singleClick, tripleClick, rightClick, activate, printing = 7, ruler, compute, close, drag, drop, timer,
    selectionChange = 100, contentChange, scroll, zoom, pinch, tap, longPress, linkHover, filesDropped, composition }; bool original(int); bool known(int); }

struct Search { std::u16string text, with; bool wholeWord = false, matchCase = false, wrap = true, regex = false; };
struct Selection {
    StoryRef story;
    std::int32_t anchor = 0, caret = 0;
    bool lineEnd = false;                         // the caret is at the end of a wrapped line
    std::string picture;                          // the ID of a selected page picture
    Range range() const { return {std::min(anchor, caret), std::max(anchor, caret)}; }
    bool empty() const { return anchor == caret; }
    bool operator==(const Selection&) const = default;
};
struct PrintSettings {                            // paper and orientation are those of the document
    std::string paper, printer, path;
    double scale = 100;
    std::int32_t copies = 1, source = 0, first = 1, last = -1, color = 2, destination = 1, duplex = 0, binding = 0;
    bool collate = true;
    bool operator==(const PrintSettings&) const = default;
};
struct AreaOptions {                              // area 0 holds those of areas to come
    std::array<std::int32_t, 19> original{1, 0, 1, 0, 0, 0, 0, 0, 400, 550, 0, 0, 0, 100, 1, 1, 0, 3600, 0};
    std::array<std::int32_t, 10> extended{0, 0, 0, 0, 2, 1, 0, 0, 0, 0};
    std::array<std::int32_t, 5> pack{1, 1, 1, 1, 1};                                   // WR O SET PACK OPTIONS 3 to 7: menus, rulers, frame, page view, message
    std::string buttonTitle, windowTitle, onCommand;
    std::map<std::int32_t, std::string> onEvent;
    std::int32_t get(int p) const { return p < 100 ? original[std::size_t(p)] : extended[std::size_t(p - 100)]; }
    void set(int p, std::int32_t v) { (p < 100 ? original[std::size_t(p)] : extended[std::size_t(p - 100)]) = v; }
    static bool known(int p) { return (p >= 0 && p <= 18) || (p >= 100 && p <= 109 && p != 108); }
    static bool valid(int p, std::int32_t v);
};
enum class Origin : std::uint8_t { code, record, user };         // who opened the document (15.4)

class Area {
public:
    Area(AreaId i, bool o) : id(i), offscreen(o) {}
    const AreaId id;
    const bool offscreen;
    std::mutex mutex;

    Document document = Document::blank();
    std::uint64_t version = 1;                    // counts changes of the document
    Selection selection;
    std::optional<Run> typing;                    // the look of what is typed next, when it was chosen without a selection
    AreaOptions options;
    std::array<std::int32_t, docProp::count> view = defaultView();                   // view properties, by number
    std::int32_t fit = 0;
    PrintSettings print;
    std::string name, path;                       // of the variable, and of the file last opened or saved
    Format format = Format::native;               // of that file
    Origin origin = Origin::code;
    bool allowed = false;                         // the user has let expressions run in this document
    bool readOnly = false;                        // WR TEXT ACCESS
    bool noFields = false;                        // WR O STRUCTURE ACCESS
    std::int32_t tabKind = 1;                     // what a click in the ruler makes
    bool updates = true;                          // WR UPDATE MODE
    std::function<std::int32_t(Point&)> toPage;   // from the view of a form area to a page; set by the editor
    std::uint32_t redraws = 0, scrolls = 0;       // counted up to ask the view for them
    std::int32_t panel = 0;                       // a command whose panel the editor has to open
    std::set<std::int32_t> lockedCommands;
    json::Value report;                           // of the last import or export, or null
    std::string dragSource, dropTarget;
    std::optional<std::pair<std::int32_t, std::int32_t>> dropInfo;                     // frame and position, inside a drop event
    json::Value eventInfo;                        // inside an event method, or null
    Err lastError = Err::ok;
    std::string lastErrorText;
    bool printing = false, closed = false;
    Search search;                                // of the Find panel, for Find Next and Replace Next
    std::optional<Props> ruler;                   // copied by command 701

    static std::array<std::int32_t, docProp::count> defaultView();
    void reset();                                 // an empty document, no undo
    void replaceDocument(Document);               // opened: no undo, caret at the start
    bool locked() const { return document.settings.locked || readOnly; }                // for the user

    // ---- changes and undo. One change is one step; it does nothing when the document stays as it was.
    // group: typing joins the step before it when that has the same group (not 0).
    bool change(const char* label, const std::function<void()>&, std::int32_t group = 0);
    void beginGroup() { ++nesting_; if (nesting_ == 1) open_ = snapshot("", 0); }       // several changes, one step
    void endGroup(const char* label);
    void cancelGroup();                           // as before beginGroup
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    const std::string& undoLabel() const { return undo_.back().label; }
    const std::string& redoLabel() const { return redo_.back().label; }
    bool undo();
    bool redo();
    void forgetSteps() { undo_.clear(); redo_.clear(); undoBytes_ = 0; }
    void endTyping() { group_ = 0; }
    std::size_t undoBytes() const { return undoBytes_; }

    // ---- text and selection
    const Flat& flat();                           // of the selected story
    std::int32_t length() { return flat().length(); }
    Range range() { return selection.range(); }
    void select(std::int32_t anchor, std::int32_t caret, bool lineEnd = false);          // inside the story; TXT-7
    void selectStory(const StoryRef&);            // with its caret where it was
    void afterEdit(std::int32_t caret);           // the caret after a change inside change()
    Run look();                                   // of what is typed now
    ObjectPtr selectedObject();                   // exactly one object is selected
    std::int32_t caretSection() { return sectionAt(document, selection.story, selection.caret); }
    const Section& section() { return *document.sections[std::size_t(caretSection())]; }

    // Editing operations. The caller has wrapped them in change().
    void insertText(const std::u16string&);       // replaces the selection
    void insertPieces(Fragment);
    void insert(Object);
    void removeSelection();
    void backspace(bool forward = false);
    void eraseTo(std::int32_t position);          // from the caret, or the selection
    std::int32_t wordStop(std::int32_t at, bool forward, bool ends);           // ends: forward stops after a word (macOS), not before the next one
    void setCharacters(const std::function<void(Props&)>&);
    void setParagraphs(const std::function<void(Props&)>&);
    PagePicture* pagePicture(std::int32_t number);                                    // from 1
    std::int32_t selectedPicture() const;         // its number, 0: none

    // ---- measures. Lengths in the document's unit
    double unit() const;                          // points in one
    double toUnit(double points) const { return points / unit(); }
    LayoutPtr layout();                           // of the document as it is now
    LayoutPtr currentLayout() const { return layout_; }                              // the last one, may be null or old
    void clearLayout() { layout_ = nullptr; laid_ = 0; }

private:
    struct Step { Document document; Selection selection; std::string label; std::int32_t group = 0; std::size_t cost = 0; };
    Step snapshot(const char* label, std::int32_t group) { return {document, selection, label, group, 0}; }
    void push(Step);
    void go(std::vector<Step>& from, std::vector<Step>& to);
    std::vector<Step> undo_, redo_;
    std::size_t undoBytes_ = 0;
    std::int32_t group_ = 0;
    int nesting_ = 0;
    std::optional<Step> open_;
    Flat flat_;
    StoryRef flatStory_;
    std::uint64_t flatVersion_ = 0, laid_ = 0;
    bool laidReferences_ = false;
    LayoutPtr layout_;
    std::map<std::int32_t, Selection> carets_;    // by frame
};
using AreaPtr = std::shared_ptr<Area>;

class Registry {                                  // of all areas; numbers are never used again (ARE-1)
public:
    static Registry& shared();
    AreaPtr create(bool offscreen);               // with the defaults of area 0
    AreaPtr get(AreaId);                          // null: unknown or deleted
    bool remove(AreaId);
    std::vector<AreaPtr> all();
    AreaOptions defaults();
    void setDefaults(const std::function<void(AreaOptions&)>&);
private:
    std::mutex mutex_;
    std::map<AreaId, AreaPtr> areas_;
    AreaOptions defaults_;
    AreaId next_ = 1;
};

// ---- properties, by the numbers of the language and in the units of the document (section 7.5) ------------------------------
struct Property { Err error = Err::ok; double value = 0; bool same = true; };
Property textProperty(Area&, int property);                      // of the selection; the last character decides
Err setTextProperty(Area&, int property, double value);          // one undo step
Err setFont(Area&, const std::string& name);
std::string fontOf(Area&, bool& same);
Property documentProperty(Area&, int property);
Err setDocumentProperty(Area&, int property, double value);
Property sectionProperty(Area&, std::int32_t section, int property);
Err setSectionProperty(Area&, std::int32_t section, int property, double value);
Property tableProperty(Area&, int property);
Err setTableProperty(Area&, int property, double value);
Property styleProperty(Area&, std::int32_t number, int property, bool& applied);
Err setStyleProperty(Area&, std::int32_t number, int property, double value, bool apply);
Err applyStyle(Area&, std::int32_t number);                      // assigns it and applies what it sets
Err updateStyle(Area&, std::int32_t number);                     // all text that uses it
Err deleteStyle(Area&, std::int32_t number);
double propertyToPoints(Area&, int property, double value);      // margins of paragraphs count from the edge the printer reaches (UNI-2)
double propertyFromPoints(Area&, int property, double points);
struct TableSpan { CellRef cell; std::int32_t top = 0, left = 0, bottom = 0, right = 0; };        // the cells that the selection touches
std::optional<TableSpan> selectedCells(Area&);
double textWidth(const Section&);                                // of a column of text, along the line

// ---- finding ----------------------------------------------------------------------------------------------------------------
class Regex;
class Finder {                                    // a search made ready
public:
    explicit Finder(const Search&);
    bool valid() const { return valid_; }         // false: the regular expression is wrong
    struct Hit { Range range; std::u16string with; };                                  // with: what takes its place
    std::optional<Hit> find(const std::u16string& in, std::int32_t from, bool allowEmpty = false);
    std::vector<Hit> all(const std::u16string& in, std::int32_t from = 0);             // also empty ones of a regular expression, such as ^
private:
    struct Kept;
    void prepare(const std::u16string&);
    std::optional<Hit> next(std::int32_t from, bool allowEmpty);
    Search s_;
    std::shared_ptr<Kept> kept_;
    bool valid_ = true;
};
std::optional<Range> findText(const std::u16string& in, const std::u16string& what, bool wholeWord, bool matchCase, std::int32_t from);      // canonically equivalent text is equal (TXT-10)
std::int32_t countOf(Area&, std::int32_t object);                // WR Count; -1: unknown object
bool selectKind(Area&, std::int32_t type, std::int32_t begin, std::int32_t end, Err&);           // WR SELECT
Range wordsOf(Area&, bool& space);

}  // namespace wr
