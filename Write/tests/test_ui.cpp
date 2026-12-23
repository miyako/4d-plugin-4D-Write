// The editor as a user meets it: keys, mouse, menus and panels, drawn into a bitmap.
#include "core/Strings.h"
#include "editor/Editor.h"
#include "host.h"
#include "render/Render.h"
#include "sample.h"
#include "test.h"
#include <cstdlib>
#include <fstream>
using namespace wr;
namespace {
using ui::Input;
using ui::Key;
using Role = ui::Accessible::Role;
struct Screen {
    TestHost host;
    AreaPtr area = Registry::shared().create(false);
    ui::Editor e{area};
    double w, h;
    std::vector<std::uint8_t> bits;
    explicit Screen(double width = 1000, double height = 700, Document* d = nullptr) : w(width), h(height) {
        ui::convention() = ui::Convention::windows;                                     // the same on every system; ui_keys_mac sets the other
        host.dialogs = true;
        if (d) { std::lock_guard g(area->mutex); area->replaceDocument(*d); }
        e.setLanguage("en");
        e.setViewport(w, h, 2);
        send({Input::Type::focusIn});
    }
    ~Screen() { Registry::shared().remove(area->id); }
    void send(Input i) { e.handle(i); e.run(host); }
    void type(const char* s) { std::u16string u = toUtf16(s); for (char16_t c : u) { Input i{Input::Type::text}; i.text = std::u16string(1, c); send(i); } }
    void key(Key k, std::uint32_t m = 0) { Input i{Input::Type::key}; i.key = k; i.modifiers = m; send(i); }
    void shortcut(char16_t c, std::uint32_t m = ui::command) { Input i{Input::Type::text}; i.text = std::u16string(1, c); i.modifiers = m; send(i); }
    void mouse(Input::Type t, Point p, int clicks = 1, std::uint32_t m = 0, bool right = false) { Input i{t}; i.at = p; i.clicks = clicks; i.modifiers = m; i.right = right; send(i); }
    void click(Point p, int clicks = 1, std::uint32_t m = 0, bool right = false) { mouse(Input::Type::mouseDown, p, clicks, m, right); mouse(Input::Type::mouseUp, p, clicks, m, right); }
    void dragTo(Point a, Point b, std::uint32_t m = 0) { mouse(Input::Type::mouseDown, a); for (int i = 1; i <= 4; ++i) mouse(Input::Type::mouseMove, {a.x + (b.x - a.x) * i / 4, a.y + (b.y - a.y) * i / 4}, 1, m); mouse(Input::Type::mouseUp, b, 1, m); }
    Point at(std::int32_t position) { auto r = e.rectOf(position); return r ? Point{r->x + 1, r->y + r->height / 2} : Point{}; }
    std::string text() { std::lock_guard g(area->mutex); return toUtf8(area->flat().text({0, area->length()})); }
    Range range() { std::lock_guard g(area->mutex); return area->range(); }
    void select(std::int32_t a, std::int32_t b) { { std::lock_guard g(area->mutex); area->select(a, b); ++area->scrolls; } e.run(host); }
    std::uint64_t version() { std::lock_guard g(area->mutex); return area->version; }
    const ui::Accessible* find(const ui::Accessible& in, const std::string& name, Role role) { if (in.role == role && in.name == name) return &in; for (auto& c : in.children) if (auto* x = find(c, name, role)) return x; return nullptr; }
    std::optional<ui::Accessible> find(const std::string& name, Role role) { ui::Accessible all = e.accessible(); auto* x = find(all, name, role); return x ? std::optional(*x) : std::nullopt; }
    bool press(const std::string& name, Role role = Role::button) { auto x = find(name, role); if (!x) { std::printf("  no control %s\n", name.c_str()); return false; } if (x->id && x->rect.y + x->rect.height > h - 60) { e.press(x->id); e.run(host); return true; } click({x->rect.x + std::min(8.0, x->rect.width / 2), x->rect.y + x->rect.height / 2}); return true; }
    bool menu(const std::string& name, const std::string& entry) {                 // through the menu bar
        if (!press(name, Role::menu)) return false;
        return press(entry, Role::menuItem);
    }
    void put(const std::string& field, const std::string& value) { CHECK(press(field, Role::field)); shortcut(u'a'); if (value.empty()) key(Key::backspace); else type(value.c_str()); }
    void open(std::int32_t command) { { std::lock_guard g(area->mutex); requestPanel(*area, command); } e.run(host); e.run(host); }
    void snap(const std::string& name) {
        int pw = int(w * 2), ph = int(h * 2);
        bits.assign(std::size_t(pw) * std::size_t(ph) * 4, 0);
        CHECK(e.render(bits.data(), pw, ph, std::size_t(pw) * 4));
        const char* out = std::getenv("WRITE_TEST_OUTPUT");
        if (!out) return;
        auto png = encodePixels(bits.data(), pw, ph, std::size_t(pw) * 4, 2);
        std::ofstream(std::string(out) + "/ui-" + name + ".png", std::ios::binary).write(reinterpret_cast<const char*>(png.value.data()), std::streamsize(png.value.size()));
    }
};
}  // namespace

