// Area control, area options, whole areas, errors, events and colours.
#include "Internal.h"
#include <algorithm>
#include <cmath>

namespace wr {

// The columns of a page, along the line, and which one holds a line.
static std::int32_t columnOf(const Section& s, const Page& p, const LineBox& l) {
    if (s.columns < 2) return 0;
    double u, v, start;
    Layout::logical(p.writing, p.width, {p.text.x, p.text.y}, u, v);
    start = p.writing == Writing::horizontal ? p.text.x : p.text.y;
    return std::clamp(std::int32_t(std::floor((l.box0 - start + 0.5) / (textWidth(s) + s.columnSpace))), 0, s.columns - 1);
}
Place placeOf(Area& a, std::int32_t position, bool lineEnd) {
    LayoutPtr l = a.layout();
    auto spot = l->find(a.selection.story, position, lineEnd);
    if (spot.page < 0 || spot.line < 0) return {};
    const Page& body = l->page(spot.page);
    const PagePtr margin = spot.margin ? l->margins(spot.page) : nullptr;
    const Page& p = margin ? *margin : body;
    const Section& s = *a.document.sections[std::size_t(body.section)];
    const LineBox& at = p.lines[std::size_t(spot.line)];
    std::int32_t column = spot.margin ? 0 : columnOf(s, body, at), line = 0;
    for (std::int32_t i = 0; i <= spot.line; ++i) { const LineBox& k = p.lines[std::size_t(i)]; if (k.story == at.story && !k.repeat && (spot.margin || columnOf(s, body, k) == column)) ++line; }
    return {body.number, column + 1, line, position - l->startOf(spot) - at.from + 1};
}

namespace detail {
namespace {

void scrollToSelection(Ctx& c) { Area& a = c.look(); if (a.updates) { ++a.scrolls; AreaPtr p = c.area; c.unlocked([&] { c.host.redraw(*p); return 0; }); } }
void executeCommand(Ctx& c) {
    c.open();
    std::int32_t n = c.i(1), panel = 0;
    AreaPtr a = c.area;
    Err e = c.unlocked([&] { return runCommand(c.host, a, n, &panel); });
    check(e);
    if (panel) { require(!a->offscreen, Err::needsForm); requestPanel(*a, panel); }
}
void commandInfo(Ctx& c) {
    Area& a = c.look();
    CommandState s = commandState(c.host, a, c.i(1));
    require(s.known, Err::command);
    c.out(2, s.applied); c.out(3, s.value); c.out(4, commandName(interfaceLanguage(c.host, a), c.i(1))); c.out(5, std::int32_t(s.enabled && !a.lockedCommands.count(c.i(1))));
}
void getDocProperty(Ctx& c) { Property p = documentProperty(c.look(), c.i(1)); check(p.error); c.result(Arg{p.value}); }
void setDocProperty(Ctx& c) { check(setDocumentProperty(c.open(), c.i(1), c.d(2))); }
void lockCommand(Ctx& c) {
    Area& a = c.open();
    std::int32_t n = c.i(1);
    require(commandState(c.host, a, n).known, Err::command);
    if (c.i(2) == 1) a.lockedCommands.insert(n); else a.lockedCommands.erase(n);
}
void onCommand(Ctx& c) {
    if (c.i(0) == 0) { std::string m = c.s(1); Registry::shared().setDefaults([&](AreaOptions& o) { o.onCommand = m; }); return; }
    c.look().options.onCommand = c.s(1);
}
void getOnCommand(Ctx& c) {
    std::string m = c.i(0) == 0 ? "" : c.look().options.onCommand;
    c.result(Arg{m.empty() ? Registry::shared().defaults().onCommand : m});
}
void redraw(Ctx& c) { Area& a = c.look(); ++a.redraws; AreaPtr p = c.area; c.unlocked([&] { c.host.redraw(*p); return 0; }); }
void updateMode(Ctx& c) { Area& a = c.open(); std::int32_t m = c.i(1); require(m == 0 || m == 1, Err::parameter2); a.updates = m == 1; }

void buildPreview(Ctx& c) {
    Area& a = c.look();
    LayoutPtr l = a.layout();
    std::int32_t page = -1;
    for (std::int32_t i = 0; i < l->pages(); ++i) if (l->page(i).number == c.i(1)) { page = i; break; }
    require(page >= 0, Err::page);
    int kind = a.options.get(areaProp::previewFormat);
    auto out = c.unlocked([&]() -> Result<Bytes> {
        PageLook look;
        look.references = l->references();
        if (kind == 3) { PdfOptions o; o.first = o.last = page; return writePdf({l}, o); }
        if (kind == 1) return pageJpeg(*l, page, 300 / 72.0, look);
        if (kind == 2) return pageSvg(*l, page, look);
        return pagePng(*l, page, 300 / 72.0, look);
    });
    check(out.error);
    c.result(Arg{Picture{std::move(out.value)}});
}
void getAreaProperty(Ctx& c) {
    int p = c.i(1);
    require(AreaOptions::known(p), Err::option);
    AreaOptions o = c.i(0) == 0 ? Registry::shared().defaults() : c.look().options;
    c.out(2, o.get(p));
    c.out(3, p == areaProp::buttonTitle ? o.buttonTitle : p == areaProp::windowTitle ? o.windowTitle : std::string());
}
void setAreaProperty(Ctx& c) {
    int p = c.i(1);
    std::int32_t v = c.i(2);
    require(AreaOptions::known(p), Err::option);
    require(AreaOptions::valid(p, v), Err::optionValue);
    auto set = [&](AreaOptions& o) {
        o.set(p, v);
        if (p == areaProp::buttonTitle) o.buttonTitle = v ? c.s(3) : "";
        if (p == areaProp::windowTitle) o.windowTitle = v ? c.s(3) : "";
    };
    if (c.i(0) == 0) { require(p != areaProp::modified && p != areaProp::fixedPrintSize, Err::option); Registry::shared().setDefaults(set); return; }
    Area& a = c.open();
    set(a.options);
    if (p == areaProp::zoom) a.fit = 0;
    if (p == areaProp::allowUndo && !v) a.forgetSteps();
    if (p == areaProp::spelling) { Registry::shared().setDefaults(set); for (const AreaPtr& o : Registry::shared().all()) if (o != c.area && o->mutex.try_lock()) { o->options.set(p, v); o->mutex.unlock(); } }       // one switch (SPL-4)
}
void cursorCoordinates(Ctx& c) {
    Area& a = c.look();
    LayoutPtr l = a.layout();
    auto k = l->caret(a.selection.story, a.selection.caret, a.selection.lineEnd);
    double height = k.vertical ? k.rect.width : k.rect.height;
    if (ObjectPtr o = a.selectedObject(); o && o->kind == Object::Kind::picture) height = o->height;
    c.out(1, std::round(a.toUnit(k.rect.x) * 1e6) / 1e6); c.out(2, std::round(a.toUnit(k.rect.y) * 1e6) / 1e6); c.out(3, std::round(a.toUnit(height) * 1e6) / 1e6);
}
void cursorPosition(Ctx& c) { Area& a = c.look(); Place p = placeOf(a, a.range().first); c.out(1, p.page); c.out(2, p.column); c.out(3, p.line); c.out(4, p.position); }
void setCursorPosition(Ctx& c) {
    Area& a = c.open();
    LayoutPtr l = a.layout();
    std::int32_t page = -1;
    for (std::int32_t i = 0; i < l->pages(); ++i) if (l->page(i).number == c.i(1)) { page = i; break; }
    require(page >= 0, Err::page);
    const Page& body = l->page(page);
    const Section& s = *a.document.sections[std::size_t(body.section)];
    bool margin = a.selection.story.frame != frameText;
    PagePtr m = margin ? l->margins(page) : nullptr;
    const Page& p = margin ? *m : body;
    require(c.i(2) >= 1 && c.i(2) <= (margin ? 1 : s.columns), Err::column);
    std::int32_t line = 0;
    for (std::size_t i = 0; i < p.lines.size(); ++i) {
        const LineBox& k = p.lines[i];
        if (k.repeat || (margin ? !(p.stories[k.story] == a.selection.story) : k.story != 0 || columnOf(s, body, k) != c.i(2) - 1)) continue;
        if (++line != c.i(3)) continue;
        std::int32_t n = c.i(4) - 1;
        require(n >= 0 && n <= k.to - k.from, Err::selectPosition);
        std::int32_t at = k.start + (margin ? 0 : l->shift(page)) + k.from + n;
        a.select(at, at, n > 0 && n == k.to - k.from && k.wrapped);
        return;
    }
    fail(Err::line);
}
void getFrame(Ctx& c) { c.result(Arg{c.look().selection.story.frame}); }
void setFrame(Ctx& c) {
    Area& a = c.open();
    std::int32_t f = c.i(1);
    require(f >= 0 && f < frameCount, Err::frame);
    if (f && a.view[docProp::viewMode] != 0) a.view[docProp::viewMode] = 0;
    StoryRef s;
    if (f) { s.frame = f; s.section = a.caretSection(); }
    a.selectStory(s);
}
void textAccess(Ctx& c) {
    Area& a = c.open();
    std::int32_t m = c.i(1);
    require(m == 0 || m == 1, Err::parameter2);
    a.readOnly = m == 1;
    if (m == 1) a.view[docProp::menuBar] = a.view[docProp::rulers] = a.view[docProp::statusBar] = 0;
}

// savedDoc: 1 the document counts as saved, 0 the user is asked, omitted: by the option.
void noteSaved(Ctx& c, Area& a, std::size_t k) { if (c.given(k) && c.i(k) == 1) a.options.set(areaProp::modified, 0); }
void areaToBlob(Ctx& c) { Area& a = c.look(); Bytes b = areaBytes(a, a.options.get(areaProp::savePreview) != 0); noteSaved(c, a, 1); c.result(Arg{std::move(b)}); }
void areaToPicture(Ctx& c) {
    Area& a = c.look();
    bool preview = c.given(2) ? c.i(2) != 0 : true;
    Bytes doc = areaBytes(a, false), png = preview ? previewPng(a) : Bytes{};
    if (png.empty()) { static const std::uint8_t clear[4] = {0, 0, 0, 0}; png = encodePixels(clear, 1, 1, 4, 1).value; }
    noteSaved(c, a, 1);
    c.result(Arg{Picture{embedInPng(png, doc)}});
}
void blobToArea(Ctx& c) {
    c.open();
    AreaPtr a = c.area;
    const Bytes& b = c.blob(1);
    std::string text;
    Err e = c.unlocked([&] { return openBytes(c.host, a, b, Format::unknown, Origin::code, &text); });
    if (e != Err::ok) fail(e, text);
}
void pictureToArea(Ctx& c) {
    c.open();
    AreaPtr a = c.area;
    Bytes b = documentInPng(c.picture(1));
    require(!b.empty(), Err::noDocument);
    std::string text;
    Err e = c.unlocked([&] { return openBytes(c.host, a, b, Format::native, Origin::code, &text); });
    if (e != Err::ok) fail(e, text);
}
void deleteArea(Ctx& c) {
    AreaPtr a = Registry::shared().get(c.i(0));
    require(a && a->offscreen, Err::area);
    Registry::shared().remove(a->id);
}
void newArea(Ctx& c) { c.result(Arg{Registry::shared().create(true)->id}); }

void count(Ctx& c) { std::int32_t n = countOf(c.look(), c.i(1)); require(n >= 0, Err::statistic); c.result(Arg{n}); }
void fontsToArray(Ctx& c) { c.out(0, Arg{TextArray{fontFamilies()}}); }
void onError(Ctx& c) { setErrorMethod(c.s(0)); }
void onEvent(Ctx& c) {
    std::int32_t e = c.i(1);
    std::string m = c.s(2);
    require(e == event::all || event::known(e), Err::event);
    auto set = [&](AreaOptions& o) { if (e != event::all) o.onEvent[e] = m; else for (std::int32_t k = event::key; k <= event::timer; ++k) if (event::original(k)) o.onEvent[k] = m; };
    if (c.i(0) == 0) return Registry::shared().setDefaults(set);
    set(c.look().options);
}
void getOnEvent(Ctx& c) {
    std::int32_t e = c.i(1);
    require(event::known(e), Err::event);
    auto of = [&](const AreaOptions& o) { auto i = o.onEvent.find(e); return i == o.onEvent.end() ? std::string() : i->second; };
    std::string m = c.i(0) == 0 ? "" : of(c.look().options);
    c.result(Arg{m.empty() ? of(Registry::shared().defaults()) : m});
}
void colorToRgb(Ctx& c) { std::int32_t v = std::max(0, c.i(0)); c.out(1, (v >> 16 & 255) * 257); c.out(2, (v >> 8 & 255) * 257); c.out(3, (v & 255) * 257); }
void rgbToColor(Ctx& c) {
    std::int32_t v = 0;
    for (std::size_t k = 0; k < 3; ++k) { std::int32_t x = c.i(k); require(x >= 0 && x <= 65535, Err(std::int32_t(Err::parameter1) + std::int32_t(k))); v = v << 8 | (x + 128) / 257; }
    c.result(Arg{v});
}
void mouseToSelection(Ctx& c) {
    Area& a = c.look();
    LayoutPtr l = a.layout();
    // Coordinates of the page; a form area maps them to its view first.
    Point p{c.d(1), c.d(2)};
    std::int32_t page = 0;
    if (a.offscreen || !a.toPage) { p.x *= a.offscreen ? a.unit() : 1; p.y *= a.offscreen ? a.unit() : 1; }
    else page = a.toPage(p);
    auto h = l->hit(std::clamp(page, 0, l->pages() - 1), p, &a.selection.story);
    bool picture = false;
    std::int32_t first = h.position, last = h.position;
    if (h.object >= 0) {
        const Flat& f = a.flat();
        const Entry& e = f.entries()[f.indexAt(h.object)];
        ObjectPtr o = h.object - e.start < e.paragraph->length() ? e.paragraph->objectAt(h.object - e.start) : nullptr;
        if (o) { first = h.object; last = first + 1; picture = o->kind == Object::Kind::picture; }
    }
    c.out(3, first); c.out(4, last);
    c.result(Arg{std::int32_t(picture)});
}

const Command kCommands[] = {
    {"WR SCROLL TO SELECTION", scrollToSelection}, {"WR EXECUTE COMMAND", executeCommand}, {"WR GET COMMAND INFO", commandInfo}, {"WR Get doc property", getDocProperty}, {"WR SET DOC PROPERTY", setDocProperty},
    {"WR LOCK COMMAND", lockCommand}, {"WR ON COMMAND", onCommand}, {"WR Get on command method", getOnCommand}, {"WR REDRAW", redraw}, {"WR UPDATE MODE", updateMode}, {"WR Build preview", buildPreview},
    {"WR GET AREA PROPERTY", getAreaProperty}, {"WR SET AREA PROPERTY", setAreaProperty}, {"WR GET CURSOR COORDINATES", cursorCoordinates}, {"WR GET CURSOR POSITION", cursorPosition}, {"WR SET CURSOR POSITION", setCursorPosition},
    {"WR Get frame", getFrame}, {"WR SET FRAME", setFrame}, {"WR TEXT ACCESS", textAccess}, {"WR Area to blob", areaToBlob}, {"WR Area to picture", areaToPicture}, {"WR BLOB TO AREA", blobToArea}, {"WR PICTURE TO AREA", pictureToArea},
    {"WR DELETE OFFSCREEN AREA", deleteArea}, {"WR New offscreen area", newArea}, {"WR Count", count}, {"WR FONTS TO ARRAY", fontsToArray}, {"WR ON ERROR", onError}, {"WR ON EVENT", onEvent}, {"WR Get on event method", getOnEvent},
    {"WR COLOR TO RGB", colorToRgb}, {"WR RGB to color", rgbToColor}, {"WR Mouse to selection", mouseToSelection}};
}  // namespace
std::span<const Command> areaHandlers() { return kCommands; }
}  // namespace detail
}  // namespace wr
