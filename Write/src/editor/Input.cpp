// Mouse and keyboard in the pages.
#include "EditorImpl.h"
#include <algorithm>
#include <span>
#include <cmath>

namespace wr::ui {

std::int32_t flags(std::uint32_t m) { return (m & shift ? withShift : 0) | (m & option ? withAlt : 0) | (m & command ? withCommand : 0) | (m & control ? withControl : 0); }

namespace {
struct Shortcut { char16_t key; std::uint32_t modifiers; std::int32_t command; };
// Those of the system come first: they are the ones that menus show. Then those of the original, where they are free.
const Shortcut kMac[] = {{u'{', command | shift, 711}, {u'|', command | shift, 712}, {u'}', command | shift, 713}, {u'f', command | option, 210}, {u'\u0192', command | option, 210}};
const Shortcut kWindows[] = {{u'y', command, 2}, {u'l', command, 711}, {u'e', command, 712}, {u'r', command, 713}, {u'j', command, 714}, {u'h', command, 210}};
const Shortcut kShortcuts[] = {{u'z', command, 1}, {u'z', command | shift, 2}, {u'y', command, 2}, {u'x', command, 3}, {u'c', command, 4}, {u'v', command, 5}, {u'a', command, 7}, {u'n', command, 101}, {u'o', command, 102},
    {u's', command, 103}, {u's', command | shift, 104}, {u'p', command, 108}, {u'f', command, 208}, {u'g', command, 209}, {u'h', command | shift, 210}, {u'b', command, 502}, {u'i', command, 503}, {u'u', command, 521},
    {u'l', command | shift, 711}, {u'e', command | shift, 712}, {u'r', command | shift, 713}, {u'j', command | shift, 714}, {u'k', command, 413}, {u'm', command | shift, 20}, {u'8', command | shift, 316}};
const Shortcut* shortcut(const std::function<bool(const Shortcut&)>& is) {
    std::span<const Shortcut> own = convention() == Convention::mac ? std::span<const Shortcut>(kMac) : std::span<const Shortcut>(kWindows);
    for (const Shortcut& s : own) if (is(s)) return &s;
    for (const Shortcut& s : kShortcuts) if (is(s)) return &s;
    return nullptr;
}
}
Convention& convention() {
#if defined(_WIN32)
    static Convention c = Convention::windows;
#else
    static Convention c = Convention::mac;
#endif
    return c;
}
std::int32_t shortcutCommand(char16_t c, std::uint32_t m) {
    if (c >= u'A' && c <= u'Z') c = char16_t(c + 32);
    const Shortcut* s = shortcut([&](const Shortcut& x) { return x.key == c && x.modifiers == (m & (command | shift | option)); });
    return s ? s->command : 0;
}
std::string shortcutText(std::int32_t c) {
    const Shortcut* s = shortcut([&](const Shortcut& x) { return x.command == c; });
    if (!s) return {};
    std::string key(1, char(s->key >= u'a' && s->key <= u'z' ? s->key - 32 : s->key));
    if (convention() == Convention::windows) return std::string("Ctrl+") + (s->modifiers & shift ? "Shift+" : "") + key;
    bool typed = s->key == u'{' || s->key == u'}' || s->key == u'|';                  // Shift is part of the character
    return std::string(s->modifiers & option ? "\u2325" : "") + (s->modifiers & shift && !typed ? "\u21E7" : "") + "\u2318" + key;
}

// ---- where ------------------------------------------------------------------------------------------------------------------

std::optional<Layout::Hit> EditorImpl::hitAt(Point p, bool same) {
    if (!layout || outlineView()) return {};
    Point q;
    const Slot* s = slotAt(pane(), p, q);
    if (!s) return {};
    bool pages = area->view[docProp::viewMode] == 0 && !area->view[docProp::draft];
    static const StoryRef body;
    const StoryRef* only = same ? &area->selection.story : pages ? nullptr : &body;    // headers can only be edited in the page view
    return layout->hit(s->page, q, only);
}
Range EditorImpl::wordAt(std::int32_t at) const {
    const Flat& f = area->flat();
    const Entry& e = f.entries()[f.indexAt(at)];
    std::int32_t in = std::clamp(at - e.start, 0, e.paragraph->length());
    auto w = textBreaks().words(e.paragraph->text, languageTagOf(area->document.settings.language));
    for (std::size_t i = 1; i < w.size(); ++i) if (in < w[i] || i + 1 == w.size()) {
        std::int32_t last = w[i];
        while (last < e.paragraph->length() && e.paragraph->text[std::size_t(last)] == u' ' && wordCharacter(e.paragraph->text[std::size_t(w[i - 1])])) ++last;       // KEEP-8
        return {e.start + w[i - 1], e.start + last};
    }
    return {at, at};
}
Range EditorImpl::paragraphAt(std::int32_t at) const {
    const Flat& f = area->flat();
    const Entry& e = f.entries()[f.indexAt(at)];
    return {e.start, std::min(f.length(), e.start + e.paragraph->length() + 1)};
}
Range EditorImpl::lineAt(std::int32_t at, bool lineEnd) const {
    auto s = layout->find(area->selection.story, at, lineEnd);
    if (s.page < 0 || s.line < 0) return {at, at};
    const LineBox& l = layout->line(s);
    std::int32_t start = layout->startOf(s);
    return {start + l.from, start + l.to};
}
std::optional<std::int32_t> EditorImpl::columnBorder(Point p, CellRef& where, double& w) {
    if (area->locked() || outlineView() || vertical()) return {};
    Point q;
    const Slot* s = slotAt(pane(), p, q);
    if (!s) return {};
    const Page& g = layout->page(s->page);
    for (const CellBox& c : g.cells) {
        Rect r = Layout::physical(c.writing, g.width, c.u, c.v, c.width, c.height);
        if (q.y < r.y || q.y > r.bottom() || std::fabs(q.x - r.right()) * zoom > 4) continue;
        auto at = cellAt(area->document, g.stories[c.story], c.start + (c.story ? 0 : layout->shift(s->page)));
        const Table* t = at ? tableAt(area->document, g.stories[c.story], at->table) : nullptr;
        if (!t || !(g.stories[c.story] == area->selection.story)) continue;
        std::int32_t column = c.column + t->rows[std::size_t(c.row)].cells[std::size_t(c.column)].colSpan - 1;
        if (std::size_t(column) >= t->columns.size()) continue;
        where = *at;
        w = t->columns[std::size_t(column)];
        return column;
    }
    return {};
}

// ---- the mouse ------------------------------------------------------------------------------------------------------------------

bool EditorImpl::handle(const Input& e) {
    using T = Input::Type;
    held = e.modifiers;
    if (e.type != T::mouseMove) { dirty = true; tipOff = true; }
    switch (e.type) {
        case T::mouseDown:
            pointer = pressed = e.at;
            lastBlink = Clock::now();
            if (!marked.empty()) {                // the composition is kept where it is (IME-5), then the click counts
                type(std::exchange(marked, {}), true);
                post([this, e](Host&) { std::lock_guard g(area->mutex); arrange(); down(e); });
                return true;
            }
            down(e);
            return true;
        case T::mouseMove: move(e); return true;
        case T::mouseUp: up(e); return true;
        case T::wheel: {
            if (!menus.empty()) return true;
            if (panel && panelBox.contains(e.at)) {
                for (Control& c : panel->controls) if (c.role == Control::Role::list && controlRect(c).contains(e.at) && double(c.options.size()) * kRowHeight > c.rect.height) { c.scroll = std::clamp(c.scroll - e.dy, 0.0, double(c.options.size()) * kRowHeight + 4 - c.rect.height); return true; }
                panel->scroll = std::clamp(panel->scroll - e.dy, 0.0, std::max(0.0, panel->height + 52 - panelBox.height));
                return true;
            }
            for (int i = 0; i < paneCount; ++i) if (panes[std::size_t(i)].rect.contains(e.at)) activePane = i;
            if (e.modifiers & (command | control)) { if (area->options.get(areaProp::gestureZoom)) setZoom(zoom * 100 * std::pow(1.0015, e.dy), e.at); return true; }
            Pane& p = pane();
            double dx = e.dx, dy = e.dy;
            if (vertical() && dx == 0 && extent.height * zoom <= p.rect.height) std::swap(dx, dy);        // a plain wheel follows the columns
            p.x -= dx;
            p.y -= dy;
            clampScroll();
            return true;
        }
        case T::magnify:
            if (area->options.get(areaProp::gestureZoom)) { setZoom(zoom * 100 * e.dy, e.at); tellPinch = true; }
            return true;
        case T::focusIn: focused = true; lastBlink = Clock::now(); tellActive = active = true; return true;
        case T::focusOut:
            if (!marked.empty()) { std::u16string s = std::exchange(marked, {}); type(s, true); }                // the composition is kept (IME-5)
            focused = false;
            tellActive = true; active = false;
            menus.clear();
            return true;
        case T::marked: marked = e.text; markedCaret = e.caretInMarked; clause = {std::max(0, e.clause.first), std::min(e.clause.last, std::int32_t(marked.size()))}; if (clause.last < clause.first) clause = {}; lastBlink = Clock::now(); if (!marked.empty() && !panel) reveal(); return true;
        case T::text: {
            lastBlink = Clock::now();
            if (!menus.empty()) return menuKey(e);
            if (panel && panel->focus >= 0) { marked.clear(); if (panelKey(e)) return true; if (!(e.modifiers & command)) return true; }
            if (e.modifiers & command) {
                if (std::int32_t c = e.text.empty() ? 0 : shortcutCommand(e.text[0], e.modifiers)) { execute(c); return true; }
                if ((e.modifiers & shift) && !e.text.empty()) {                  // of a style sheet
                    std::string k = toUtf8(e.text);
                    for (std::size_t i = 0; i < area->document.styles.size(); ++i) if (area->document.styles[i].shortcut == k) { applyStyle(*area, std::int32_t(i) + 1); return true; }
                }
                return false;
            }
            bool composed = !marked.empty() || e.text.size() > 2 || (!e.text.empty() && e.text[0] >= 0x2E80);
            marked.clear();
            type(e.text, composed);
            return true;
        }
        case T::key: lastBlink = Clock::now(); return key(e);
    }
    return false;
}

void EditorImpl::down(const Input& e) {
    if (menuPointer(e)) return;
    for (const Control& c : chrome) if (c.visible && c.rect.contains(e.at)) {
        if (!c.enabled) return;
        pressedId = c.id;
        if (c.role == Control::Role::menu || c.role == Control::Role::choice) { openMenu(c.id, menuFor(c.command), c.rect); return; }
        if (c.role == Control::Role::slider) { drag = Drag::slider; dragId = c.id; move(e); return; }
        drag = Drag::button;
        return;
    }
    if (panel && panelBox.contains(e.at)) { panelPointer(e); return; }
    if ((ruler.contains(e.at) || sideRuler.contains(e.at)) && rulerDown(e)) return;
    for (int i = 0; i < paneCount; ++i) {
        const Pane& p = panes[std::size_t(i)];
        for (bool v : {true, false}) {
            Rect t = thumb(p, v);
            if (!t.width) continue;
            Rect track = v ? Rect{t.x, p.rect.y, t.width, p.rect.height} : Rect{p.rect.x, t.y, p.rect.width, t.height};
            if (!track.contains(e.at)) continue;
            activePane = i;
            if (t.contains(e.at)) { drag = v ? Drag::vThumb : Drag::hThumb; dragValue = v ? p.y : p.x; }
            else if (v) pane().y += e.at.y < t.y ? -p.rect.height * 0.9 : p.rect.height * 0.9;
            else pane().x += e.at.x < t.x ? -p.rect.width * 0.9 : p.rect.width * 0.9;
            return;
        }
    }
    if (!canvas.contains(e.at)) return;
    if (panes[0].rect.right() + 5 >= e.at.x && e.at.x >= panes[0].rect.right() && splitX > 0) { drag = Drag::splitX; return; }
    if (panes[0].rect.bottom() + 5 >= e.at.y && e.at.y >= panes[0].rect.bottom() && splitY > 0) { drag = Drag::splitY; return; }
    for (int i = 0; i < paneCount; ++i) if (panes[std::size_t(i)].rect.contains(e.at)) activePane = i;
    if (panel) panel->focus = -1;                 // the keyboard goes back to the text; the panel stays
    area->endTyping();
    goal.reset();
    if (outlineView()) {
        auto all = headings();
        std::int32_t row = std::int32_t((e.at.y - pane().rect.y + pane().y) / 26);
        if (row < 0 || std::size_t(row) >= all.size()) return;
        area->selectStory({});
        area->select(all[std::size_t(row)].position, all[std::size_t(row)].position);
        if (e.clicks > 1) { setDocumentProperty(*area, docProp::viewMode, 0); ++area->scrolls; return; }
        if (!area->locked()) { drag = Drag::outline; dragRange = {all[std::size_t(row)].position, all[std::size_t(row)].end}; }
        return;
    }
    bool inPage = false;
    std::int32_t page = 0;
    if (auto box = selectedBox(pane(), inPage, page); box && !e.right && !area->locked()) {
        auto h = handles(*box);
        for (std::size_t i = 0; i < 8; ++i) if (Rect g{h[i].x - 2, h[i].y - 2, 12, 12}; g.contains(e.at)) { drag = inPage ? Drag::sizePicture : Drag::sizeObject; grip = std::int32_t(i); dragRect = *box; return; }
        if (inPage && box->contains(e.at)) { drag = Drag::picture; dragRect = *box; return; }
    }
    CellRef cell;
    if (double w = 0; !e.right && e.clicks == 1) if (auto c = columnBorder(e.at, cell, w)) { drag = Drag::column; dragIndex = *c; dragValue = w; return; }
    // Pictures in the page: those in front first. Command reaches what is behind the text.
    Point q;
    if (const Slot* s = slotAt(pane(), e.at, q); s && area->view[docProp::pictures]) for (bool behind : {false, true}) {
        if (behind && !(e.modifiers & command)) continue;
        for (std::size_t i = area->document.pictures.size(); i-- > 0;) {
            const PagePicture& x = area->document.pictures[i];
            if (x.behind != behind || !showsPicture(area->document, layout->page(s->page), x) || !Rect{x.x, x.y, x.width, x.height}.contains(q)) continue;
            area->selection.picture = x.id;
            std::int32_t f = flags(e.modifiers);
            if (e.right) { Point at = e.at; post([this, f, at](Host& h) { if (fire(h, area, event::rightClick, 3, f, eventInfo("rightClick", "picture"))) return; std::lock_guard g(area->mutex); contextMenu(at); }); return; }
            if (e.clicks == 2) { post([this](Host&) { std::lock_guard g(area->mutex); openPanel(kPicturePanel); }); return; }
            post([this, f](Host& h) { fire(h, area, event::singleClick, 0, f, eventInfo("click", "picture")); });
            if (!area->locked()) { drag = Drag::picture; dragRect = screen(pane(), *s, {x.x, x.y, x.width, x.height}); }
            return;
        }
    }
    area->selection.picture.clear();
    auto hit = hitAt(e.at, false);
    if (!hit) return;
    clickText(e, *hit);
}
void EditorImpl::clickText(const Input& e, const Layout::Hit& hit) {
    std::int32_t f = flags(e.modifiers);
    ObjectPtr o;
    if (hit.object >= 0) {
        Flat other(area->document, hit.story);
        const Entry& p = other.entries()[other.indexAt(hit.object)];
        o = p.paragraph->objectAt(hit.object - p.start);
    }
    bool reference = o && (o->reference() || o->kind == Object::Kind::dateTime || o->kind == Object::Kind::pageNumber || o->kind == Object::Kind::pageCount);
    if (!(hit.story == area->selection.story)) area->selectStory(hit.story);
    Range now = area->range();
    if (e.right) {
        if (hit.position < now.first || hit.position > now.last || now.empty()) area->select(hit.position, hit.position, hit.lineEnd);
        std::int32_t where = o && o->kind == Object::Kind::picture ? 3 : hit.story.frame == frameText ? 2 : 1;
        Point at = e.at;
        post([this, f, at, where](Host& h) {
            if (fire(h, area, event::rightClick, where, f, eventInfo("rightClick", where == 3 ? "picture" : where == 1 ? "header" : "text", area->selection.caret, f))) return;
            std::lock_guard g(area->mutex);
            contextMenu(at);
        });
        return;
    }
    clicks = std::min(e.clicks, 3);
    auto select = [this, e, hit, now, o, reference] {
        std::int32_t at = hit.position;
        Point q;
        const Slot* s = slotAt(pane(), e.at, q);
        bool margin = s && !hit.onText && !vertical() && q.x < layout->page(s->page).text.x - 2 && hit.story.frame == frameText;          // KEEP-8
        if (e.modifiers & shift) { area->select(area->selection.anchor, at, hit.lineEnd); drag = Drag::select; return; }
        if (margin && clicks < 3) { dragRange = clicks == 1 ? lineAt(at, hit.lineEnd) : paragraphAt(at); area->select(dragRange.first, dragRange.last, clicks == 1); drag = clicks == 1 ? Drag::lines : Drag::paragraphs; return; }
        if (clicks == 1) {
            if (hit.object >= 0 && o && (reference || o->kind == Object::Kind::picture || o->kind == Object::Kind::html || o->kind == Object::Kind::rtf)) { area->select(hit.object, hit.object + 1); drag = Drag::maybeText; dragIndex = -1; return; }
            if (hit.onText && at >= now.first && at <= now.last && !now.empty() && !area->locked() && area->options.get(areaProp::allowDrag)) { drag = Drag::maybeText; dragIndex = at; return; }
            area->select(at, at, hit.lineEnd);
            drag = Drag::select;
        } else if (clicks == 2) {
            if (hit.object >= 0 && o) { area->select(hit.object, hit.object + 1); if (o->kind == Object::Kind::picture) { post([this](Host&) { std::lock_guard g(area->mutex); openPanel(kPicturePanel); }); return; } execute(o->kind == Object::Kind::dateTime ? 401 : o->kind == Object::Kind::html || o->kind == Object::Kind::rtf ? 414 : 407); return; }      // KEEP-10
            dragRange = wordAt(at);
            area->select(dragRange.first, dragRange.last);
            drag = Drag::words;
        } else { dragRange = paragraphAt(at); area->select(dragRange.first, dragRange.last); drag = Drag::paragraphs; }
    };
    std::int32_t code = clicks == 1 ? event::singleClick : clicks == 2 ? event::doubleClick : event::tripleClick;
    auto info = eventInfo(clicks == 1 ? "click" : clicks == 2 ? "doubleClick" : "tripleClick", reference ? "reference" : "text", hit.position, f);
    if (reference) post([this, select, code, f, info](Host& h) { if (fire(h, area, code, 1, f, info)) return; std::lock_guard g(area->mutex); arrange(); select(); drag = Drag::none; });         // EVT-7
    else { select(); post([this, code, f, info](Host& h) { fire(h, area, code, 0, f, info); }); }
}
std::string EditorImpl::hover(const Input& e) {
    std::int32_t over = 0;
    std::string tip;
    for (const Control& c : chrome) if (c.visible && c.rect.contains(e.at)) { over = c.id; tip = c.name; if (std::string s = shortcutText(c.command); !s.empty() && !tip.empty()) tip += "  " + s; }
    if (panel && panelBox.contains(e.at)) for (const Control& c : panel->controls) if (controlRect(c).contains(e.at)) { over = 100000 + c.id; if (c.text.empty() && (c.role == Control::Role::button || c.role == Control::Role::toggle)) tip = c.name; }
    if (over != hot) { hot = over; dirty = true; }
    cursor = "arrow";
    linkUnder = -1;
    if (!over && !(panel && panelBox.contains(e.at)) && (ruler.contains(e.at) || sideRuler.contains(e.at))) {
        RulerPart r = rulerPart(e.at);
        if (r.kind == Drag::pageStart || r.kind == Drag::pageEnd) cursor = sideRuler.width > 0 ? "resize-ns" : "resize-ew";
        return rulerTip(r, true);
    }
    if (over || (panel && panelBox.contains(e.at)) || outlineView()) return tip;
    bool text = false;
    for (int i = 0; i < paneCount; ++i) text = text || panes[std::size_t(i)].rect.contains(e.at);
    if (!text) return tip;
    cursor = "ibeam";
    bool inPage = false;
    std::int32_t page = 0;
    if (auto b = selectedBox(pane(), inPage, page)) {
        auto h = handles(*b);
        for (std::size_t i = 0; i < 8; ++i) if (h[i].contains(e.at)) { cursor = i == 1 || i == 5 ? "resize-ns" : i == 3 || i == 7 ? "resize-ew" : i == 0 || i == 4 ? "resize-nwse" : "resize-nesw"; return tip; }
        if (inPage && b->contains(e.at)) { cursor = "move"; return tip; }
    }
    CellRef r;
    double w = 0;
    if (columnBorder(e.at, r, w)) { cursor = "resize-ew"; return tip; }
    auto hit = hitAt(e.at, false);
    if (!hit || !hit->onText) return tip;
    Flat f(area->document, hit->story);
    const Entry& p = f.entries()[f.indexAt(hit->position)];
    if (p.paragraph->length() && p.paragraph->runAt(std::min(hit->position - p.start + 1, p.paragraph->length())).link) { cursor = "hand"; linkUnder = hit->position; tip = p.paragraph->runAt(std::min(hit->position - p.start + 1, p.paragraph->length())).link->target; }
    return tip;
}
void EditorImpl::move(const Input& e) {
    bool moved = !(pointer == e.at);
    pointer = e.at;
    if (moved && !menus.empty()) { menuPointer(e); cursor = "arrow"; return; }
    auto drags = [&](Drag d, double least = 3) { return drag == d && std::hypot(e.at.x - pressed.x, e.at.y - pressed.y) >= least; };
    if (drag == Drag::maybeText && std::hypot(e.at.x - pressed.x, e.at.y - pressed.y) >= 4) {
        drag = Drag::text;
        std::int32_t f = flags(e.modifiers);
        post([this, f](Host& h) { if (fire(h, area, event::drag, 0, f, eventInfo("drag", "text", area->selection.caret, f))) { std::lock_guard g(area->mutex); drag = Drag::none; dropAt.reset(); } });
    }
    switch (drag) {
        case Drag::none: setTip(hover(e)); return;
        case Drag::select: case Drag::words: case Drag::lines: case Drag::paragraphs: {
            const Pane& p = pane();                                              // scrolls at the edge
            if (e.at.y < p.rect.y) pane().y -= std::min(30.0, p.rect.y - e.at.y); else if (e.at.y > p.rect.bottom()) pane().y += std::min(30.0, e.at.y - p.rect.bottom());
            if (e.at.x < p.rect.x) pane().x -= std::min(30.0, p.rect.x - e.at.x); else if (e.at.x > p.rect.right()) pane().x += std::min(30.0, e.at.x - p.rect.right());
            clampScroll();
            auto h = hitAt(e.at, true);
            if (!h) return;
            if (drag == Drag::select) { area->select(area->selection.anchor, h->position, h->lineEnd); dirty = true; return; }
            Range r = drag == Drag::words ? wordAt(h->position) : drag == Drag::lines ? lineAt(h->position, h->lineEnd) : paragraphAt(h->position);
            if (h->position < dragRange.first) area->select(dragRange.last, r.first); else area->select(dragRange.first, std::max(dragRange.last, r.last), drag == Drag::lines);
            dirty = true;
            return;
        }
        case Drag::text: {
            auto h = canvas.contains(e.at) ? hitAt(e.at, false) : std::nullopt;
            dropAt = h ? std::optional(h->position) : std::nullopt;
            if (h) dropStory = h->story;
            cursor = "move";
            dirty = true;
            return;
        }
        case Drag::outline: {
            if (!drags(Drag::outline, 4)) return;
            auto all = headings();
            std::int32_t row = std::clamp(std::int32_t(std::lround((e.at.y - pane().rect.y + pane().y) / 26)), 0, std::int32_t(all.size()));
            dropAt = std::size_t(row) < all.size() ? all[std::size_t(row)].position : Flat(area->document, {}).length();
            dirty = true;
            return;
        }
        case Drag::picture: case Drag::sizePicture: case Drag::sizeObject: {
            if (std::hypot(e.at.x - pressed.x, e.at.y - pressed.y) < 2) return;
            double dx = (e.at.x - pressed.x) / zoom, dy = (e.at.y - pressed.y) / zoom;
            pressed = e.at;
            auto size = [&](double& x, double& y, double& w, double& h, bool lock) {
                double left = grip == 0 || grip == 6 || grip == 7 ? dx : 0, right = grip == 2 || grip == 3 || grip == 4 ? dx : 0, top = grip <= 2 ? dy : 0, bottom = grip >= 4 && grip <= 6 ? dy : 0;
                double nw = std::max(4.0, w - left + right), nh = std::max(4.0, h - top + bottom), ratio = w > 0 ? h / w : 1;
                if (lock && grip % 2 == 0) nh = nw * ratio;
                if (left != 0) x += w - nw;
                if (top != 0) y += h - nh;
                w = nw; h = nh;
            };
            bool lock = !(e.modifiers & shift);
            std::int32_t group = 7000 + (drag == Drag::picture ? 0 : 1);
            if (drag == Drag::sizeObject) {
                ObjectPtr o = area->selectedObject();
                if (!o) return;
                Object n = *o;
                double x = 0, y = 0;
                size(x, y, n.width, n.height, lock && n.lockAspect);
                Range r = area->range();
                area->change("undo.picture", [&] { replaceObject(area->document, area->selection.story, r.first, std::make_shared<const Object>(std::move(n))); area->select(r.first, r.last); }, group);
            } else area->change("undo.picture", [&] {
                for (PagePicture& x : area->document.pictures) if (x.id == area->selection.picture) { if (drag == Drag::picture) { x.x += dx; x.y += dy; } else size(x.x, x.y, x.width, x.height, lock && x.lockAspect); }
            }, group);
            ++area->version;
            dirty = true;
            return;
        }
        case Drag::column: cursor = "resize-ew"; dirty = true; return;
        case Drag::tab: case Drag::leftMargin: case Drag::indent: case Drag::rightMargin: case Drag::pageStart: case Drag::pageEnd:
            rulerMove(e);
            tip = rulerTip({drag, dragIndex, 0}, true);                          // the value while it changes, at once
            tipOff = false; tipPainted = false;
            tipSince = Clock::now() - std::chrono::milliseconds(tooltipDelay());
            dirty = true;
            return;
        case Drag::splitX: splitX = std::clamp((e.at.x - canvas.x) / canvas.width, 0.0, 1.0); dirty = true; return;
        case Drag::splitY: splitY = std::clamp((e.at.y - canvas.y) / canvas.height, 0.0, 1.0); dirty = true; return;
        case Drag::vThumb: { Pane& p = pane(); double full = extent.height * zoom + 32; p.y = dragValue + (e.at.y - pressed.y) * full / std::max(1.0, p.rect.height); clampScroll(); dirty = true; return; }
        case Drag::hThumb: { Pane& p = pane(); double full = extent.width * zoom + 32; p.x = dragValue + (e.at.x - pressed.x) * full / std::max(1.0, p.rect.width); clampScroll(); dirty = true; return; }
        case Drag::slider: for (const Control& c : chrome) if (c.id == dragId) { double t = std::clamp((e.at.x - c.rect.x) / c.rect.width, 0.0, 1.0); setZoom(t < 0.5 ? 25 + t * 150 : 100 + (t - 0.5) * 600, {canvas.x + canvas.width / 2, canvas.y + canvas.height / 2}); } return;
        case Drag::field: case Drag::list: panelPointer(e); return;
        default: return;
    }
}
void EditorImpl::up(const Input& e) {
    Drag was = std::exchange(drag, Drag::none);
    std::int32_t id = std::exchange(pressedId, 0);
    if (!menus.empty()) { if (std::hypot(e.at.x - pressed.x, e.at.y - pressed.y) > 4) menuPointer(e); return; }
    switch (was) {
        case Drag::button:
            for (const Control& c : chrome) if (c.id == id && c.rect.contains(e.at)) {
                if (id == 951) { post([this](Host& h) { { std::lock_guard g(area->mutex); area->allowed = true; } if (Err x = computeReferences(h, area); x != Err::ok) reportError(h, area, x); }); return; }
                if (id == 952) { noticeClosed = true; return; }
                if (c.command) execute(c.command);
                return;
            }
            return;
        case Drag::maybeText:
            if (dragIndex >= 0) area->select(dragIndex, dragIndex);
            return;
        case Drag::text: {
            if (!dropAt) return;
            std::int32_t at = *std::exchange(dropAt, std::nullopt), f = flags(e.modifiers);
            StoryRef story = dropStory;
            bool copies = e.modifiers & copyModifier();
            post([this, at, f, story, copies](Host& h) {
                { std::lock_guard g(area->mutex); area->dropInfo = std::pair{story.frame, at}; }
                bool stopped = fire(h, area, event::drop, 0, f, eventInfo("drop", "text", at, f));
                std::lock_guard g(area->mutex);
                area->dropInfo.reset();
                Range r = area->range();
                bool same = story == area->selection.story;
                if (stopped || area->locked() || (same && at >= r.first && at <= r.last)) return;
                area->change("undo.move", [&] {
                    StoryRef from = area->selection.story;
                    Fragment piece = copyRange(area->document, from, r);
                    if (copies) renewIds(piece);
                    std::int32_t to = at, length = Flat(piece).length();
                    if (!copies) { eraseRange(area->document, from, r); if (same && to > r.last) to -= r.length(); }
                    if (!same) area->selectStory(story);
                    insertFragment(area->document, story, to, std::move(piece));
                    area->afterEdit(to + length);
                    area->select(to, to + length);
                });
            });
            return;
        }
        case Drag::outline: {
            if (!dropAt) return;
            std::int32_t at = *std::exchange(dropAt, std::nullopt);
            Range r = dragRange;
            Flat f(area->document, {});
            if (at >= r.first && at <= r.last) return;
            area->change("undo.move", [&] {
                bool tail = r.last >= f.length();                                // the last part has no paragraph mark after it
                Fragment piece = copyRange(area->document, {}, tail ? Range{std::max(0, r.first - 1), r.last} : r);
                Range gone = tail ? Range{std::max(0, r.first - 1), r.last} : r;
                bool end = at >= f.length();
                if (tail) piece = copyRange(area->document, {}, r);
                eraseRange(area->document, {}, gone);
                std::int32_t to = at > gone.last ? at - gone.length() : at;
                const Paragraph& first = *f.entries()[f.indexAt(r.first)].paragraph;
                Fragment mark = fragmentOfText(u"\r", first.runs[0], first.props);
                if (end) { to = insertFragment(area->document, {}, Flat(area->document, {}).length(), mark); insertFragment(area->document, {}, to, std::move(piece)); }
                else { std::int32_t after = insertFragment(area->document, {}, to, std::move(piece)); if (tail) insertFragment(area->document, {}, after, mark); }
                area->afterEdit(to);
            });
            return;
        }
        case Drag::column: {
            CellRef cell;
            double w = 0;
            Point p = pressed;
            if (auto c = columnBorder(p, cell, w)) {
                double d = (e.at.x - p.x) / zoom;
                std::size_t k = std::size_t(*c);
                area->change("undo.table", [&] {
                    updateTable(area->document, area->selection.story, cell.table, [&](Table& t) {
                        double left = t.columns[k];
                        t.columns[k] = std::max(10.0, left + d);
                        if (k + 1 < t.columns.size() && !(e.modifiers & shift)) t.columns[k + 1] = std::max(10.0, t.columns[k + 1] - (t.columns[k] - left));
                    });
                    ++area->version;
                });
            }
            return;
        }
        case Drag::picture: case Drag::sizePicture: case Drag::sizeObject: area->endTyping(); return;
        case Drag::tab: case Drag::leftMargin: case Drag::indent: case Drag::rightMargin: case Drag::pageStart: case Drag::pageEnd: { Input end = e; end.type = Input::Type::mouseUp; drag = was; rulerMove(end); drag = Drag::none; return; }
        case Drag::field: case Drag::list: { Input end = e; drag = was; panelPointer(end); drag = Drag::none; return; }
        case Drag::splitX: if (splitX < 0.06 || splitX > 0.94) splitX = 0; area->view[docProp::vSplitter] = splitX > 0; return;
        case Drag::splitY: if (splitY < 0.06 || splitY > 0.94) splitY = 0; area->view[docProp::hSplitter] = splitY > 0; return;
        case Drag::select:
            if (area->selection.empty() && linkUnder < 0) {
                auto h = hitAt(e.at, true);
                if (!h || !h->onText || clicks != 1) return;
                const Flat& f = area->flat();
                const Entry& p = f.entries()[f.indexAt(h->position)];
                if (!p.paragraph->length()) return;
                const Run& run = p.paragraph->runAt(std::min(h->position - p.start + 1, p.paragraph->length()));
                if (!run.link || !(area->locked() || (e.modifiers & ui::command))) return;                 // while editing, Command and a click follow it
                Link l = *run.link;
                std::string label = toUtf8(p.paragraph->text);
                post([this, l, label](Host& h2) { if (Err x = followLink(h2, area, l, label); x != Err::ok) reportError(h2, area, x); });
            }
            return;
        default: return;
    }
}

// ---- the keyboard ---------------------------------------------------------------------------------------------------------------

void EditorImpl::type(const std::u16string& s, bool composed) {
    if (s.empty() || area->locked() || outlineView()) return;
    if (panel && panel->focus >= 0) { Input e{Input::Type::text}; e.text = s; panelKey(e); return; }
    std::int32_t f = flags(held);
    post([this, s, composed, f](Host& h) {
        if (!composed) for (std::size_t i = 0; i < s.size(); ++i) {
            char32_t c = s[i];
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
            if (fire(h, area, event::key, std::int32_t(c), f, eventInfo("key", "text", area->selection.caret, f))) return;
        }
        std::lock_guard g(area->mutex);
        if (area->locked()) return;
        area->selection.picture.clear();
        area->change("undo.typing", [&] { area->insertText(s); }, 1);
        if (s == u" ") area->endTyping();         // a step for each word
        goal.reset();
        arrange();
        reveal();
    });
    if (composed) post([this, f](Host& h) { fire(h, area, event::composition, 0, f, eventInfo("composition", "text", area->selection.caret, f)); });
}
void EditorImpl::moveCaret(Key k, std::uint32_t m) {
    Selection& s = area->selection;
    const Flat& f = area->flat();
    const bool mac = convention() == Convention::mac, extend = m & shift, tall = writingAtCaret() != Writing::horizontal;
    s.picture.clear();
    std::int32_t at = s.caret, n = f.length();
    bool end = false;
    // Along the line or across it: in vertical text the arrows turn (JPN-3).
    if (tall && !(m & logical)) {
        bool rl = writingAtCaret() == Writing::verticalRl;
        k = k == Key::up ? Key::left : k == Key::down ? Key::right : k == Key::left ? (rl ? Key::down : Key::up) : k == Key::right ? (rl ? Key::up : Key::down) : k;
    }
    // What the modifiers mean on this system. macOS: Option for words and paragraphs, Command for the ends of the line and of
    // the text; Windows: Ctrl for words and paragraphs, Home and End for the line, with Ctrl for the text.
    const bool across = k == Key::up || k == Key::down;
    const bool rtl = !tall && !(m & logical) && f.entries()[f.indexAt(at)].paragraph->props->get(prop::rtl) != 0;
    bool far = m & (mac ? option : command), all = k == Key::home || k == Key::end ? mac || (m & command) : false;
    if (mac && (m & command)) {
        if (across) { k = k == Key::up ? Key::home : Key::end; all = true; }
        else if (k == Key::left || k == Key::right) k = (k == Key::left) != rtl ? Key::home : Key::end;
    }
    if (k == Key::left || k == Key::right) {
        goal.reset();
        bool back = k == Key::left;
        if (rtl) back = !back;
        if (!s.empty() && !extend && !far) at = back ? area->range().first : area->range().last;
        else at = far ? area->wordStop(at, !back, mac) : nextCluster(f, at, back);
    } else if (k == Key::home || k == Key::end) {
        goal.reset();
        if (all) at = k == Key::home ? 0 : n;
        else { Range r = lineAt(at, s.lineEnd); at = k == Key::home ? r.first : r.last; end = k == Key::end; if (auto spot = layout->find(s.story, r.first); k == Key::end && spot.page >= 0 && !layout->line(spot).wrapped) { end = false; const LineBox& l = layout->line(spot); if (l.to > l.from && !l.last) at = std::max(r.first, at - 1); } }
    } else if (far) {                             // the start and the end of the paragraph
        goal.reset();
        const Entry& e = f.entries()[f.indexAt(at)];
        std::size_t i = f.indexAt(at);
        if (k == Key::up) at = at > e.start ? e.start : i ? f.entries()[i - 1].start : 0;
        else if (!mac) at = i + 1 < f.entries().size() ? f.entries()[i + 1].start : n;       // Windows: the start of the next one
        else at = at < e.start + e.paragraph->length() ? e.start + e.paragraph->length() : i + 1 < f.entries().size() ? f.entries()[i + 1].start + f.entries()[i + 1].paragraph->length() : n;
    } else {
        bool down = k == Key::down;
        auto spot = layout->find(s.story, at, s.lineEnd);
        if (spot.page < 0) return;
        const LineBox& l = layout->line(spot);
        const Page& page = spot.margin ? *layout->margins(spot.page) : layout->page(spot.page);
        if (!goal) {
            auto c = layout->caretOn(spot, at - layout->startOf(spot));
            double u = 0, v = 0;
            Layout::logical(l.writing, layout->page(spot.page).width, {c.rect.x, c.rect.y}, u, v);
            goal = u;
        }
        // The nearest line across that reaches the goal; at the end of a column or page, the next one in the text.
        std::int32_t best = -1;
        double least = 1e9;
        for (std::size_t i = 0; i < page.lines.size(); ++i) {
            const LineBox& x = page.lines[i];
            if (x.story != l.story || x.repeat || *goal < x.box0 - 2 || *goal > x.box1 + 2) continue;
            double d = down ? x.v - l.v : l.v - x.v;
            if (d > std::min(l.height, x.height) * 0.4 && d < least) { least = d; best = std::int32_t(i); }
        }
        Layout::Spot to{spot.page, spot.margin, best};
        if (best < 0) {
            Range r = lineAt(at, s.lineEnd);
            std::int32_t next = down ? (l.wrapped ? r.last : r.last + (l.last ? 1 : 0)) : r.first - 1;
            if (next < 0) { area->select(extend ? s.anchor : 0, 0); return; }
            if (next > n) { area->select(extend ? s.anchor : n, n); return; }
            to = layout->find(s.story, next);
            if (to.page < 0 || to.line < 0) return;
        }
        bool wrapEnd = false;
        std::int32_t offset = layout->offsetAt(layout->line(to), *goal, wrapEnd);
        auto keep = goal;
        area->select(extend ? s.anchor : layout->startOf(to) + offset, layout->startOf(to) + offset, wrapEnd);
        goal = keep;
        return;
    }
    area->select(extend ? s.anchor : at, at, end);
}
bool EditorImpl::key(const Input& e) {
    if (!menus.empty()) return menuKey(e);
    if (panel) {
        if (e.key == Key::escape) { if (panel->at(panelCancel)) tellPanel(panelCancel); closePanel(); return true; }
        if (panel->focus >= 0) return panelKey(e);
    }
    if (outlineView()) {
        auto all = headings();
        std::size_t i = 0;
        while (i + 1 < all.size() && all[i + 1].position <= area->selection.caret) ++i;
        if (all.empty()) return false;
        if (e.key == Key::up && i) --i; else if (e.key == Key::down && i + 1 < all.size()) ++i; else if (e.key == Key::enter) { setDocumentProperty(*area, docProp::viewMode, 0); ++area->scrolls; return true; } else return false;
        area->selectStory({});
        area->select(all[i].position, all[i].position);
        return true;
    }
    if (e.key == Key::function || e.key == Key::none) return false;
    if (drag == Drag::text) { if (e.key == Key::escape) { drag = Drag::none; dropAt.reset(); } return true; }
    if (e.key == Key::escape) { if (!marked.empty()) { marked.clear(); return true; } if (area->selection.story.frame != frameText || !area->selection.story.note.empty()) { area->selectStory({}); ++area->scrolls; return true; } return false; }
    const bool mac = convention() == Convention::mac;
    if (mac && (e.key == Key::home || e.key == Key::end) && !(e.modifiers & (shift | command | option))) {      // scrolls to an end of the text
        Pane& p = pane();
        bool start = e.key == Key::home;
        if (vertical() && layout->page(0).writing == Writing::verticalRl) p.x = start ? 1e9 : 0; else if (vertical()) p.x = start ? 0 : 1e9;
        p.y = start ? 0 : 1e9;
        clampScroll();
        return true;
    }
    if (e.key == Key::pageUp || e.key == Key::pageDown) {                        // macOS: scrolls, the caret stays unless Option or Shift is down
        Pane& p = pane();
        const bool moves = !mac || (e.modifiers & (shift | option));
        double d = e.key == Key::pageUp ? -0.9 : 0.9, x = p.x, y = p.y;
        std::optional<Rect> caret;
        if (moves) { area->endTyping(); reveal(); x = p.x; y = p.y; caret = typingRect(p); }
        if (vertical()) p.x -= d * p.rect.width * (layout->page(0).writing == Writing::verticalRl ? 1 : -1); else p.y += d * p.rect.height;
        clampScroll();
        if (moves && caret) {                     // the caret keeps its place in the window; at an end of the text it goes there
            std::int32_t to = e.key == Key::pageUp ? 0 : area->flat().length();
            if (std::abs(p.x - x) + std::abs(p.y - y) > 1) {
                Point q{caret->x + caret->width / 2, caret->y + caret->height / 2};
                if (auto hit = hitAt(q, true)) to = hit->position;
            }
            const bool up = e.key == Key::pageUp;
            const std::int32_t from = area->selection.caret;
            if (up ? to < from : to > from) area->select(e.modifiers & shift ? area->selection.anchor : to, to);
            else moveCaret(up ? Key::up : Key::down, (e.modifiers & shift) | logical);      // nothing but empty page there: the next line, or the key would stay here for ever
            goal.reset();
            reveal();
        }
        return true;
    }
    static const std::unordered_map<int, std::int32_t> codes{{int(Key::left), 28}, {int(Key::right), 29}, {int(Key::up), 30}, {int(Key::down), 31}, {int(Key::enter), 13}, {int(Key::keypadEnter), 3}, {int(Key::tab), 9},
        {int(Key::backspace), 8}, {int(Key::del), 127}, {int(Key::home), 1}, {int(Key::end), 4}};
    auto code = codes.find(int(e.key));
    std::int32_t f = flags(e.modifiers);
    post([this, e, f, mac, c = code == codes.end() ? 0 : code->second](Host& h) {
        if (fire(h, area, event::key, c, f, eventInfo("key", "text", area->selection.caret, f))) return;
        std::int32_t late = 0;
        {
            std::lock_guard g(area->mutex);
            arrange();
            Area& a = *area;
            auto edit = [&](const char* label, const std::function<void()>& fn, std::int32_t group = 0) { if (!a.locked()) a.change(label, fn, group); goal.reset(); };
            switch (e.key) {
                case Key::left: case Key::right: case Key::up: case Key::down: case Key::home: case Key::end: a.endTyping(); moveCaret(e.key, e.modifiers); break;
                case Key::backspace: case Key::del:
                    if (!mac && e.key == Key::del && (e.modifiers & shift)) { if (!a.locked()) late = 3; break; }          // Windows: Shift + Delete cuts
                    if (!a.selection.picture.empty()) late = 6; else edit("undo.delete", [&] {
                        const bool forward = e.key == Key::del;
                        std::int32_t at = a.selection.caret, to = at;
                        if (e.modifiers & (mac ? option : ui::command)) to = a.wordStop(at, forward, mac);
                        else if (mac && (e.modifiers & ui::command)) {                    // to the start or the end of the line
                            Range line = lineAt(at, a.selection.lineEnd);
                            to = forward ? line.last : line.first;
                        }
                        a.eraseTo(to != at ? to : nextCluster(a.flat(), at, !forward));
                    }, 2);
                    break;
                case Key::enter: case Key::keypadEnter:
                    if (e.modifiers & ui::command) late = (e.modifiers & shift) && a.section().columns > 1 ? 410 : 406;
                    else edit("undo.typing", [&] { a.insertText(e.modifiers & shift ? u"\n" : u"\r"); }, 1);
                    break;
                case Key::tab: {
                    auto cell = cellAt(a.document, a.selection.story, a.selection.caret);
                    if (!cell || (e.modifiers & option)) { if (e.modifiers & shift) break; edit("undo.typing", [&] { a.insertText(u"\t"); }, 1); break; }
                    // To the next cell; after the last one, a new row.
                    const Flat& fl = a.flat();
                    auto in = [&](std::int32_t p) { auto x = cellAt(a.document, a.selection.story, p); return x && x->table == cell->table ? x : std::nullopt; };
                    bool back = e.modifiers & shift, found = false;
                    std::size_t i = fl.indexAt(a.selection.caret);
                    for (;;) {
                        if (back ? i == 0 : i + 1 >= fl.entries().size()) break;
                        i = back ? i - 1 : i + 1;
                        auto x = in(fl.entries()[i].start);
                        if (!x) break;
                        if (x->row == cell->row && x->column == cell->column) continue;
                        if (back) while (i > 0) { auto y = in(fl.entries()[i - 1].start); if (!y || y->row != x->row || y->column != x->column) break; --i; }
                        std::size_t last = i;
                        while (last + 1 < fl.entries().size()) { auto y = in(fl.entries()[last + 1].start); if (!y || y->row != x->row || y->column != x->column) break; ++last; }
                        a.select(fl.entries()[i].start, fl.entries()[last].start + fl.entries()[last].paragraph->length());
                        found = true;
                        break;
                    }
                    if (found || back) break;
                    std::int32_t end = fl.entries()[fl.indexAt(a.selection.caret)].start;
                    edit("undo.table", [&] {
                        updateTable(a.document, a.selection.story, cell->table, [&](Table& t) { insertRows(t, std::int32_t(t.rows.size()), 1); });
                        ++a.version;
                        const Flat& now = a.flat();
                        for (std::size_t k = now.indexAt(end) + 1; k < now.entries().size(); ++k) { auto x = in(now.entries()[k].start); if (x && x->row > cell->row) { a.select(now.entries()[k].start, now.entries()[k].start); break; } }
                    });
                    break;
                }
                default: break;
            }
            arrange();
            reveal();
        }
        if (late) if (Err x = userCommand(h, area, late, nullptr); x != Err::ok && x != Err::cancelled && x != Err::unavailable) reportError(h, area, x);
    });
    return true;
}

// ---- commands and what is told ----------------------------------------------------------------------------------------------------

void EditorImpl::execute(std::int32_t c) {
    post([this, c](Host& h) {
        std::int32_t opens = 0;
        Err e = userCommand(h, area, c, &opens);
        if (e != Err::ok && e != Err::cancelled && e != Err::unavailable) reportError(h, area, e);
        std::lock_guard g(area->mutex);
        arrange();
        if (opens) openPanel(opens);
        else if ((c >= 1 && c <= 6) || (c >= 400 && c < 500)) reveal();
        dirty = true;
    });
}
void EditorImpl::notify(Host& h) {
    std::vector<std::pair<std::int32_t, std::int32_t>> tell;
    bool save = false;
    {
        std::lock_guard g(area->mutex);
        const Area& a = *area;
        if (a.version != seenVersion) tell.push_back({event::contentChange, 0});
        if (!(a.selection == seenSelection)) { tell.push_back({event::selectionChange, a.selection.caret}); lastBlink = Clock::now(); dirty = true; }
        if (std::int32_t z = a.options.get(areaProp::zoom); z != seenZoom) { tell.push_back({tellPinch ? event::pinch : event::zoom, z}); seenZoom = z; }
        tellPinch = false;
        if (Point p{pane().x, pane().y}; !(p == seenScroll)) { tell.push_back({event::scroll, 0}); seenScroll = p; }
        if (std::exchange(tellActive, false) && std::exchange(toldActive, active) != active) tell.push_back({event::activate, active});
        if (bool now = !marked.empty(); now != seenComposing) { if (now) tell.push_back({event::composition, 1}); seenComposing = now; }
        if (auto ticks = a.options.get(areaProp::timer); ticks > 0 && Clock::now() - lastTimer >= std::chrono::milliseconds(std::int64_t(ticks) * 1000 / 60)) { lastTimer = Clock::now(); tell.push_back({event::timer, 0}); }
        if (auto s = a.options.get(areaProp::autosave); s > 0 && Clock::now() - lastSave >= std::chrono::seconds(s)) { lastSave = Clock::now(); save = a.options.get(areaProp::modified) != 0; }
        seenVersion = a.version;
        seenSelection = a.selection;
    }
    static const std::unordered_map<std::int32_t, const char*> names{{event::contentChange, "contentChange"}, {event::selectionChange, "selectionChange"}, {event::pinch, "pinch"}, {event::zoom, "zoom"}, {event::scroll, "scroll"},
        {event::activate, "activate"}, {event::composition, "composition"}, {event::timer, "timer"}};
    for (auto [code, detail] : tell) if (hasMethod(area, code)) fire(h, area, code, detail, 0, eventInfo(names.at(code), "text", detail));
    if (save) h.saveInField(area);
}
void EditorImpl::spell(Host& h) {
    std::vector<std::pair<ParagraphPtr, std::string>> check;
    {
        std::lock_guard g(area->mutex);
        if (!area->options.get(areaProp::spelling)) { spelled.clear(); return; }
        if (area->selection.story.frame != frameText) return;
        const Flat& f = area->flat();
        if (spelled.size() > f.entries().size() * 2 + 200) spelled.clear();
        std::size_t here = f.indexAt(area->selection.caret);
        for (std::size_t i = here > 40 ? here - 40 : 0; i < f.entries().size() && i < here + 60 && check.size() < 8; ++i) {          // a few each time, around the caret
            const ParagraphPtr& p = f.entries()[i].paragraph;
            if (spelled.count(p.get()) || p->text.empty()) continue;
            std::string l = p->runs[0].props->text(prop::languageTag);
            check.push_back({p, l.empty() ? languageTagOf(area->document.settings.language) : l});
        }
    }
    for (auto& [p, l] : check) {
        auto wrong = h.misspelled(p->text, l);
        wrong.erase(std::remove_if(wrong.begin(), wrong.end(), [&](Range r) { return ignoredWords.count(toUtf8(p->text.substr(std::size_t(r.first), std::size_t(r.length())))) != 0; }), wrong.end());
        spelled[p.get()] = {p, std::move(wrong)};
        dirty = true;
    }
}
void EditorImpl::run(Host& h) {
    for (int i = 0; i < 100 && !todo.empty(); ++i) { auto now = std::exchange(todo, {}); for (auto& f : now) { if (area->closed) return; f(h); } }
    if (area->closed) return;
    known.tables = h.tableCount();
    {
        std::lock_guard g(area->mutex);
        arrange();
        known.words = language = interfaceLanguage(h, *area);
        if (std::int32_t p = takePanel(*area)) openPanel(p);
        if (Writing w = layout && layout->pages() ? layout->page(0).writing : Writing::horizontal; w != seenWriting) { seenWriting = w; ++area->scrolls; }          // the caret is somewhere else now
        if (area->scrolls != seenScrolls) { seenScrolls = area->scrolls; reveal(); }
        if (area->redraws != seenRedraws) { seenRedraws = area->redraws; dirty = true; }
        if (area->version != seenWords && Clock::now() - wordsAt > std::chrono::milliseconds(700)) { words = countOf(*area, 1); seenWords = area->version; wordsAt = Clock::now(); dirty = true; }
    }
    notify(h);
    spell(h);
}
void EditorImpl::contextMenu(Point at) {
    std::vector<MenuItem> m;
    auto rule = [&] { MenuItem s; s.separator = true; m.push_back(s); };
    if (area->options.get(areaProp::spelling)) {                                // suggestions first
        const Flat& f = area->flat();
        const Entry& e = f.entries()[f.indexAt(area->selection.caret)];
        if (auto i = spelled.find(e.paragraph.get()); i != spelled.end()) for (Range r : i->second.second) if (area->selection.caret >= e.start + r.first && area->selection.caret <= e.start + r.last) {
            Range all{e.start + r.first, e.start + r.last};
            std::string word = toUtf8(f.text(all)), l = languageTagOf(area->document.settings.language);
            post([this, word, l, all, at](Host& h) {
                auto better = h.suggestions(word, l);
                std::lock_guard g(area->mutex);
                if (menus.empty()) return;
                std::vector<MenuItem> first;
                for (std::size_t k = 0; k < better.size() && k < 5; ++k) { MenuItem s; s.text = better[k]; s.act = [this, all, t = better[k]] { area->select(all.first, all.last); area->change("undo.replace", [&] { area->insertText(toUtf16(t)); }); }; first.push_back(s); }
                MenuItem ignore, learn, line;
                ignore.text = say("spell.ignoreAll");
                ignore.act = [this, word] { ignoredWords.insert(word); spelled.clear(); };
                learn.text = say("spell.learn");
                learn.act = [this, word] { post([this, word](Host& h2) { h2.learn(word); spelled.clear(); }); };
                line.separator = true;
                first.insert(first.end(), {ignore, learn, line});
                auto rest = menus[0].items;
                first.insert(first.end(), rest.begin(), rest.end());
                openMenu(0, first, {at.x, at.y, 0, 0});
                dirty = true;
            });
        }
    }
    for (std::int32_t c : {3, 4, 5}) m.push_back(item(c));
    rule();
    if (cellAt(area->document, area->selection.story, area->selection.caret)) { MenuItem t; t.text = say("table"); t.items = menuFor(-20); m.push_back(t); rule(); }
    if (area->selectedPicture() || (area->selectedObject() && area->selectedObject()->kind == Object::Kind::picture)) { MenuItem t; t.text = say("picture"); t.act = [this] { openPanel(kPicturePanel); }; m.push_back(t); rule(); }
    for (std::int32_t c : {751, 752, 753, 754}) m.push_back(item(c));
    rule();
    for (std::int32_t c : {413, 407, 9002}) m.push_back(item(c));
    openMenu(0, m, {at.x, at.y, 0, 0});
    dirty = true;
}

}  // namespace wr::ui