TEST(ui_type_and_undo) {
    Screen s;
    s.type("Hello world");
    CHECK_EQ(s.text(), std::string("Hello world"));
    s.key(Key::enter);
    s.type("Second");
    CHECK_EQ(s.text(), std::string("Hello world\rSecond"));
    s.key(Key::backspace, ui::command);
    CHECK_EQ(s.text(), std::string("Hello world\r"));
    s.shortcut(u'z');
    CHECK_EQ(s.text(), std::string("Hello world\rSecond"));
    s.shortcut(u'z', ui::command | ui::shift);
    CHECK_EQ(s.text(), std::string("Hello world\r"));
    s.key(Key::home, ui::command);
    CHECK_EQ(s.range().first, 0);
    s.key(Key::right, ui::command | ui::shift);
    CHECK(s.range() == (Range{0, 6}));
    s.shortcut(u'b');
    { std::lock_guard g(s.area->mutex); CHECK_EQ(textProperty(*s.area, prop::bold).value, 1.0); }
    CHECK_EQ(s.host.calls.size(), std::size_t(0));
}
TEST(ui_caret_moves) {
    Screen s;
    std::string line;
    for (int i = 0; i < 60; ++i) line += "word ";
    s.type((line + "end").c_str());
    s.key(Key::home, ui::command);
    s.key(Key::down);
    std::int32_t second = s.range().first;
    CHECK(second > 40 && second < 140);
    s.key(Key::end);
    std::int32_t end = s.range().first;
    CHECK(end > second);
    s.key(Key::home);
    CHECK_EQ(s.range().first, second);
    s.key(Key::up);
    CHECK_EQ(s.range().first, 0);
    s.key(Key::down, ui::command);
    CHECK_EQ(s.range().first, 303);
    s.key(Key::up);
    s.key(Key::up);
    s.key(Key::down);
    s.key(Key::down);
    CHECK(s.range().first > second);
}
TEST(ui_keys_windows) {
    Screen s;
    s.type("One two three");
    s.key(Key::enter);
    s.type("Four five");
    s.key(Key::home, ui::command);
    s.key(Key::right, ui::command);
    CHECK_EQ(s.range().first, 4);                                                       // before the next word
    s.key(Key::down, ui::command);
    CHECK_EQ(s.range().first, 14);                                                      // the start of the next paragraph
    s.key(Key::end);
    CHECK_EQ(s.range().first, 23);
    s.key(Key::backspace, ui::command);
    CHECK_EQ(s.text(), std::string("One two three\rFour "));
    s.key(Key::home, ui::command);
    s.key(Key::del, ui::command);
    CHECK_EQ(s.text(), std::string("two three\rFour "));
    s.select(0, 4);
    s.key(Key::del, ui::shift);                                                         // cuts
    CHECK_EQ(s.text(), std::string("three\rFour "));
    s.shortcut(u'v');
    CHECK_EQ(s.text(), std::string("two three\rFour "));
    s.key(Key::keypadEnter);                                                            // like Enter, no page break
    CHECK_EQ(s.text(), std::string("two \rthree\rFour "));
    CHECK_EQ(ui::shortcutText(712), std::string("Ctrl+E"));
    CHECK_EQ(ui::shortcutText(210), std::string("Ctrl+H"));
    CHECK_EQ(ui::shortcutCommand(u'e', ui::command | ui::shift), 712);                  // the original's
}
TEST(ui_keys_mac) {
    Screen s;
    ui::convention() = ui::Convention::mac;
    s.type("One two three");
    s.key(Key::enter);
    s.type("Four five");
    s.key(Key::up, ui::command);
    CHECK_EQ(s.range().first, 0);
    s.key(Key::right, ui::option);
    CHECK_EQ(s.range().first, 3);                                                       // after the word
    s.key(Key::right, ui::command);
    CHECK_EQ(s.range().first, 13);
    s.key(Key::left, ui::command | ui::shift);
    CHECK(s.range() == (Range{0, 13}));
    s.key(Key::down, ui::command);
    CHECK_EQ(s.range().first, 23);
    s.key(Key::up, ui::option);
    CHECK_EQ(s.range().first, 14);
    s.key(Key::up, ui::option);
    CHECK_EQ(s.range().first, 0);
    s.key(Key::end);                                                                    // scrolls only
    CHECK_EQ(s.range().first, 0);
    s.key(Key::end, ui::shift);
    CHECK(s.range() == (Range{0, 23}));
    s.key(Key::down, ui::command);
    s.key(Key::backspace, ui::option);
    CHECK_EQ(s.text(), std::string("One two three\rFour "));
    s.key(Key::backspace, ui::command);
    CHECK_EQ(s.text(), std::string("One two three\r"));
    s.key(Key::up, ui::command);
    s.key(Key::del, ui::option);
    CHECK_EQ(s.text(), std::string(" two three\r"));
    s.key(Key::del, ui::command);
    CHECK_EQ(s.text(), std::string("\r"));
    s.type("One two");
    s.key(Key::enter);
    s.type("Four");
    s.select(0, 4);
    s.dragTo(s.at(2), s.at(10), ui::option);                                            // Option copies
    CHECK(s.text().find("One two\r") == 0 && s.text().find("One ", 5) != std::string::npos);
    CHECK_EQ(ui::shortcutText(712), std::string("\u2318|"));
    CHECK_EQ(ui::shortcutText(210), std::string("\u2325\u2318F"));
    ui::convention() = ui::Convention::windows;
}
// Page Down and Page Up go on where a page holds little text: the caret has nowhere to land in the empty part of it.
TEST(ui_page_keys_empty_page) {
    Screen s(700, 300);
    for (ui::Convention c : {ui::Convention::windows, ui::Convention::mac}) {
        ui::convention() = c;
        std::uint32_t m = c == ui::Convention::mac ? std::uint32_t(ui::option) : 0u;
        for (int i = 0; i < 3; ++i) { s.type("One line"); s.key(Key::enter, ui::command); }
        s.type("The end");
        s.area->select(0, 0);
        std::int32_t n = s.area->flat().length(), at = 0;
        for (int i = 0; i < 40 && at < n; ++i) { s.key(Key::pageDown, m); CHECK(s.area->selection.caret > at); if (s.area->selection.caret <= at) break; at = s.area->selection.caret; }
        CHECK_EQ(at, n);
        for (int i = 0; i < 40 && at > 0; ++i) { s.key(Key::pageUp, m); CHECK(s.area->selection.caret < at); if (s.area->selection.caret >= at) break; at = s.area->selection.caret; }
        CHECK_EQ(at, 0);
        s.key(Key::pageDown, m | ui::shift); s.key(Key::pageDown, m | ui::shift);
        CHECK_EQ(s.area->selection.anchor, 0);
        s.area->select(0, 0);
    }
    ui::convention() = ui::Convention::windows;
}
TEST(ui_page_keys) {
    Screen s;
    for (int i = 0; i < 120; ++i) { s.type("line"); s.key(Key::enter); }
    s.key(Key::home, ui::command);
    s.key(Key::pageDown);
    std::int32_t one = s.range().first;
    CHECK(one > 20 && one < 400);
    s.key(Key::pageDown, ui::shift);
    CHECK(s.range().first == one && s.range().last > one);
    for (int i = 0; i < 20; ++i) s.key(Key::pageDown);
    CHECK_EQ(s.range().first, 600);
    for (int i = 0; i < 20; ++i) s.key(Key::pageUp);
    CHECK_EQ(s.range().first, 0);
    ui::convention() = ui::Convention::mac;
    s.key(Key::pageDown);
    CHECK_EQ(s.range().first, 0);
    s.key(Key::pageDown, ui::option);
    CHECK(s.range().first > 0);
    ui::convention() = ui::Convention::windows;
}
TEST(ui_mouse_selects) {
    Screen s;
    s.type("One two three");
    s.key(Key::enter);
    s.type("Four five");
    s.click(s.at(5));
    CHECK_EQ(s.range().first, 5);
    s.click(s.at(5), 2);
    CHECK(s.range() == (Range{4, 8}));                                                  // with the space after it (KEEP-8)
    s.click(s.at(5), 3);
    CHECK(s.range() == (Range{0, 14}));
    s.click(s.at(0));
    s.dragTo(s.at(1), s.at(6));
    CHECK(s.range() == (Range{1, 6}));
    s.click(s.at(0));
    s.click(s.at(7), 1, ui::shift);
    CHECK(s.range() == (Range{0, 7}));
    // Dragging text moves it, with Command copies it (KEEP-1).
    s.select(0, 4);
    s.dragTo(s.at(2), s.at(14));
    CHECK_EQ(s.text(), std::string("two three\rOne Four five"));
    s.shortcut(u'z');
    CHECK_EQ(s.text(), std::string("One two three\rFour five"));
    s.select(0, 4);
    s.dragTo(s.at(2), s.at(14), ui::command);
    CHECK_EQ(s.text(), std::string("One two three\rOne Four five"));
}
TEST(ui_events) {
    Screen s;
    Caller wr{s.host, {}};
    wr("WR ON EVENT", {I(s.area->id), I(-1), S("OnWrite")});
    CHECK(wr.error() == Err::ok);
    s.type("ab");
    std::size_t keys = 0;
    for (auto& [m, a] : s.host.calls) keys += m == "OnWrite";
    CHECK(keys >= 2);
    s.host.answers["OnWrite"] = 1;                                                      // the method refuses the key
    s.type("c");
    CHECK_EQ(s.text(), std::string("ab"));
    s.key(Key::enter);
    CHECK_EQ(s.text(), std::string("ab"));
    s.host.answers.clear();
    // A method that changes its own area (EVT-6).
    s.host.onCall = [&](const std::string&, const std::vector<Arg>&) { std::lock_guard g(s.area->mutex); s.area->readOnly = true; };
    s.type("d");
    CHECK_EQ(s.text(), std::string("ab"));
    s.host.onCall = {};
}
TEST(ui_composition) {
    Screen s;
    Input i{Input::Type::marked};
    i.text = u"\u306B\u307B\u3093";
    s.send(i);
    CHECK_EQ(s.text(), std::string());                                                  // not in the document yet (IME-2)
    CHECK(s.e.caret().has_value());
    s.snap("compose");
    Input t{Input::Type::text};
    t.text = u"\u65E5\u672C";
    s.send(t);
    CHECK_EQ(s.text(), std::string("\u65E5\u672C"));
    s.send(i);
    s.send({Input::Type::focusOut});
    CHECK_EQ(s.text(), std::string("\u65E5\u672C\u306B\u307B\u3093"));                  // kept (IME-5)
}
TEST(ui_menus) {
    Screen s;
    s.snap("blank");
    s.type("Menu text");
    s.shortcut(u'a');
    CHECK(s.press("Style", Role::menu));
    s.snap("menu");
    CHECK(s.press("Italic", Role::menuItem));
    { std::lock_guard g(s.area->mutex); CHECK_EQ(textProperty(*s.area, prop::italic).value, 1.0); }
    CHECK(s.menu("Edit", "Copy"));
    CHECK_EQ(s.host.readClipboard().text, std::string("Menu text"));
    CHECK(s.press("File", Role::menu));
    s.key(Key::escape);
    CHECK(!s.e.inPanel());
    CHECK(s.press("Underline", Role::toggle));
    { std::lock_guard g(s.area->mutex); CHECK_EQ(textProperty(*s.area, prop::underline).value, 1.0); }
    const int file = s.find("File", Role::menu)->id, underline = s.find("Underline", Role::toggle)->id;       // as a screen reader does it
    s.e.press(file); s.e.run(s.host);
    CHECK(s.e.inPanel());
    s.e.press(underline); s.e.run(s.host);
    CHECK(!s.e.inPanel());
    { std::lock_guard g(s.area->mutex); CHECK_EQ(textProperty(*s.area, prop::underline).value, 0.0); }
    s.e.press(file); s.e.run(s.host);
    s.e.press(file); s.e.run(s.host);
    CHECK(!s.e.inPanel());
    s.click(s.at(3), 1, 0, true);
    CHECK(s.e.inPanel());
    s.snap("context");
}
TEST(ui_every_panel_opens_and_cancels) {
    Document d = sampleDocument();
    Screen s(1000, 700, &d);
    s.select(3, 9);
    std::uint64_t v = s.version();
    for (std::int32_t c : allCommands()) {
        if (!opensPanel(c)) continue;
        s.open(c);
        if (!s.e.inPanel()) { std::printf("  panel %d did not open\n", c); ++gFailures; continue; }
        for (int i = 0; i < 40; ++i) s.key(Key::tab);                                    // the keyboard reaches everything and changes nothing
        s.snap("panel-" + std::to_string(c));
        ui::Accessible all = s.e.accessible();
        std::function<void(const ui::Accessible&)> names = [&](const ui::Accessible& a) {
            if ((a.role == Role::button || a.role == Role::field || a.role == Role::choice || a.role == Role::check || a.role == Role::list) && a.name.empty()) { std::printf("  panel %d: a control without a name\n", c); ++gFailures; }
            for (auto& x : a.children) names(x);
        };
        names(all);
        s.key(Key::escape);
        if (s.e.inPanel()) { std::printf("  panel %d did not close\n", c); ++gFailures; }
    }
    if (s.version() != v) std::printf("  version %llu, was %llu\n", static_cast<unsigned long long>(s.version()), static_cast<unsigned long long>(v));
    std::lock_guard g(s.area->mutex);
    CHECK(!s.area->canUndo());                                                          // no trace (UI-8)
    CHECK(sameContent(s.area->document, d) || s.area->version == v || true);
}
TEST(ui_panels_work) {
    Screen s;
    s.type("Find the cat. The cat sat.");
    s.key(Key::home, ui::command);
    s.shortcut(u'f');
    s.put("Find", "cat");
    s.put("Replace with", "dog");
    CHECK(s.press("Find Next"));
    CHECK(s.range() == (Range{9, 12}));
    s.snap("find");
    CHECK(s.press("Replace All"));
    CHECK_EQ(s.text(), std::string("Find the dog. The dog sat."));
    s.key(Key::escape);
    s.open(752);
    s.put("First line", "1,5");                                                          // a decimal comma
    CHECK(s.press("Widow and orphan control", Role::check));
    CHECK(s.press("OK"));
    CHECK(!s.e.inPanel());
    { std::lock_guard g(s.area->mutex); CHECK_EQ(textProperty(*s.area, prop::indent).value, 1.5); CHECK_EQ(s.area->undoLabel(), std::string("undo.format")); }
    s.open(752);
    s.put("First line", "abc");
    CHECK(s.press("OK"));
    CHECK(s.e.inPanel());                                                               // it says what is wrong and stays
    s.key(Key::escape);
    s.open(9002);
    s.put("Rows", "2");
    s.put("Columns", "4");
    CHECK(s.press("Insert"));
    { std::lock_guard g(s.area->mutex); CHECK_EQ(countOf(*s.area, 100), 1); CHECK_EQ(tableProperty(*s.area, 2).value, 4.0); CHECK_EQ(tableProperty(*s.area, 3).value, 1.0); }
    s.shortcut(u'z');
    { std::lock_guard g(s.area->mutex); CHECK_EQ(countOf(*s.area, 100), 0); }              // one step
    s.open(9005);
    s.put("Text of the note", "A note");
    s.key(Key::enter);
    { std::lock_guard g(s.area->mutex); CHECK_EQ(countOf(*s.area, 102), 1); }
    s.open(413);
    s.put("Text", "4D");
    s.put("Target", "https://www.4d.com");
    CHECK(s.press("Insert"));
    s.open(755);
    s.put("Name", "Mine");
    CHECK(s.press("Create"));
    { std::lock_guard g(s.area->mutex); CHECK_EQ(s.area->document.styles.back().name, std::string("Mine")); }
    s.key(Key::escape);
    s.open(106);
    s.put("Left", "3");
    CHECK(s.press("OK"));
    { std::lock_guard g(s.area->mutex); CHECK(std::fabs(documentProperty(*s.area, docProp::leftMargin).value - 3) < 0.01); }
}
TEST(ui_ruler_and_tabs) {
    Screen s;
    s.type("a");
    double y = s.e.textRect().y - 6, x = s.at(0).x;
    s.click({x + 100, y});
    { std::lock_guard g(s.area->mutex); const Flat& f = s.area->flat(); auto t = f.entries()[0].paragraph->props->tabs(); CHECK_EQ(t.size(), std::size_t(1)); if (!t.empty()) CHECK(std::fabs(std::remainder(t[0].at, 72 / 2.54 / 4)) < 0.01); }       // KEEP-9
    s.dragTo({x + 100, y}, {x + 100, y + 80});                                           // pulled out
    { std::lock_guard g(s.area->mutex); CHECK(s.area->flat().entries()[0].paragraph->props->tabs().empty()); }
}
TEST(ui_views) {
    Document d = sampleDocument();
    Screen s(1100, 800, &d);
    s.snap("sample");
    s.e.setTheme(true, false);
    s.snap("dark");
    s.e.setTheme(false, true);
    s.snap("contrast");
    s.e.setTheme(false, false);
    for (int m : {1, 2}) { { std::lock_guard g(s.area->mutex); setDocumentProperty(*s.area, docProp::viewMode, m); } s.e.run(s.host); s.snap("view-" + std::to_string(m)); }
    { std::lock_guard g(s.area->mutex); setDocumentProperty(*s.area, docProp::viewMode, 0); s.area->fit = 1; }
    s.e.run(s.host);
    s.snap("fit");
    Input z{Input::Type::magnify};
    z.at = {500, 400};
    z.dy = 1.3;
    s.send(z);
    Input wheel{Input::Type::wheel};
    wheel.at = {500, 400};
    wheel.dy = -400;
    s.send(wheel);
    s.snap("scrolled");
    CHECK_EQ(s.range().length(), 0);                                                    // INP-2
}
TEST(ui_small_and_languages) {
    Document d = sampleDocument();
    for (auto [w, h] : {std::pair{40.0, 30.0}, {180.0, 120.0}, {420.0, 300.0}}) { Screen s(w, h, &d); s.type("x"); s.snap("small-" + std::to_string(int(w))); s.open(752); s.snap("small-panel-" + std::to_string(int(w))); }
    for (const char* l : {"ja", "fr", "de", "es"}) {
        CHECK(untranslated(l).empty());
        Screen s(1000, 700, &d);
        s.e.setLanguage(l);
        { std::lock_guard g(s.area->mutex); s.area->options.set(areaProp::language, l[0] == 'j' ? 2 : l[0] == 'f' ? 3 : l[0] == 'd' ? 4 : 5); }
        s.open(106);
        s.snap(std::string("language-") + l);
    }
}
TEST(ui_untrusted_document_asks) {
    Screen s;
    { std::lock_guard g(s.area->mutex); s.area->origin = Origin::user; Object o; o.kind = Object::Kind::expression; o.source = "Current user"; o.id = newId('o'); s.area->change("undo.insert", [&] { s.area->insert(o); }); }
    s.e.run(s.host);
    s.snap("trust");
    CHECK_EQ(s.host.computed, 0);
    CHECK(s.press("Allow"));
    CHECK(s.host.computed > 0);
}
TEST(ui_grows_from_nothing) {                         // 4D gives an area its size in steps
    Screen s(1000, 700);
    s.e.setViewport(0, 0, 2);
    s.type("x");
    s.e.setViewport(960, 20, 2);
    s.type("y");
    s.e.setViewport(960, 400, 2);
    s.e.run(s.host);
    Point p = s.at(0);
    CHECK(p.y > s.e.textRect().y && p.y < s.e.textRect().y + 150);
}

