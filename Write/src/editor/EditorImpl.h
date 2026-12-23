#pragma once
#include "Ui.h"
#include "core/Strings.h"
#include "core/Text.h"
#include <chrono>
#include <unordered_map>

namespace wr::ui {

struct Slot { std::int32_t page = 0; Rect part, at; };          // the part of a page that is shown, and where, in points of the document view
struct Pane { Rect rect; double x = 0, y = -16; };                // on the screen; scrolled by
struct MenuItem {
    std::int32_t command = 0;
    std::string text, shortcut;
    bool enabled = true, separator = false;
    std::int32_t on = 0, color = -2;
    std::vector<MenuItem> items;
    std::function<void()> act;                    // instead of the command
};
struct OpenMenu { std::vector<MenuItem> items; Rect rect; std::int32_t hot = -1; double scroll = 0; };
struct Panel {
    std::int32_t command = 0;
    std::string title;
    std::vector<Control> controls;                // rectangles from the top left of the panel's content
    double height = 0, scroll = 0;
    std::string message;                          // what went wrong, under the title
    LayoutPtr preview;                            // print preview
    std::int32_t page = 0;
    std::int32_t focus = -1;                      // index of a control
    std::function<void(Host&, int id)> act;       // a button, or a control whose value has changed. No lock is held
    Control* at(int id) { for (Control& c : controls) if (c.id == id) return &c; return nullptr; }
    std::string text(int id) { auto* c = at(id); return c ? c->text : std::string(); }
    bool on(int id) { auto* c = at(id); return c && c->on == 1; }
    std::int32_t choice(int id) { auto* c = at(id); return c ? c->selected : -1; }
    std::optional<double> number(int id);         // empty when it is not one
};
enum : int { panelOk = 1, panelCancel = 2, panelApply = 3 };

inline constexpr std::int32_t kPicturePanel = -12, kTablePanel = -13;       // panels without a command of the language

struct EditorImpl {
    explicit EditorImpl(AreaPtr a);
    AreaPtr area;
    std::string language = "en";
    Theme theme = Theme::of(false, false);
    bool systemDark = false, contrast = false;
    double width = 0, height = 0, scale = 1;
    using Clock = std::chrono::steady_clock;

    // ---- what is on the screen
    Rect menuBar, tools, ruler, sideRuler, canvas, status, panelBox, notice;
    std::vector<Control> chrome;                  // menus, toolbars, status bar, notice
    std::vector<OpenMenu> menus;
    std::int32_t menuOwner = 0;                   // the id of the control that a menu belongs to
    std::unique_ptr<Panel> panel;
    std::array<Pane, 4> panes;
    int paneCount = 1, activePane = 0;
    double splitX = 0, splitY = 0;                // parts of the canvas; 0: whole
    LayoutPtr layout;
    std::vector<Slot> slots;
    LayoutPtr slotsOf;
    std::int64_t slotsKey = -1;
    Rect extent;                                  // of all slots
    double zoom = 1;
    bool dirty = true, noticeClosed = false;

    // ---- input
    bool focused = false;
    std::u16string marked;
    std::int32_t markedCaret = 0;
    Range clause;                                 // being converted: the caret is hidden
    Point pointer;
    std::uint32_t held = 0;
    enum class Drag { none, select, words, paragraphs, lines, maybeText, text, picture, sizePicture, sizeObject, tab, leftMargin, indent, rightMargin, pageStart, pageEnd, column, splitX, splitY, vThumb, hThumb, field, slider, list, outline, button } drag = Drag::none;
    Point pressed;                                // where the drag began
    std::int32_t dragId = 0, dragIndex = 0, grip = 0;
    Range dragRange;                              // the first word, line or paragraph
    double dragValue = 0;
    Rect dragRect;
    std::optional<std::int32_t> dropAt;
    StoryRef dropStory;
    std::int32_t hot = 0, pressedId = 0;
    std::string tip;                              // under the pointer; shown after a while
    Clock::time_point tipSince{};
    Point tipPoint;
    bool tipOff = false, tipPainted = false, moving = false;                             // moving: a page margin has left its place
    void setTip(std::string);
    bool tipVisible() const;
    void paintTip(Pen&);
    std::string hover(const Input&);              // sets the cursor; what the tooltip says
    std::optional<double> goal;                   // where up and down want to be along the line
    std::int32_t linkUnder = -1;
    int clicks = 0;

    // ---- what has been told already
    std::uint64_t seenVersion = 0, seenWords = 0;
    Selection seenSelection;
    std::uint32_t seenScrolls = 0, seenRedraws = 0;
    Writing seenWriting = Writing::horizontal;
    std::int32_t seenZoom = 0, words = 0;
    Point seenScroll;
    bool seenComposing = false, tellActive = false, toldActive = false, active = false, tellPinch = false;
    Clock::time_point lastTimer = Clock::now(), lastBlink = Clock::now(), wordsAt{}, lastSave = Clock::now();
    std::unordered_map<const Paragraph*, std::pair<ParagraphPtr, std::vector<Range>>> spelled;
    std::set<std::string> ignoredWords;

    struct Known : Host { std::int32_t tables = 0; std::string words = "en"; std::int32_t tableCount() override { return tables; } std::string language() override { return words; } } known;       // what menus need of the host
    std::vector<std::function<void(Host&)>> todo;                                      // run without a lock
    void post(std::function<void(Host&)> f) { todo.push_back(std::move(f)); }
    void execute(std::int32_t c);                 // as chosen by the user
    std::string say(const char* key) const { return tr(language, key); }

