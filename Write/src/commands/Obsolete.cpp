// The commands of version 6.0. Lengths are points and units have codes of their own (OBS-6).
#include "Internal.h"
#include "typography/Typography.h"
#include <algorithm>
#include <cmath>

namespace wr::detail {
namespace {
using K = Object::Kind;

// Runs a present-day command with other arguments. Its result and outputs replace those of this call.
void as(Ctx& c, const char* name, std::vector<Arg> args) {
    for (std::span<const Command> list : {areaHandlers(), textHandlers(), styleHandlers(), objectHandlers(), documentHandlers()}) for (const Command& e : list) if (std::string_view(e.name) == name) {
        Ctx d{c.host, c.info, args, c.r, nullptr, {}};
        struct Give { Ctx &c, &d; ~Give() { c.area = d.area; c.lock = std::move(d.lock); c.looks = d.looks; c.setsOk = d.setsOk; } } give{c, d};
        e.run(d);
        return;
    }
    fail(Err::command);
}
Arg area(Ctx& c) { return Arg{c.i(0)}; }

// Fonts have numbers for the session.
std::mutex fontMutex;
std::vector<std::string>& fonts() { static std::vector<std::string> v = fontFamilies(); return v; }
std::string fontName(std::int32_t n) { std::lock_guard g(fontMutex); auto& v = fonts(); return n >= 1 && std::size_t(n) <= v.size() ? v[std::size_t(n - 1)] : ""; }
std::int32_t fontNumber(const std::string& name) {
    if (name.empty()) return 0;
    std::lock_guard g(fontMutex);
    auto& v = fonts();
    for (std::size_t i = 0; i < v.size(); ++i) if (sameName(v[i], name)) return std::int32_t(i) + 1;
    if (!fontInstalled(name)) return 0;
    v.push_back(name);
    return std::int32_t(v.size());
}

struct Flag { std::int32_t bit; int property; double value; };
constexpr Flag kFlags[] = {{1, prop::bold, 1}, {2, prop::italic, 1}, {4, prop::underline, 1}, {16, prop::shadow, 1}, {32, prop::script, 1}, {64, prop::script, 2}};
std::int32_t styleSum(const Props& p) { std::int32_t s = 0; for (const Flag& f : kFlags) if (p.has(f.property) && (f.property == prop::underline ? p.get(f.property) != 0 : p.get(f.property) == f.value)) s += f.bit; return s; }

void areaToPicture(Ctx& c) { as(c, "WR Area to picture", {area(c), Arg{0}, Arg{1}}); }
void saveToPicture(Ctx& c) { as(c, "WR Area to picture", {area(c), Arg{1}, Arg{1}}); }
void autoSave(Ctx& c) { c.look(); AreaPtr p = c.area; c.unlocked([&] { c.host.saveInField(p); return 0; }); }
void changeStyle(Ctx& c) {
    Area& a = c.open();
    std::int32_t off = c.i(1), on = c.i(2);
    a.beginGroup();
    for (const Flag& f : kFlags) if (off & f.bit) { if (f.property == prop::script) { if (textProperty(a, f.property).value == f.value) setTextProperty(a, f.property, 0); } else setTextProperty(a, f.property, 0); }
    for (const Flag& f : kFlags) if (on & f.bit) setTextProperty(a, f.property, f.value);
    a.endGroup("undo.format");
}
void computeNow(Ctx& c) { c.open(); AreaPtr p = c.area; check(c.unlocked([&] { return computeReferences(c.host, p); })); }
void countStyles(Ctx& c) { c.result(Arg{std::int32_t(c.look().document.styles.size())}); }

std::string shortName(const std::string& s) { std::u16string u = toUtf16(s); if (u.size() > 31) u.resize(std::size_t(clusterStart(u, 31))); return toUtf8(u); }
void fill(Ctx& c, Style& s, std::size_t k, bool change) {                             // font, size, style, colour from argument k
    std::int32_t font = c.i(k), size = c.i(k + 1), style = c.i(k + 2), color = c.i(k + 3);
    std::string f = fontName(font);
    require(!f.empty() || (change && font == -1) || (!change && font <= 0), Err::font);
    require(color >= -1 && color <= 0xFFFFFF, Err::textValue);
    if (!f.empty()) { c.area->document.fontNumber(f); s.props.set(prop::font, f); }
    if (size >= 1 && size <= 127) s.props.set(prop::size, size);
    if (style > 0 || (!change && style == 0)) { for (const Flag& x : kFlags) if (!(x.property == prop::script && x.value == 2)) s.props.set(x.property, 0); for (const Flag& x : kFlags) if (style & x.bit) s.props.set(x.property, x.value); }
    if (color >= 0) s.props.set(prop::color, color);
}
void createStyle(Ctx& c) {
    Area& a = c.open();
    std::int32_t at = std::clamp(c.i(1), 1, std::int32_t(a.document.styles.size()) + 1);
    Style s;
    s.id = newId('y');
    s.name = shortName(c.s(2));
    fill(c, s, 3, false);
    a.change("undo.style", [&] { a.document.styles.insert(a.document.styles.begin() + (at - 1), s); });
}
void removeStyle(Ctx& c) { check(deleteStyle(c.open(), c.i(1))); }
void getStyle(Ctx& c) {
    Area& a = c.look();
    std::int32_t n = c.i(1);
    require(n >= 1 && std::size_t(n) <= a.document.styles.size(), Err::stylesheet);
    const Style& s = a.document.styles[std::size_t(n - 1)];
    c.out(2, shortName(s.name)); c.out(3, fontNumber(s.props.text(prop::font))); c.out(4, s.props.has(prop::size) ? std::int32_t(std::lround(s.props.get(prop::size))) : 0); c.out(5, styleSum(s.props)); c.out(6, s.props.has(prop::color) ? std::int32_t(s.props.get(prop::color)) : 0);
}
void setStyle(Ctx& c) {
    Area& a = c.open();
    std::int32_t n = c.i(1);
    require(n >= 1 && std::size_t(n) <= a.document.styles.size(), Err::stylesheet);
    Style s = a.document.styles[std::size_t(n - 1)];
    s.name = shortName(c.s(2));
    fill(c, s, 3, true);
    a.change("undo.style", [&] { a.document.styles[std::size_t(n - 1)] = s; });
}
void view(Ctx& c, std::initializer_list<int> properties, std::int32_t v) { Area& a = c.open(); require(v == 0 || v == 1, Err::parameter2); for (int p : properties) a.view[std::size_t(p)] = v; }
void menuBar(Ctx& c) { view(c, {docProp::menuBar}, 1 - c.i(1)); }
void rulerShown(Ctx& c) { view(c, {docProp::rulers}, 1 - c.i(1)); }
void scrollbars(Ctx& c) { view(c, {docProp::hScroll, docProp::vScroll}, c.i(1)); }
void getScrollbars(Ctx& c) { Area& a = c.look(); c.result(Arg{std::int32_t(a.view[docProp::hScroll] || a.view[docProp::vScroll])}); }
void menuNumbers(Ctx& c) { c.look(); fail(Err::command); }                             // numbers of 6.0, which no manual here lists (OBS-5)

void find(Ctx& c) {
    c.result(Arg{std::int32_t(0)});
    Area& a = c.open();
    a.selection.anchor = a.selection.caret = a.range().last;
    c.result(Arg{std::int32_t(findNext(a, {toUtf16(c.s(1)), {}, c.on(2), c.on(3), false, false}))});
}
void replace(Ctx& c) {
    Area& a = c.open();
    bool all = c.on(5);
    a.selection.anchor = a.selection.caret = a.range().last;
    c.result(Arg{replaceText(a, {toUtf16(c.s(1)), toUtf16(c.s(2)), c.on(3), c.on(4), all, false}, all)});
}
void nameOfFont(Ctx& c) { c.result(Arg{fontName(c.i(0))}); }
void numberOfFont(Ctx& c) { c.result(Arg{fontNumber(c.s(0))}); }
void getAttributes(Ctx& c) {
    Area& a = c.look();
    bool same;
    c.out(1, fontNumber(fontOf(a, same)));
    c.out(2, std::int32_t(std::lround(textProperty(a, prop::size).value)));
    std::int32_t s = 0;
    for (const Flag& f : kFlags) { double v = textProperty(a, f.property).value; if (f.property == prop::underline ? v != 0 : v == f.value) s += f.bit; }
    c.out(3, s);
    c.out(4, std::int32_t(textProperty(a, prop::color).value));
}
void setAttributes(Ctx& c) {
    Area& a = c.open();
    std::int32_t font = c.i(1), size = c.i(2), style = c.i(3), color = c.i(4);
    std::string f = fontName(font);
    require(font == -1 || !f.empty(), Err::font);
    require(size == -1 || size >= 1, Err::textValue);
    require(color >= -1 && color <= 0xFFFFFF, Err::textValue);
    a.beginGroup();
    if (!f.empty()) setFont(a, f);
    if (size >= 1) setTextProperty(a, prop::size, size);
    if (style == 0) for (const Flag& x : kFlags) setTextProperty(a, x.property, 0);
    if (style > 0) for (const Flag& x : kFlags) if (style & x.bit) { Property now = textProperty(a, x.property); setTextProperty(a, x.property, now.same && now.value == x.value ? 0 : x.value); }       // what the whole selection has goes off
    if (color >= 0) setTextProperty(a, prop::color, color);
    a.endGroup("undo.format");
}
std::int32_t points(Area& a, double v) { return std::int32_t(std::lround(v * a.unit())); }
// These read the paragraph where the selection begins.
const Props& firstRuler(Area& a) { const Flat& f = a.flat(); return *f.entries()[f.indexAt(a.range().first)].paragraph->props; }
void getMargins(Ctx& c) { Area& a = c.look(); const Props& p = firstRuler(a); int k = 1; for (int id : {int(prop::left), int(prop::indent), int(prop::right)}) c.out(k++, points(a, propertyFromPoints(a, id, p.get(id)))); }
void setMargins(Ctx& c) {
    Area& a = c.open();
    Err e = Err::ok;
    a.beginGroup();
    std::size_t k = 1;
    for (int id : {int(prop::left), int(prop::indent), int(prop::right)}) { std::int32_t v = c.i(k++); if (v != -1 && e == Err::ok) e = setTextProperty(a, id, v / a.unit()); }
    if (e != Err::ok) { a.cancelGroup(); fail(e); }
    a.endGroup("undo.format");
}
void getRuler(Ctx& c) {
    Area& a = c.look();
    Props p = a.document.settings.defaults;
    p.merge(firstRuler(a));
    c.out(1, p.get(prop::spacingRule) != 0 ? 0 : std::clamp(std::int32_t(std::lround((p.get(prop::lineSpacing) - 1) * 2)), 0, 17));
    c.out(2, std::int32_t(p.get(prop::align)));
}
void lineSpacing(Ctx& c) { std::int32_t v = c.i(1); Area& a = c.open(); require(v >= 0 && v <= 17, Err::parameter2); check(setTextProperty(a, prop::lineSpacing, 1 + v * 0.5)); }
void alignment(Ctx& c) { check(setTextProperty(c.open(), prop::align, c.i(1))); }

constexpr std::int32_t kAlign[] = {1, 3, 4, 2};   // left, right, decimal, centred
constexpr const char16_t* kLeader[] = {u"", u".", u"-", u"_"};
double origin(Area& a) { return propertyFromPoints(a, prop::left, 0) * a.unit(); }       // the text margin, from the left side
void getTabs(Ctx& c) {
    Area& a = c.look();
    const auto& tabs = firstRuler(a).tabs();
    Integers2D v;
    v.rows.assign(4, std::vector<std::int32_t>(11, 0));                                 // elements 0 to 3, 0 to 10
    v.rows[1][0] = std::int32_t(tabs.size());
    for (std::size_t i = 0; i < tabs.size() && i < 10; ++i) {
        v.rows[1][i + 1] = std::int32_t(std::lround(tabs[i].at + origin(a)));
        for (std::int32_t k = 0; k < 4; ++k) { if (kAlign[k] == tabs[i].align) v.rows[2][i + 1] = k; if (tabs[i].leader == kLeader[k]) v.rows[3][i + 1] = k; }
    }
    c.out(1, Arg{std::move(v)});
}
void setTabs(Ctx& c) {
    Area& a = c.open();
    std::int32_t old = c.i(1), now = c.i(2), leader = c.i(3), align = c.i(4);
    double from = origin(a);
    if (now != -1) {
        require(leader >= 0 && leader <= 3, Err::tabParameter);
        require(align >= 0 && align <= 3, Err::tabAlignment);
        require(now - from >= 0 && now <= 14400, Err::tabPosition);
    }
    a.change("undo.tabs", [&] { a.setParagraphs([&](Props& p) {
        auto v = p.tabs();
        auto at = [&](double x) { return [=](const Tab& t) { return std::fabs(t.at + from - x) < 0.5; }; };
        if (old != -1) std::erase_if(v, at(old));
        if (now != -1) { std::erase_if(v, at(now)); v.push_back({now - from, kAlign[align], kLeader[leader]}); }
        if (v.size() <= 256) p.setTabs(v);
    }); });
}

void pageOf(Ctx& c) {
    Area& a = c.look();
    std::int32_t p = c.i(1);
    require(p >= 0 && p <= a.length(), Err::selectPosition);
    c.result(Arg{std::max(1, placeOf(a, p).page)});
}
void pageNumber(Ctx& c) { if (!c.given(0) || c.i(0) == 0) { c.result(Arg{0}); return; } Area& a = c.look(); c.result(Arg{std::max(1, placeOf(a, a.selection.caret).page)}); }
void getPreferences(Ctx& c) {
    Area& a = c.look();
    c.out(1, a.view[docProp::viewMode] != 0 ? 0 : a.view[docProp::frames] ? 2 : 1);
    c.out(2, !a.section().page.differentFirst ? 0 : a.view[docProp::firstHeaderView] ? 2 : 1);
    std::int32_t u = a.document.settings.unit;
    c.out(3, u == 1 ? 0 : u == 0 ? 1 : 2);        // of today: 0 centimetres, 1 inches, 2 points
}
void setPreferences(Ctx& c) {
    Area& a = c.open();
    std::int32_t mode = c.i(1), first = c.i(2), unit = c.i(3);
    require(mode >= -1 && mode <= 2, Err::parameter2);
    require(first >= -1 && first <= 2, Err::parameter3);
    require(unit >= -1 && unit <= 2, Err::parameter4);
    a.beginGroup();
    if (mode >= 0) { setDocumentProperty(a, docProp::viewMode, mode == 0); a.view[docProp::frames] = mode == 2; }
    if (first >= 0) {
        setDocumentProperty(a, docProp::differentFirst, first != 0);
        a.view[docProp::firstHeaderView] = a.view[docProp::firstFooterView] = first != 1;
        a.view[docProp::headers] = a.view[docProp::footers] = first != 2;
    }
    if (unit >= 0) setDocumentProperty(a, docProp::unit, unit == 0 ? 1 : unit == 1 ? 0 : 2);
    a.endGroup("undo.document");
}

// ---- hyphens and pictures ------------------------------------------------------------------------------------------------------------------

std::int32_t hyphenAt(Area& a) {                  // the position of one next to the caret, or -1
    const Flat& f = a.flat();
    const Entry& e = f.entries()[f.indexAt(a.range().first)];
    std::int32_t in = a.range().first - e.start;
    for (std::int32_t k : {in, in - 1}) if (k >= 0 && k < e.paragraph->length() && e.paragraph->text[std::size_t(k)] == kSoftHyphen) return e.start + k;
    return -1;
}
void insertHyphen(Ctx& c) {
    Area& a = c.open();
    const Flat& f = a.flat();
    const Entry& e = f.entries()[f.indexAt(a.range().first)];
    std::int32_t in = a.range().first - e.start;
    auto letter = [&](std::int32_t k) { return k >= 0 && k < e.paragraph->length() && wordCharacter(e.paragraph->text[std::size_t(k)]); };
    require(letter(in - 1) && letter(in), Err::noHyphen);
    a.change("undo.insert", [&] { a.selection.anchor = a.selection.caret = a.range().first; a.insertText(std::u16string(1, kSoftHyphen)); });
}
void isHyphen(Ctx& c) { c.result(Arg{std::int32_t(hyphenAt(c.look()) >= 0)}); }
void removeHyphen(Ctx& c) { Area& a = c.open(); std::int32_t at = hyphenAt(a); require(at >= 0, Err::noHyphen); a.change("undo.delete", [&] { eraseRange(a.document, a.selection.story, {at, at + 1}); a.afterEdit(at); }); }
void insertPicture(Ctx& c) { as(c, "WR INSERT PICTURE", {area(c), c.args.size() > 1 ? c.args[1] : Arg{}, Arg{0}}); }

struct Chosen { ObjectPtr inText; std::int32_t inPage = 0; };
Chosen chosen(Area& a) { Chosen p; p.inPage = a.selectedPicture(); if (!p.inPage) { p.inText = a.selectedObject(); require(p.inText && p.inText->kind == K::picture, Err::noPicture); } return p; }
void getPicture(Ctx& c) {
    Area& a = c.look();
    Chosen p = chosen(a);
    if (p.inPage) { const PagePicture& q = *a.pagePicture(p.inPage); c.out(1, std::int32_t(std::lround(q.height))); c.out(2, std::int32_t(std::lround(q.width))); c.out(3, std::int32_t(std::lround(q.x))); return; }
    c.out(1, std::int32_t(std::lround(p.inText->height))); c.out(2, std::int32_t(std::lround(p.inText->width)));
    auto k = a.layout()->caret(a.selection.story, a.range().first);
    c.out(3, std::int32_t(std::lround(k.rect.x)));
}
void movePicture(Ctx& c) {
    Area& a = c.open();
    Chosen p = chosen(a);
    double x = c.i(1);
    require(x >= 0 && x <= 14400, Err::position);
    if (p.inPage) { a.change("undo.picture", [&] { a.pagePicture(p.inPage)->x = x; }); return; }
    // A picture in the text goes where its paragraph starts: the indent moves (OBS-2).
    double at = a.layout()->caret(a.selection.story, a.range().first).rect.x;
    check(setTextProperty(a, prop::indent, a.toUnit(firstRuler(a).get(prop::indent) + x - at)));
}
void resizePicture(Ctx& c) {
    Area& a = c.open();
    Chosen p = chosen(a);
    std::int32_t h = c.i(1), w = c.i(2);
    if (h < 0 || w < 0) return;
    require(h <= 14400 && w <= 14400, Err::size);
    if (h == 0 || w == 0) { a.change("undo.delete", [&] { if (p.inPage) { a.document.pictures.erase(a.document.pictures.begin() + (p.inPage - 1)); a.selection.picture.clear(); } else a.removeSelection(); }); return; }
    if (p.inPage) { a.change("undo.picture", [&] { PagePicture& q = *a.pagePicture(p.inPage); q.width = w; q.height = h; }); return; }
    Object o = *p.inText;
    o.width = w; o.height = h;
    a.change("undo.picture", [&] { replaceObject(a.document, a.selection.story, a.range().first, std::make_shared<const Object>(o)); ++a.version; });
}
void pictureToArea(Ctx& c) { as(c, "WR PICTURE TO AREA", {area(c), c.args.size() > 1 ? c.args[1] : Arg{}}); }
void pictureToOffscreen(Ctx& c) {
    AreaPtr a = Registry::shared().create(true);
    Bytes b = documentInPng(c.picture(0));
    std::string text;
    Err e = b.empty() ? Err::noDocument : openBytes(c.host, a, b, Format::unknown, Origin::code, &text);
    if (e != Err::ok) { Registry::shared().remove(a->id); c.result(Arg{0}); fail(e, text); }
    c.result(Arg{a->id});
}

// ---- options -------------------------------------------------------------------------------------------------------------------------------

void options(Ctx& c) {
    Area& a = c.open();
    std::int32_t saving = c.i(2), print = c.i(3), format = c.i(4), undo = c.i(5);
    require(saving >= -1 && saving <= 1, Err::parameter3);
    require(print >= -1 && print <= 1 && format >= -1 && format <= 1 && undo >= -1 && undo <= 1, Err::parameter4);
    if (saving >= 0) a.options.set(areaProp::confirm, saving);
    if (print >= 0) a.options.set(areaProp::fixedPrintSize, print);
    if (format >= 0) a.options.set(areaProp::savePreview, 1 - format);
    if (undo >= 0) { a.options.set(areaProp::allowUndo, 1 - undo); if (undo) a.forgetSteps(); }
}
// Options of areas to come. The view is not an area property, so it is kept beside them.
void setPack(Ctx& c) {
    std::int32_t s = c.i(0), v = c.i(1);
    require(s >= 1 && s <= 7, Err::parameter1);
    require(v == 0 || v == 1, Err::parameter2);
    Registry::shared().setDefaults([&](AreaOptions& o) {
        if (s == 1) o.set(areaProp::saveTemplates, v);
        else if (s == 2) o.set(areaProp::loadTemplates, v);
        else o.pack[std::size_t(s - 3)] = v;
    });
}
void getPack(Ctx& c) {
    std::int32_t s = c.i(0);
    require(s >= 1 && s <= 7, Err::parameter1);
    AreaOptions o = Registry::shared().defaults();
    c.result(Arg{s == 1 ? o.get(areaProp::saveTemplates) : s == 2 ? o.get(areaProp::loadTemplates) : o.pack[std::size_t(s - 3)]});
}
void statistics(Ctx& c) {
    Area& a = c.look();
    c.out(1, countOf(a, 0)); c.out(2, countOf(a, 2)); c.out(3, countOf(a, 4)); c.out(4, 0);                       // hot links no longer exist
    c.out(5, a.options.get(areaProp::modified)); c.out(6, a.layout()->pages());
}
void structureAccess(Ctx& c) { Area& a = c.look(); std::int32_t m = c.i(1); require(m == 0 || m == 1, Err::parameter2); a.noFields = m == 1; }

const Command kCommands[] = {
    {"WR O Area to picture", areaToPicture}, {"WR O AUTO SAVE", autoSave}, {"WR O CHANGE STYLE", changeStyle}, {"WR O COMPUTE NOW", computeNow}, {"WR O Count Stylesheet", countStyles}, {"WR O CREATE STYLESHEET", createStyle},
    {"WR O DELETE STYLESHEET", removeStyle}, {"WR O DISPLAY MENUBAR", menuBar}, {"WR O DISPLAY RULER", rulerShown}, {"WR O DISPLAY SCROLLBARS", scrollbars}, {"WR O DO COMMAND", menuNumbers}, {"WR O EXPERT COMMAND", menuNumbers}, {"WR O Find", find},
    {"WR O Font name", nameOfFont}, {"WR O Font number", numberOfFont}, {"WR O GET ATTRIBUTES", getAttributes}, {"WR O GET MARGINS", getMargins}, {"WR O Get pack options", getPack}, {"WR O Get page", pageOf}, {"WR O GET PICTURE", getPicture},
    {"WR O GET PREFERENCES", getPreferences}, {"WR O GET RULER", getRuler}, {"WR O Get ScrollBars", getScrollbars}, {"WR O GET STYLESHEET", getStyle}, {"WR O GET TABS", getTabs}, {"WR O INSERT HYPHEN", insertHyphen}, {"WR O INSERT PICTURE", insertPicture},
    {"WR O Is Hyphen", isHyphen}, {"WR O LINE SPACING", lineSpacing}, {"WR O MENU STATUS", menuNumbers}, {"WR O MOVE PICTURE", movePicture}, {"WR O ON MENU", menuNumbers}, {"WR O OPTIONS", options}, {"WR O Page number", pageNumber},
    {"WR O PICTURE TO AREA", pictureToArea}, {"WR O Picture to offscreen area", pictureToOffscreen}, {"WR O REMOVE HYPHEN", removeHyphen}, {"WR O Replace", replace}, {"WR O RESIZE PICTURE", resizePicture}, {"WR O Save to picture", saveToPicture},
    {"WR O SET ATTRIBUTES", setAttributes}, {"WR O SET MARGINS", setMargins}, {"WR O SET PACK OPTIONS", setPack}, {"WR O SET PREFERENCES", setPreferences}, {"WR O SET STYLESHEET", setStyle}, {"WR O SET TABS", setTabs},
    {"WR O STATISTICS", statistics}, {"WR O STRUCTURE ACCESS", structureAccess}, {"WR O TEXT ALIGNMENT", alignment}};
}  // namespace
std::span<const Command> obsoleteHandlers() { return kCommands; }
}  // namespace wr::detail
