// Text, selection, formatting and tabs.
#include "Internal.h"
#include <algorithm>
#include <cmath>

namespace wr {

bool findNext(Area& a, const std::u16string& what, bool wholeWord, bool matchCase, bool wrap) {
    std::u16string text = a.flat().text({0, a.length()}, true);
    Range now = a.range();
    std::int32_t from = now.empty() ? now.first : now.last;
    auto r = findText(text, what, wholeWord, matchCase, from);
    if (!r && wrap && from > 0) r = findText(text, what, wholeWord, matchCase, 0);
    if (!r) return false;
    a.select(r->first, r->last);
    return true;
}
std::int32_t replaceText(Area& a, const std::u16string& what, const std::u16string& with, bool wholeWord, bool matchCase, bool all, bool wrap) {
    std::u16string text = a.flat().text({0, a.length()}, true);
    std::vector<Range> hits;
    std::int32_t from = a.range().first;
    for (std::int32_t at = from;;) {
        auto r = findText(text, what, wholeWord, matchCase, at);
        if (!r || r->empty()) break;
        hits.push_back(*r);
        if (!all) break;
        at = r->last;
    }
    if (wrap && from > 0 && (all || hits.empty())) for (std::int32_t at = 0;;) {
        auto r = findText(text, what, wholeWord, matchCase, at);
        if (!r || r->empty() || r->last > from) break;
        hits.push_back(*r);
        if (!all) break;
        at = r->last;
    }
    if (hits.empty()) return 0;
    std::sort(hits.begin(), hits.end(), [](const Range& x, const Range& y) { return x.first > y.first; });        // from the end: positions stay
    a.change("undo.replace", [&] {
        for (const Range& r : hits) { a.selection.anchor = r.first; a.selection.caret = r.last; a.insertText(with); }
        std::int32_t end = a.selection.caret;     // after the first one in the text
        if (all) { std::int32_t grow = std::int32_t(with.size()) - hits[0].length(); end = hits[0].first + std::int32_t(hits.size() - 1) * grow + std::int32_t(with.size()); }
        a.afterEdit(end);
    });
    if (!all) a.select(a.selection.caret - std::int32_t(with.size()), a.selection.caret);
    return std::int32_t(hits.size());
}

namespace detail {
namespace {

// Text of 4D: CR and CRLF end paragraphs, LF breaks a line.
void insertText(Ctx& c) { Area& a = c.open(); std::u16string t = toUtf16(c.s(1)); if (t.empty() && a.selection.empty()) return; a.change("undo.insert", [&] { a.insertText(t); }); }
void backspace(Ctx& c) { Area& a = c.open(); a.change("undo.delete", [&] { a.backspace(); }); }
void deleteSelection(Ctx& c) {
    Area& a = c.open();
    if (std::int32_t n = a.selectedPicture()) { a.change("undo.delete", [&] { a.document.pictures.erase(a.document.pictures.begin() + (n - 1)); a.selection.picture.clear(); }); return; }
    a.change("undo.delete", [&] { a.removeSelection(); });
}
std::u16string plain(Area& a, Range r) { return a.flat().text(r); }
void getSelectedText(Ctx& c) { Area& a = c.look(); c.result(Arg{toUtf8(plain(a, a.range()))}); }
void getText(Ctx& c) {
    Area& a = c.look();
    std::int32_t first = std::max(0, c.i(1)), last = std::min(c.i(2), a.length());
    c.result(Arg{last <= first ? std::string() : toUtf8(plain(a, {first, last}))});
}
void getSelection(Ctx& c) { Range r = c.look().range(); c.out(1, r.first); c.out(2, r.last); }
void setSelection(Ctx& c) {
    Area& a = c.open();
    std::int32_t first = c.i(1), last = c.i(2);
    require(first >= 0 && last >= first, Err::selection);
    a.select(first, last);
}
void getParagraphs(Ctx& c) {
    Area& a = c.look();
    const Flat& f = a.flat();
    Range r = a.range();
    const Entry& x = f.entries()[f.indexAt(r.first)];
    const Entry& y = f.entries()[f.indexAt(r.last > r.first ? r.last - 1 : r.last)];
    c.out(1, x.start);
    c.out(2, std::min(y.start + y.paragraph->length() + 1, f.length()));                // after its mark (TXT-14)
}
void getWords(Ctx& c) { bool space; Range r = wordsOf(c.look(), space); c.out(1, r.first); c.out(2, r.last); c.out(3, std::int32_t(space)); }
void getStyledText(Ctx& c) {
    Area& a = c.look();
    if (a.selection.empty()) { c.result(Arg{Bytes{}}); return; }
    c.result(Arg{writeFragment(a.document, copyRange(a.document, a.selection.story, a.range()))});
}
void insertStyledText(Ctx& c) {
    Area& a = c.open();
    Err bad = Err::ok;
    a.change("undo.insert", [&] {
        auto f = readFragment(c.blob(1), a.document);
        if (!f) { bad = f.error; return; }
        renewIds(f.value);
        a.insertPieces(std::move(f.value));
    });
    check(bad);
}
void directFind(Ctx& c) {
    Loaded l = readNative(c.blob(0));
    if (l.error != Err::ok) { c.result(Arg{std::int32_t(-2)}); return; }
    std::int32_t from = 0;
    std::u16string t = Flat(l.document, {}).text({0, 1 << 30}, true);
    auto r = findText(t, toUtf16(c.s(1)), c.on(2), c.on(3), from);
    c.result(Arg{r ? r->first + 1 : std::int32_t(-1)});                                 // of its first character, from 1
}
void find(Ctx& c) {
    c.result(Arg{std::int32_t(-1)});
    Area& a = c.open();
    c.result(Arg{std::int32_t(findNext(a, toUtf16(c.s(1)), c.on(2), c.on(3), c.on(4)))});
}
void replace(Ctx& c) { Area& a = c.open(); c.result(Arg{replaceText(a, toUtf16(c.s(1)), toUtf16(c.s(2)), c.on(3), c.on(4), c.on(5), c.on(6))}); }
void select(Ctx& c) { Err e; if (!selectKind(c.open(), c.i(1), c.i(2), c.given(3) ? c.i(3) : c.i(2), e)) fail(e); }
void getFont(Ctx& c) { bool same; std::string f = fontOf(c.look(), same); c.out(1, std::int32_t(same)); c.result(Arg{f}); }
void setFontCommand(Ctx& c) { check(setFont(c.open(), c.s(1))); }
void getTextProperty(Ctx& c) { Property p = textProperty(c.look(), c.i(1)); check(p.error); c.out(2, std::int32_t(p.same)); c.result(Arg{p.value}); }
void setTextPropertyCommand(Ctx& c) { check(setTextProperty(c.open(), c.i(1), c.d(2))); }

// ---- tabs ------------------------------------------------------------------------------------------------------------------------------

Tab tabOf(Ctx& c, Area& a, std::size_t k) {       // position, alignment, fill character
    Tab t{c.d(k) * a.unit(), c.given(k + 1) ? c.i(k + 1) : 1, toUtf16(c.s(k + 2))};
    require(t.at >= 0 && t.at <= 14400, Err::tabPosition);
    require(t.align >= 1 && t.align <= 5, Err::tabAlignment);
    if (t.leader.size() > 1) t.leader.resize(std::size_t(clusterEnd(t.leader, 1)));
    if (t.leader == u" ") t.leader.clear();
    return t;
}
void put(std::vector<Tab>& all, Tab t) { std::erase_if(all, [&](const Tab& x) { return std::fabs(x.at - t.at) < 0.05; }); all.push_back(std::move(t)); require(all.size() <= 256, Err::tooManyTabs); }
// The new values of a tab; -1 keeps the old one.
void merge(Ctx& c, Area& a, std::vector<Tab>& all, std::size_t number, std::size_t k) {
    Tab t = all[number];
    if (c.d(k) != -1) { t.at = c.d(k) * a.unit(); require(t.at >= 0 && t.at <= 14400, Err::tabPosition); }
    if (c.i(k + 1) != -1) { t.align = c.i(k + 1); require(t.align >= 1 && t.align <= 5, Err::tabAlignment); }
    t.leader = toUtf16(c.s(k + 2));
    if (t.leader.size() > 1) t.leader.resize(std::size_t(clusterEnd(t.leader, 1)));
    if (t.leader == u" ") t.leader.clear();
    all.erase(all.begin() + std::ptrdiff_t(number));
    put(all, std::move(t));
}
std::vector<Tab> ruler(Area& a) {                 // of the last paragraph selected
    const Flat& f = a.flat();
    Range r = a.range();
    return f.entries()[f.indexAt(r.last > r.first ? r.last - 1 : r.last)].paragraph->props->tabs();
}
void addTab(Ctx& c) { Area& a = c.open(); Tab t = tabOf(c, a, 1); a.change("undo.tabs", [&] { a.setParagraphs([&](Props& p) { auto v = p.tabs(); put(v, t); p.setTabs(v); }); }); }
void deleteTab(Ctx& c) {
    Area& a = c.open();
    auto now = ruler(a);
    std::int32_t n = c.i(1);
    require(n >= 1 && std::size_t(n) <= now.size(), Err::tabNumber);
    double at = now[std::size_t(n - 1)].at;
    a.change("undo.tabs", [&] { a.setParagraphs([&](Props& p) { auto v = p.tabs(); std::erase_if(v, [&](const Tab& t) { return std::fabs(t.at - at) < 0.05; }); p.setTabs(v); }); });
}
void outTab(Ctx& c, Area& a, const std::vector<Tab>& v, std::int32_t n, int k) {
    require(n >= 1 && std::size_t(n) <= v.size(), Err::tabNumber);
    const Tab& t = v[std::size_t(n - 1)];
    c.out(k, std::round(a.toUnit(t.at) * 1e6) / 1e6); c.out(k + 1, t.align); c.out(k + 2, toUtf8(t.leader));
}
void getTab(Ctx& c) { Area& a = c.look(); outTab(c, a, ruler(a), c.i(1), 2); }
void setTab(Ctx& c) {
    Area& a = c.open();
    auto now = ruler(a);
    std::int32_t n = c.i(1);
    require(n >= 1 && std::size_t(n) <= now.size(), Err::tabNumber);
    double at = now[std::size_t(n - 1)].at;
    a.change("undo.tabs", [&] { a.setParagraphs([&](Props& p) {
        auto v = p.tabs();
        for (std::size_t i = 0; i < v.size(); ++i) if (std::fabs(v[i].at - at) < 0.05) { merge(c, a, v, i, 2); break; }
        p.setTabs(v);
    }); });
}

const Command kCommands[] = {
    {"WR INSERT TEXT", insertText}, {"WR BACKSPACE", backspace}, {"WR DELETE SELECTION", deleteSelection}, {"WR Get selected text", getSelectedText}, {"WR Get text", getText}, {"WR GET SELECTION", getSelection},
    {"WR SET SELECTION", setSelection}, {"WR GET PARAGRAPHS", getParagraphs}, {"WR GET WORDS", getWords}, {"WR Get styled text", getStyledText}, {"WR INSERT STYLED TEXT", insertStyledText}, {"WR Direct find", directFind},
    {"WR Find", find}, {"WR Replace", replace}, {"WR SELECT", select}, {"WR Get font", getFont}, {"WR SET FONT", setFontCommand}, {"WR Get text property", getTextProperty}, {"WR SET TEXT PROPERTY", setTextPropertyCommand},
    {"WR ADD TAB", addTab}, {"WR DELETE TAB", deleteTab}, {"WR GET TAB", getTab}, {"WR SET TAB", setTab}};

// ---- style sheets --------------------------------------------------------------------------------------------------------------------------

Style& sheet(Area& a, std::int32_t n) { require(n >= 1 && std::size_t(n) <= a.document.styles.size(), Err::stylesheet); return a.document.styles[std::size_t(n - 1)]; }
void changeSheet(Area& a, std::int32_t n, const std::function<void(Style&)>& fn) { sheet(a, n); a.change("undo.style", [&] { fn(sheet(a, n)); }); }
std::string oneCharacter(const std::string& s) { std::u16string u = toUtf16(s); if (u.size() > 1) u.resize(std::size_t(clusterEnd(u, 1))); return toUtf8(u); }

void addSheetTab(Ctx& c) { Area& a = c.open(); sheet(a, c.i(1)); Tab t = tabOf(c, a, 2); changeSheet(a, c.i(1), [&](Style& s) { auto v = s.props.tabs(); put(v, t); s.props.setTabs(v); }); }
void applySheet(Ctx& c) { check(applyStyle(c.open(), c.i(1))); }
void createSheet(Ctx& c) {
    Area& a = c.open();
    std::int32_t to = c.i(2);
    require(to == 0 || to == 1, Err::parameter3);
    a.change("undo.style", [&] { Style s; s.id = newId('y'); s.name = c.s(1); s.paragraph = to == 1; s.shortcut = oneCharacter(c.s(3)); a.document.styles.push_back(std::move(s)); });
    c.result(Arg{std::int32_t(a.document.styles.size())});
}
void deleteSheet(Ctx& c) { check(deleteStyle(c.open(), c.i(1))); }
void deleteSheetTab(Ctx& c) {
    Area& a = c.open();
    std::int32_t n = c.i(2);
    require(n >= 1 && std::size_t(n) <= sheet(a, c.i(1)).props.tabs().size(), Err::tabNumber);
    changeSheet(a, c.i(1), [&](Style& s) { auto v = s.props.tabs(); v.erase(v.begin() + (n - 1)); s.props.setTabs(v); });
}
void sheetFont(Ctx& c) { c.result(Arg{sheet(c.look(), c.i(1)).props.text(prop::font)}); }
void sheetInfo(Ctx& c) { const Style& s = sheet(c.look(), c.i(1)); c.out(2, s.name); c.out(3, std::int32_t(s.paragraph)); c.out(4, std::int32_t(s.reserved)); c.out(5, s.shortcut); }
void sheetTab(Ctx& c) { Area& a = c.look(); outTab(c, a, sheet(a, c.i(1)).props.tabs(), c.i(2), 3); }
void sheetProperty(Ctx& c) { bool on; Property p = styleProperty(c.look(), c.i(1), c.i(2), on); check(p.error); c.out(3, std::int32_t(on)); c.result(Arg{p.value}); }
void setSheetFont(Ctx& c) {
    Area& a = c.open();
    std::string f = c.s(2);
    require(f.empty() || fontInstalled(f), Err::font);
    changeSheet(a, c.i(1), [&](Style& s) { s.props.unset(prop::font).unset(prop::fontEast).unset(prop::fontComplex); if (!f.empty()) { a.document.fontNumber(f); s.props.set(prop::font, f); } });
}
void setSheetInfo(Ctx& c) {
    Area& a = c.open();
    std::int32_t to = c.i(3);
    require(to >= -1 && to <= 1, Err::parameter4);
    changeSheet(a, c.i(1), [&](Style& s) { s.name = c.s(2); if (to >= 0) s.paragraph = to == 1; s.shortcut = oneCharacter(c.s(4)); });
}
void setSheetTab(Ctx& c) {
    Area& a = c.open();
    std::int32_t n = c.i(2);
    require(n >= 1 && std::size_t(n) <= sheet(a, c.i(1)).props.tabs().size(), Err::tabNumber);
    changeSheet(a, c.i(1), [&](Style& s) { auto v = s.props.tabs(); merge(c, a, v, std::size_t(n - 1), 3); s.props.setTabs(v); });
}
void setSheetProperty(Ctx& c) { check(setStyleProperty(c.open(), c.i(1), c.i(2), c.d(3), c.i(4) == 1)); }
void updateSheet(Ctx& c) { check(updateStyle(c.open(), c.i(1))); }

const Command kStyles[] = {
    {"WR ADD STYLESHEET TAB", addSheetTab}, {"WR APPLY STYLESHEET", applySheet}, {"WR Create stylesheet", createSheet}, {"WR DELETE STYLESHEET", deleteSheet}, {"WR DELETE STYLESHEET TAB", deleteSheetTab}, {"WR Get stylesheet font", sheetFont},
    {"WR GET STYLESHEET INFO", sheetInfo}, {"WR GET STYLESHEET TAB", sheetTab}, {"WR Get stylesheet text prop", sheetProperty}, {"WR SET STYLESHEET FONT", setSheetFont}, {"WR SET STYLESHEET INFO", setSheetInfo},
    {"WR SET STYLESHEET TAB", setSheetTab}, {"WR SET STYLESHEET TEXT PROP", setSheetProperty}, {"WR UPDATE STYLESHEET", updateSheet}};
}  // namespace
std::span<const Command> textHandlers() { return kCommands; }
std::span<const Command> styleHandlers() { return kStyles; }
}  // namespace detail
}  // namespace wr