    // ---- Editor.cpp
    void arrange();                               // rectangles, layout, slots; locked
    void updateSlots();
    Pane& pane() { return panes[std::size_t(activePane)]; }
    const Pane& pane() const { return panes[std::size_t(activePane)]; }
    Rect screen(const Pane&, const Slot&, const Rect& onPage) const;
    const Slot* slotOf(std::int32_t page) const;
    const Slot* slotAt(const Pane&, Point, Point& onPage) const;                       // the nearest one
    void clampScroll();
    void reveal();                                // the caret
    void setZoom(double percent, Point around);
    bool vertical() const { return layout && layout->pages() && layout->page(0).writing != Writing::horizontal; }
    void paint(SkCanvas&);
    void paintCanvas(Pen&, const Pane&, bool active);
    void paintOutline(Pen&);
    void paintCaret(Pen&, const Pane&);
    std::optional<Rect> caretRect(const Pane&) const;
    // What the input method has not committed yet, laid over the lines of the document from the caret on (IME-2).
    struct Composition {
        struct Part { std::int32_t from = 0, to = 0; double u = 0, v = 0; ShapedPtr shaped; };                // one line; v: below the line of the caret
        const Slot* slot = nullptr;
        PagePtr page;
        LineBox line;                             // that the caret is in
        Look look;
        std::vector<Part> parts;
        Rect cell(std::int32_t at) const;         // of a character on the page; at the end, the caret
        Rect caret(std::int32_t at) const;
    };
    std::optional<Composition> composition(const Pane&) const;
    std::optional<Rect> typingRect(const Pane&) const;                                 // the caret, in the composition when there is one
    std::int32_t nearPage(const Pane&) const;
    Writing writingAtCaret() const;               // of the line of the caret: a section or a header may differ from the first page
    PageLook look() const;
    bool outlineView() const { return area->view[docProp::viewMode] == 2; }
    struct Heading { std::int32_t position, end, level; std::string text; };
    std::vector<Heading> headings() const;
    std::array<Rect, 8> handles(const Rect&) const;
    std::optional<Rect> selectedBox(const Pane&, bool& inPage, std::int32_t& page) const;   // of a selected picture

    // ---- Input.cpp
    bool handle(const Input&);
    void down(const Input&);
    void move(const Input&);
    void up(const Input&);
    bool key(const Input&);
    void type(const std::u16string&, bool composed);
    void moveCaret(Key, std::uint32_t modifiers);
    void clickText(const Input&, const Layout::Hit&);
    void contextMenu(Point);
    std::optional<Layout::Hit> hitAt(Point, bool sameStory);
    Range wordAt(std::int32_t) const;
    Range lineAt(std::int32_t position, bool lineEnd) const;
    Range paragraphAt(std::int32_t) const;
    std::optional<std::int32_t> columnBorder(Point, CellRef&, double& width);
    std::string cursor;

    // ---- Chrome.cpp
    void buildChrome();                           // locked
    void paintChrome(Pen&);
    void paintRuler(Pen&, const Rect&, bool vertical);
    void paintScrollbars(Pen&);
    void paintMenus(Pen&);
    void openMenu(std::int32_t owner, std::vector<MenuItem>, const Rect& under);
    std::vector<MenuItem> menuFor(std::int32_t menu);
    MenuItem item(std::int32_t command);
    bool menuKey(const Input&);
    bool menuPointer(const Input&);
    void choose(MenuItem);
    bool rulerDown(const Input&);
    void rulerMove(const Input&);
    struct RulerPart { Drag kind = Drag::none; std::int32_t index = -1; double at = 0; };                            // at: from the start of the column
    RulerPart rulerPart(Point) const;
    std::string rulerTip(const RulerPart&, bool withValue) const;
    std::pair<double*, double> pageMargin(Section&, const Page&, bool end) const;                                    // the margin at that end of the ruler, and the binding that comes on top
    struct RulerScale { double origin = 0, length = 0, left = 0, indent = 0, right = 0, page = 0, from = 0, to = 0; std::int32_t index = 0; bool valid = false; };        // screen; the paragraph's in points. page: where the paper starts; from, to: its text, in points
    RulerScale rulerScale(bool vertical) const;
    double snap(double points, std::uint32_t modifiers) const;
    Rect thumb(const Pane&, bool vertical) const;

    // ---- Panels.cpp
    void openPanel(std::int32_t command);         // locked
    void closePanel() { panel.reset(); dirty = true; }
    void finishPanel(Err);                        // closes it, or says what is wrong
    bool mayRunNow() { std::lock_guard g(area->mutex); return mayRun(*area); }
    void press(Control&);
    void paintPanel(Pen&);
    bool panelPointer(const Input&);
    bool panelKey(const Input&);
    void tellPanel(int id) { post([this, id, p = panel.get()](Host& h) { if (!panel || panel.get() != p || !panel->act) return; auto act = panel->act; act(h, id); }); }
    Rect controlRect(const Control& c) const { return {panelBox.x + c.rect.x, panelBox.y + 40 + c.rect.y - (panel ? panel->scroll : 0), c.rect.width, c.rect.height}; }

    void run(Host&);
    void notify(Host&);
    void spell(Host&);
};
std::int32_t flags(std::uint32_t modifiers);      // for events

}  // namespace wr::ui