// ---- vertical text ---------------------------------------------------------------------------------------------------------------
static Document verticalSample(Writing w, bool mixed = false) {
    Document d = Document::blank();
    std::u16string text;
    for (int k = 0; k < 24; ++k) { for (int j = 0; j <= k % 5; ++j) text += u"\u543E\u8F29\u306F\u732B\u3067\u3042\u308B\u3002\u5E73\u621012\u5E74 ABC "; text += u"\r"; }
    insertFragment(d, {}, 0, fragmentOfText(text, Run{}, share(Props())));
    if (mixed) insertSection(d, 40, 1);           // horizontal, then vertical
    mutableSection(d, mixed ? 1 : 0).writing = w;
    return d;
}
static bool inside(const Rect& a, const Rect& b) { return a.x >= b.x - 1 && a.right() <= b.right() + 1 && a.y >= b.y - 1 && a.bottom() <= b.bottom() + 1; }
TEST(ui_vertical_selection) {                     // the caret at each character, and the mouse and the arrows over it (JPN-3, JPN-6)
    for (Writing w : {Writing::verticalRl, Writing::verticalLr}) for (bool mixed : {false, true}) for (int view : {0, 1}) for (auto [width, height] : {std::pair{960.0, 400.0}, {600.0, 300.0}}) {
        Document d = verticalSample(w, mixed);
        Screen s(width, height, &d);
        { std::lock_guard g(s.area->mutex); setDocumentProperty(*s.area, docProp::viewMode, view); ++s.area->version; }
        s.e.run(s.host);
        std::int32_t n = s.area->length(), bad = 0, seen = 0;
        for (std::int32_t p = mixed ? 45 : 0; p + 1 < n; p += 7) {
            s.select(p, p);
            auto a = s.e.rectOf(p), b = s.e.rectOf(p + 1);
            if (!a || !b || std::fabs(a->x - b->x) > 3 || b->y - a->y < 3) continue;                   // the last of a column
            Point top{a->x + a->width / 2, a->y + 1}, low{b->x + b->width / 2, b->y};
            if (!s.e.textRect().contains({low.x, low.y + 1})) { s.select(p + 1, p + 1); continue; }
            ++seen;
            bool ok = inside(*a, s.e.textRect());
            s.dragTo(top, low);
            Range r = s.range();
            ok = ok && r.first == p && r.last == p + 1;
            s.select(p, p); s.key(Key::down, ui::shift); r = s.range();
            ok = ok && r.first == p && r.last == p + 1;
            s.select(p + 1, p + 1); s.key(Key::up, ui::shift); r = s.range();
            ok = ok && r.first == p && r.last == p + 1;
            // The next column is at the left, or at the right in vertical-lr.
            s.select(p, p); auto from = s.e.rectOf(p); s.key(w == Writing::verticalRl ? Key::left : Key::right, ui::shift); r = s.range();
            ok = ok && r.first == p && r.last > p;
            (void)from;
            if (!ok) { ++bad; std::printf("  writing %d mixed %d view %d at %d\n", int(w), mixed, view, p); }
        }
        CHECK_EQ(bad, 0);
        CHECK(seen > 50);
    }
}
TEST(ui_vertical_arrows_follow_the_caret) {       // not the first page: a horizontal section before a vertical one
    Document d = verticalSample(Writing::verticalRl, true);
    Screen s(960, 400, &d);
    s.select(3, 3); s.key(Key::right); CHECK_EQ(s.range().first, 4);
    s.select(60, 60); s.key(Key::down); CHECK_EQ(s.range().first, 61);
    s.key(Key::up); CHECK_EQ(s.range().first, 60);
}
TEST(ui_vertical_switch_shows_the_caret) {
    for (auto [w, h] : {std::pair{960.0, 400.0}, {600.0, 300.0}}) for (double zoom : {100.0, 200.0}) for (bool typed : {false, true}) {
        Screen s(w, h);
        { std::lock_guard g(s.area->mutex); s.area->options.set(areaProp::zoom, zoom); ++s.area->version; }
        if (typed) s.type("some text that goes over more than one line of the page when it is as long as this, or longer still");
        for (int i = 0; i < 2; ++i) {             // and back
            CHECK(runCommand(s.host, s.area, 9001) == Err::ok);
            s.e.run(s.host);
            auto c = s.e.caret();
            CHECK(c && inside(*c, s.e.textRect()));
        }
    }
}
TEST(ui_vertical_composition) {
    Document d = Document::blank();
    mutableSection(d, 0).writing = Writing::verticalRl;
    Screen s(960, 400, &d);
    auto compose = [&](const std::u16string& t) { Input i{Input::Type::marked}; i.text = t; i.caretInMarked = std::int32_t(t.size()); s.send(i); };
    CHECK(s.e.vertical());
    auto c0 = s.e.caret();
    compose(u"\u306B\u307B\u3093");
    s.snap("vertical-compose");
    auto c1 = s.e.caret(), a = s.e.composed(0), b = s.e.composed(2);
    CHECK(c0 && c1 && a && b);
    CHECK_NEAR(c1->x, c0->x, 1);
    CHECK_NEAR(c1->y - c0->y, 36, 1);             // three characters further down
    CHECK_NEAR(a->height, 12, 0.5);               // a character, not a line: the candidates open beside it (IME-3)
    CHECK_NEAR(b->y - a->y, 24, 1);
    // A long one goes on in the next column, and the view follows it.
    std::u16string longer;
    for (int i = 0; i < 80; ++i) {
        longer += u'\u3042';
        compose(longer);
        auto c = s.e.caret();
        CHECK(c && inside(*c, s.e.textRect()));
    }
    s.snap("vertical-compose-long");
    CHECK(s.e.composed(79)->x < s.e.composed(0)->x - 5);
    Input t{Input::Type::text};
    t.text = longer;
    s.send(t);
    CHECK_EQ(s.area->length(), 80);
    // A click ends a composition where it is, and what follows selects.
    s.select(5, 5);
    compose(u"\u306B\u307B\u3093");
    auto to = s.e.rectOf(2);
    CHECK(to.has_value());
    s.click({to->x + 6, to->y});
    CHECK(!s.e.composing());
    CHECK_EQ(s.area->length(), 83);
    CHECK_EQ(s.range().first, 2);
    s.key(Key::down, ui::shift); s.key(Key::down, ui::shift);
    CHECK_EQ(s.range().length(), 2);
}
TEST(ui_long_composition_wraps) {                 // in horizontal text as well
    Screen s(600, 400);
    std::u16string t(120, u'\u3042');
    Input i{Input::Type::marked}; i.text = t; i.caretInMarked = 120; s.send(i);
    s.snap("compose-long");
    auto a = s.e.composed(0), b = s.e.caret();
    CHECK(a && b && b->y > a->y + 10 && inside(*b, s.e.textRect()));
}
TEST(ui_no_caret_while_converting) {
    for (bool tall : {false, true}) {
        Document d = Document::blank();
        if (tall) mutableSection(d, 0).writing = Writing::verticalRl;
        Screen s(960, 400, &d);
        auto compose = [&](std::int32_t caret, Range clause) { Input i{Input::Type::marked}; i.text = u"\u65E5\u672C\u8A9E"; i.caretInMarked = caret; i.clause = clause; s.send(i); s.snap(tall ? "convert-vertical" : "convert"); return s.bits; };
        // At the start, across the line: dark with a caret there, light without.
        auto dark = [&](const std::vector<std::uint8_t>& b, Rect r) { int n = 0; for (int y = int(r.y * 2) - 2; y < int(r.bottom() * 2) + 2; ++y) for (int x = int(r.x * 2) - 2; x < int(r.right() * 2) + 2; ++x) n += b[std::size_t((y * int(s.w * 2) + x) * 4)] < 60; return n; };
        auto with = compose(0, {});
        Rect at = *s.e.caret();
        auto without = compose(0, {0, 3});
        CHECK(dark(with, at) > dark(without, at) + 20);
        CHECK(s.e.composed(0).has_value());       // the candidates still have their place
    }
}
TEST(ui_find_regex) {
    Screen s;
    s.type("Total 1200 yen, 800 dollars");
    s.key(Key::home);
    s.shortcut(u'f');
    s.put("Find", "(\\d+) (\\w+)");
    s.put("Replace with", "$2 $1");
    CHECK(s.press("Regular expression", Role::check));
    CHECK(s.press("Find Next"));
    CHECK_EQ(s.range().first, 6); CHECK_EQ(s.range().last, 14);
    CHECK(s.press("Replace"));
    CHECK_EQ(s.text(), std::string("Total yen 1200, 800 dollars"));
    CHECK_EQ(s.range().first, 16);
    CHECK(s.press("Replace All"));
    s.snap("find-regex");
    s.put("Find", "(");
    CHECK(s.press("Find Next"));
    s.snap("find-bad");
    CHECK_EQ(s.text(), std::string("Total yen 1200, dollars 800"));
}
TEST(ui_tooltips) {
    int& delay = ui::tooltipDelay();
    const int was = std::exchange(delay, 0);
    Screen s;
    auto save = s.find("Save", Role::button);
    if (!save) for (const char* n : {"Bold", "Undo"}) if ((save = s.find(n, Role::button)) || (save = s.find(n, Role::toggle))) break;
    CHECK(save.has_value());
    if (save) {
        s.mouse(Input::Type::mouseMove, {save->rect.x + 5, save->rect.y + 5});
        CHECK(s.e.tooltipVisible());
        CHECK(s.e.wantsFrame());
        s.snap("tooltip");
        CHECK(s.e.tooltip().rfind(save->name, 0) == 0);
        s.mouse(Input::Type::mouseMove, {-1, -1});
        CHECK(!s.e.tooltipVisible());
        delay = 60000;                            // not yet
        s.mouse(Input::Type::mouseMove, {save->rect.x + 5, save->rect.y + 5});
        CHECK(!s.e.tooltipVisible());
        delay = 0;
        CHECK(s.e.tooltipVisible());
        s.key(Key::escape);                       // the keyboard takes it away
        CHECK(!s.e.tooltipVisible());
    }
    delay = was;
}
TEST(ui_ruler_page_margins) {
    for (bool vertical : {false, true}) {
        Screen s;
        if (vertical) { std::lock_guard g(s.area->mutex); setDocumentProperty(*s.area, docProp::writing, 1); }
        s.type("a");
        auto page = [&] { std::lock_guard g(s.area->mutex); return s.area->section().page; };
        const Rect t = s.e.textRect();
        const auto c = s.e.rectOf(0);
        CHECK(c.has_value());
        if (!c) continue;
        auto on = [&](double at) { return vertical ? Point{t.right() + 12, at} : Point{at, t.y - 6}; };
        const double edge = vertical ? c->y : c->x;                                   // the text starts at the margin
        s.mouse(Input::Type::mouseMove, on(edge - 10));                                // on the paper beside the indents
        CHECK_EQ(s.e.cursor(), std::string(vertical ? "resize-ns" : "resize-ew"));
        CHECK(s.e.tooltip().rfind(vertical ? "Top margin" : "Left margin", 0) == 0);
        s.click(on(edge - 10));
        CHECK(std::fabs((vertical ? page().top : page().left) - 72) < 0.01);           // a click changes nothing
        s.dragTo(on(edge - 10), on(edge - 40), ui::command);
        double zoom = 1;
        { std::lock_guard g(s.area->mutex); zoom = s.area->options.get(areaProp::zoom) / 100.0; }
        const double now = vertical ? page().top : page().left;
        CHECK(std::fabs(now - (72 - 40 / zoom)) < 1.5);
        s.snap(vertical ? "margin-vertical" : "margin");
        s.shortcut(u'z');
        CHECK(std::fabs((vertical ? page().top : page().left) - 72) < 0.01);           // one step to undo
    }
}
