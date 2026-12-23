// The view of the pages: where they are, what is painted over them, and the parts of Editor that hosts call.
#include "EditorImpl.h"
#include "include/core/SkSurface.h"
#include "include/core/SkColorSpace.h"
#include <algorithm>
#include <cmath>

namespace wr::ui {

namespace {
constexpr double kGap = 16, kPanelWidth = 296;
constexpr double kRuler = 24;
}

EditorImpl::EditorImpl(AreaPtr a) : area(std::move(a)) {
    seenVersion = area->version;
    seenSelection = area->selection;
    seenZoom = area->options.get(areaProp::zoom);
    area->toPage = [this](Point& p) -> std::int32_t { Point q; const Slot* s = layout ? slotAt(pane(), p, q) : nullptr; if (!s) return -1; p = q; return s->page; };
}

// ---- arrangement ---------------------------------------------------------------------------------------------------------

void EditorImpl::arrange() {
    const Area& a = *area;
    auto shows = [&](int p) { return a.view[std::size_t(p)] != 0; };
    std::int32_t appearance = a.options.get(areaProp::appearance);
    theme = Theme::of(appearance ? appearance == 2 : systemDark, contrast);
    layout = area->layout();
    updateSlots();
    double y = 0;
    menuBar = {0, 0, width, shows(docProp::menuBar) ? 26.0 : 0.0};
    y += menuBar.height;
    tools = {0, y, width, 0};
    buildChrome();                                // decides the height of the toolbars, and places the notice and the status bar
    y = tools.bottom();
    notice.y = y;
    y += notice.height;
    status = {0, height - (shows(docProp::statusBar) ? 24.0 : 0.0), width, shows(docProp::statusBar) ? 24.0 : 0.0};
    for (Control& c : chrome) if (c.id >= 900 && c.id < 950) c.rect.y = status.y + 2; else if (c.id >= 950 && c.id < 960) c.rect.y = notice.y + (notice.height - 22) / 2;
    double right = width;
    panelBox = panel ? Rect{std::max(0.0, width - kPanelWidth), y, std::min(kPanelWidth, width), std::max(0.0, status.y - y)} : Rect{};
    if (panel && width > kPanelWidth * 1.6) right = panelBox.x;                           // beside the text, or over it when there is no room
    bool r = shows(docProp::rulers) && !outlineView(), v = vertical();
    ruler = r && !v ? Rect{0, y, right, kRuler} : Rect{0, y, 0, 0};
    y += ruler.height;
    sideRuler = r && v ? Rect{right - kRuler, y, kRuler, std::max(0.0, status.y - y)} : Rect{};
    canvas = {0, y, std::max(0.0, right - sideRuler.width), std::max(0.0, status.y - y)};
    double bar = 14, vBar = shows(docProp::vScroll) ? bar : 0, hBar = shows(docProp::hScroll) && !outlineView() && extent.width * zoom + 2 * kGap > canvas.width - vBar && !a.fit ? bar : 0;
    double w = std::max(0.0, canvas.width - vBar), h = std::max(0.0, canvas.height - hBar);
    double x1 = splitX > 0.05 && splitX < 0.95 ? std::round(w * splitX) : w, y1 = splitY > 0.05 && splitY < 0.95 ? std::round(h * splitY) : h;
    paneCount = 0;
    auto add = [&](Rect q) { panes[std::size_t(paneCount++)].rect = q; };
    add({canvas.x, canvas.y, x1, y1});
    if (x1 < w) add({canvas.x + x1 + 5, canvas.y, w - x1 - 5, y1});
    if (y1 < h) add({canvas.x, canvas.y + y1 + 5, x1, h - y1 - 5});
    if (x1 < w && y1 < h) add({canvas.x + x1 + 5, canvas.y + y1 + 5, w - x1 - 5, h - y1 - 5});
    activePane = std::min(activePane, paneCount - 1);
    zoom = std::clamp(a.options.get(areaProp::zoom) / 100.0, 0.25, 8.0);
    if (a.fit && layout->pages()) {
        const Page& p = layout->page(0);
        double z = (panes[0].rect.width - 2 * kGap) / p.width;
        if (a.fit == 1) z = std::min(z, (panes[0].rect.height - 2 * kGap) / p.height);
        zoom = std::clamp(z, 0.25, 8.0);
    }
    clampScroll();
}
void EditorImpl::updateSlots() {
    bool pages = area->view[docProp::viewMode] == 0 && !area->view[docProp::draft];
    std::int64_t key = (pages ? 1 : 0) | (std::int64_t(area->document.settings.pageOrder + 1) << 2) | (std::int64_t(area->document.sections[0]->page.facing) << 5);
    if (slotsOf == layout && slotsKey == key) return;
    slotsOf = layout;
    slotsKey = key;
    slots.clear();
    extent = {};
    std::int32_t n = layout->pages();
    bool facing = pages && area->document.sections[0]->page.facing;
    std::int32_t order = area->document.settings.pageOrder;
    bool leftward = order == 1 || (order < 0 && vertical() && layout->page(0).writing == Writing::verticalRl);
    double x = 0, y = 0, widest = 0;
    if (vertical()) {                             // pages follow each other sideways (JPN-2)
        for (std::int32_t i = 0; i < n; ++i) {
            const Page& p = layout->page(i);
            if (p.blank && !pages) continue;
            Rect part = pages ? Rect{0, 0, p.width, p.height} : Rect{p.text.x - 6, p.text.y - 6, p.text.width + 12, p.text.height + 12};
            if (leftward) { x -= part.width; slots.push_back({i, part, {x, 0, part.width, part.height}}); x -= pages ? kGap : 0; }
            else { slots.push_back({i, part, {x, 0, part.width, part.height}}); x += part.width + (pages ? kGap : 0); }
        }
        double least = 0;
        for (const Slot& s : slots) least = std::min(least, s.at.x);
        for (Slot& s : slots) s.at.x -= least;
    } else {
        for (std::int32_t i = 0; i < n; ++i) {
            const Page& p = layout->page(i);
            if (p.blank && !pages) continue;
            Rect part = pages ? Rect{0, 0, p.width, p.height} : Rect{p.text.x - 40, p.text.y - 2, p.text.width + 80, p.text.height + 4};
            if (!pages) {                         // only as far down as there is text
                double low = p.text.y + 14;
                for (const LineBox& l : p.lines) low = std::max(low, l.writing == Writing::horizontal ? l.v + l.height : l.box1);     // a column may reach the foot of the page
                part.height = std::min(part.height, low - part.y + 2);
            }
            bool second = facing && i > 0 && (p.right != leftward) && !slots.empty() && layout->page(slots.back().page).right == leftward && slots.back().page == i - 1;
            if (second) { Slot& s = slots.back(); slots.push_back({i, part, {s.at.right(), s.at.y, part.width, part.height}}); y = std::max(y, s.at.y + part.height + kGap); }
            else {
                double left = facing && p.right != leftward ? part.width : 0;
                slots.push_back({i, part, {left, y, part.width, part.height}});
                y += part.height + (pages ? kGap : 0);
            }
        }
        for (const Slot& s : slots) widest = std::max(widest, s.at.right());
        if (!facing) for (Slot& s : slots) s.at.x = (widest - s.at.width) / 2;
    }
    for (const Slot& s : slots) { extent.width = std::max(extent.width, s.at.right()); extent.height = std::max(extent.height, s.at.bottom()); }
}
void EditorImpl::clampScroll() {
    for (int i = 0; i < paneCount; ++i) {
        Pane& p = panes[std::size_t(i)];
        double w = extent.width * zoom, h = extent.height * zoom, m = kGap;
        if (outlineView()) { w = 0; h = double(headings().size()) * 26; }
        auto keep = [&](double v, double content, double room) { return content + 2 * m <= room ? -(room - content) / 2 : std::clamp(v, -m, content + m - room); };
        p.x = keep(p.x, w, p.rect.width);
        p.y = h + 2 * m <= p.rect.height && !vertical() ? -m : keep(p.y, h, p.rect.height);          // short documents start at the top
        p.x = std::round(p.x * scale) / scale;
        p.y = std::round(p.y * scale) / scale;
    }
}
Rect EditorImpl::screen(const Pane& p, const Slot& s, const Rect& r) const {
    return {p.rect.x - p.x + (s.at.x + r.x - s.part.x) * zoom, p.rect.y - p.y + (s.at.y + r.y - s.part.y) * zoom, r.width * zoom, r.height * zoom};
}
const Slot* EditorImpl::slotOf(std::int32_t page) const {
    auto i = std::lower_bound(slots.begin(), slots.end(), page, [](const Slot& s, std::int32_t n) { return s.page < n; });
    return i != slots.end() && i->page == page ? &*i : nullptr;
}
const Slot* EditorImpl::slotAt(const Pane& p, Point at, Point& onPage) const {
    Point d{(at.x - p.rect.x + p.x) / zoom, (at.y - p.rect.y + p.y) / zoom};
    const Slot* best = nullptr;
    double least = 1e300;
    for (const Slot& s : slots) {
        double dx = std::max({s.at.x - d.x, 0.0, d.x - s.at.right()}), dy = std::max({s.at.y - d.y, 0.0, d.y - s.at.bottom()}), e = dx * dx + dy * dy;
        if (e < least) { least = e; best = &s; }
        if (e == 0) break;
    }
    if (best) onPage = {d.x - best->at.x + best->part.x, d.y - best->at.y + best->part.y};
    return best;
}
std::int32_t EditorImpl::nearPage(const Pane& p) const {                               // headers and notes are on many pages: the one in view
    const StoryRef& r = area->selection.story;
    Point q;
    if (r.frame == frameText && r.note.empty()) return -1;
    const Slot* here = slotAt(p, {p.rect.x + p.rect.width / 2, p.rect.y + p.rect.height / 2}, q);
    return here ? here->page : -1;
}
Writing EditorImpl::writingAtCaret() const {
    if (!layout || !layout->pages()) return Writing::horizontal;
    const Selection& s = area->selection;
    auto spot = layout->find(s.story, s.caret, s.lineEnd, nearPage(pane()));
    return spot.page < 0 ? layout->page(0).writing : layout->line(spot).writing;
}
std::optional<EditorImpl::Composition> EditorImpl::composition(const Pane& p) const {
    if (marked.empty() || !layout || outlineView() || (panel && panel->focus >= 0)) return {};
    const Selection& s = area->selection;
    auto spot = layout->find(s.story, s.caret, s.lineEnd, nearPage(p));
    if (spot.page < 0) return {};
    Composition c;
    c.slot = slotOf(spot.page);
    if (!c.slot) return {};
    c.page = spot.margin ? layout->margins(spot.page) : layout->bodyOf(spot.page);
    c.line = c.page->lines[std::size_t(spot.line)];
    const LineBox& l = c.line;
    const Paragraph& paragraph = *area->flat().entries()[area->flat().indexAt(s.caret)].paragraph;
    auto run = area->look();
    c.look = lookOf(effective(area->document, paragraph, run.props ? &run : nullptr));
    const bool tall = l.writing != Writing::horizontal;
    Rect k = layout->caretOn(spot, s.caret - layout->startOf(spot)).rect;
    double u = (tall ? k.y : k.x) + 0.5, v = 0;
    const std::int32_t n = std::int32_t(marked.size());
    for (std::int32_t from = 0; from < n;) {
        std::u16string rest = marked.substr(std::size_t(from));
        ShapedPtr all = shapeText(rest, c.look, tall);
        double w = 0;
        std::int32_t to = n;
        for (const Cluster& x : all->clusters) {
            if (u + w + x.advance > l.box1 + 0.5 && (w > 0 || u > l.box0 + 0.5)) { to = from + x.from; break; }
            w += x.advance;
        }
        if (to > from) c.parts.push_back({from, to, u, v, to == n ? all : shapeText(marked.substr(std::size_t(from), std::size_t(to - from)), c.look, tall)});
        from = to;
        if (from < n) { u = l.box0; v += std::max(1.0, l.height); }
    }
    return c;
}
Rect EditorImpl::Composition::caret(std::int32_t at) const {
    const Part* p = &parts.front();
    for (const Part& x : parts) if (at >= x.from) p = &x;
    double w = 0;
    for (const Cluster& x : p->shaped->clusters) if (p->from + x.from < at) w += x.advance;
    return Layout::physical(line.writing, page->width, p->u + w - 0.5, line.v + p->v + line.baseline - line.ascent, 1, line.ascent + line.descent);
}
Rect EditorImpl::Composition::cell(std::int32_t at) const {
    Rect r = caret(at);
    for (const Part& p : parts) for (const Cluster& x : p.shaped->clusters) if (at >= p.from + x.from && at < p.from + x.from + x.length) (line.writing == Writing::horizontal ? r.width : r.height) = x.advance;
    return r;
}
std::optional<Rect> EditorImpl::typingRect(const Pane& p) const {
    if (auto c = composition(p)) return screen(p, *c->slot, c->caret(markedCaret));
    return caretRect(p);
}
std::optional<Rect> EditorImpl::caretRect(const Pane& p) const {
    if (!layout || outlineView()) return {};
    const Selection& s = area->selection;
    auto c = layout->caret(s.story, s.caret, s.lineEnd, nearPage(p));
    const Slot* t = c.page >= 0 ? slotOf(c.page) : nullptr;
    if (!t) return {};
    return screen(p, *t, c.rect);
}
void EditorImpl::reveal() {
    if (outlineView()) return;
    Pane& p = pane();
    auto r = typingRect(p);
    if (!r) return;
    // A pane with no room for a line yet (4D sizes areas in steps) stays where it is.
    double m = 24;
    if (p.rect.height < r->height + 2 * m || p.rect.width < 3 * m) m = 2;
    if (p.rect.height < r->height + 2 * m || p.rect.width < 3 * m) return;
    if (r->x < p.rect.x + m) p.x -= p.rect.x + m - r->x;
    if (r->right() > p.rect.right() - m) p.x += r->right() - p.rect.right() + m;
    if (r->y < p.rect.y + m) p.y -= p.rect.y + m - r->y;
    if (r->bottom() > p.rect.bottom() - m) p.y += r->bottom() - p.rect.bottom() + m;
    clampScroll();
    dirty = true;
}
void EditorImpl::setZoom(double percent, Point around) {
    percent = std::clamp(std::round(percent), 25.0, 800.0);
    Pane& p = pane();
    double before = zoom;
    Point d{(around.x - p.rect.x + p.x) / before, (around.y - p.rect.y + p.y) / before};
    area->fit = 0;
    area->options.set(areaProp::zoom, std::int32_t(percent));
    zoom = percent / 100;
    p.x = d.x * zoom - (around.x - p.rect.x);
    p.y = d.y * zoom - (around.y - p.rect.y);
    clampScroll();
    dirty = true;
}
std::vector<EditorImpl::Heading> EditorImpl::headings() const {
    std::vector<Heading> out;
    Flat f(area->document, {});
    for (const Entry& e : f.entries()) {
        std::int32_t level = std::int32_t(e.paragraph->props->get(prop::outline));
        if (level < 1) continue;
        std::u16string t = e.paragraph->text;
        t.erase(std::remove_if(t.begin(), t.end(), [](char16_t c) { return c < 0x20 || c == kObject || c == kSoftHyphen; }), t.end());
        out.push_back({e.start, f.length(), level, toUtf8(t)});
    }
    for (std::size_t i = 0; i < out.size(); ++i) for (std::size_t k = i + 1; k < out.size(); ++k) if (out[k].level <= out[i].level) { out[i].end = out[k].position; break; }
    return out;
}

// ---- painting --------------------------------------------------------------------------------------------------------------

PageLook EditorImpl::look() const {
    const Area& a = *area;
    PageLook l;
    l.scale = scale * zoom;
    l.contrast = theme.contrast;
    l.dark = theme.dark && a.options.get(areaProp::dimPage);
    l.invisibles = a.view[docProp::invisibles] != 0;
    l.frames = a.view[docProp::frames] != 0 && a.view[docProp::viewMode] == 0;
    l.pictures = a.view[docProp::pictures] != 0 && !a.view[docProp::draft];
    l.references = a.view[docProp::references] != 0;
    l.dimMargins = a.selection.story.frame == frameText;
    return l;
}
std::array<Rect, 8> EditorImpl::handles(const Rect& r) const {
    auto at = [&](double x, double y) { return Rect{x - 4, y - 4, 8, 8}; };
    double cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    return {at(r.x, r.y), at(cx, r.y), at(r.right(), r.y), at(r.right(), cy), at(r.right(), r.bottom()), at(cx, r.bottom()), at(r.x, r.bottom()), at(r.x, cy)};
}
std::optional<Rect> EditorImpl::selectedBox(const Pane& p, bool& inPage, std::int32_t& page) const {
    const Area& a = *area;
    if (!a.selection.picture.empty()) {
        for (const PagePicture& x : a.document.pictures) if (x.id == a.selection.picture) {
            Point q;
            const Slot* here = slotAt(p, {p.rect.x + p.rect.width / 2, p.rect.y + p.rect.height / 2}, q);
            const Slot* best = nullptr;
            for (const Slot& s : slots) if (showsPicture(a.document, layout->page(s.page), x) && (!best || (here && std::abs(s.page - here->page) < std::abs(best->page - here->page)))) best = &s;
            if (!best) return {};
            inPage = true;
            page = best->page;
            return screen(p, *best, {x.x, x.y, x.width, x.height});
        }
        return {};
    }
    ObjectPtr o = area->selectedObject();
    if (!o || o->kind != Object::Kind::picture) return {};
    Range r = a.selection.range();
    auto boxes = layout->rects(a.selection.story, r);
    if (boxes.empty()) return {};
    const Slot* s = slotOf(boxes[0].first);
    if (!s) return {};
    inPage = false;
    page = s->page;
    Rect b = boxes[0].second;                     // as high as the line: the picture stands on its lower edge
    if (o->height > 0 && o->height < b.height) { b.y = b.bottom() - o->height; b.height = o->height; }
    return screen(p, *s, b);
}
void EditorImpl::paintCaret(Pen& p, const Pane& q) {
    auto r = typingRect(q);
    if (!r) return;
    bool tall = writingAtCaret() != Writing::horizontal;
    std::uint32_t ink = theme.dark && area->options.get(areaProp::dimPage) ? 0xFFFFFF : 0x000000;
    if (auto k = composition(q)) {                // an overlay: nothing of it is in the document yet (IME-2)
        Rect o = screen(q, *k->slot, {0, 0, 0, 0});
        p.c.save();
        p.c.translate(float(o.x), float(o.y));
        p.c.scale(float(zoom), float(zoom));
        for (const Composition::Part& x : k->parts) paintComposition(p.c, *layout, *k->page, look(), *x.shaped, k->line, x.u, x.v, {clause.first - x.from, clause.last - x.from});
        p.c.restore();
        if (!clause.empty()) return;              // candidates are being chosen
    }
    if (!focused || panel || !menus.empty() || !area->selection.empty() || !area->selection.picture.empty()) return;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - lastBlink).count();
    if ((ms / 530) % 2) return;
    if (tall) p.fill({r->x, r->y - 0.75, r->width, 1.5}, ink); else p.fill({r->x - 0.75, r->y, 1.5, r->height}, ink);
}
void EditorImpl::paintCanvas(Pen& p, const Pane& q, bool activeOne) {
    SkCanvas& c = p.c;
    c.save();
    c.clipRect(skRect(q.rect));
    p.fill(q.rect, theme.canvasBackground);
    PageLook l = look();
    const Area& a = *area;
    bool pages = a.view[docProp::viewMode] == 0 && !a.view[docProp::draft];
    if (!pages) p.fill(q.rect, l.dark ? theme.pageDimmed : theme.pageBackground);
    std::int32_t first = -1, last = -1;
    for (const Slot& s : slots) {
        Rect r = screen(q, s, s.part);
        if (!r.meets(q.rect)) continue;
        if (first < 0) first = s.page;
        last = s.page;
        if (pages) { p.fill({r.x + 1, r.y + 2, r.width, r.height}, theme.pageShadow, 2, 0.10); p.fill({r.x - 1, r.y - 1, r.width + 2, r.height + 2}, theme.pageShadow, 1, 0.08); }
        c.save();
        c.clipRect(skRect(r));
        c.translate(float(r.x - s.part.x * zoom), float(r.y - s.part.y * zoom));
        c.scale(float(zoom), float(zoom));
        paintPage(c, *layout, s.page, l);
        c.restore();
        if (!pages && s.page > 0 && !vertical()) for (double x = r.x + 40 * zoom; x < r.right() - 40 * zoom; x += 6) p.fill({x, r.y - 0.5, 3, 1}, theme.chromeBorder);
    }
    if (first >= 0) {
        std::uint32_t tone = focused && activeOne ? theme.selectionFill : theme.selectionInactive;
        auto shade = [&](const StoryRef& story, Range r, std::uint32_t rgb, double alpha) {
            for (auto& [page, box] : layout->rects(story, r, first, last)) if (const Slot* s = slotOf(page)) p.fill(screen(q, *s, box), rgb, 0, alpha);
        };
        bool box = false;
        std::int32_t on = 0;
        auto picture = selectedBox(q, box, on);
        if (!picture && !a.selection.empty()) shade(a.selection.story, a.selection.range(), tone, theme.contrast ? 0.5 : 0.32);
        if (area->options.get(areaProp::spelling) && a.selection.story.frame == frameText) {                // wavy lines
            const Flat& f = area->flat();
            for (const Entry& e : f.entries()) if (auto i = spelled.find(e.paragraph.get()); i != spelled.end()) for (Range r : i->second.second)
                for (auto& [page, b] : layout->rects(a.selection.story, {e.start + r.first, e.start + r.last}, first, last)) if (const Slot* s = slotOf(page)) {
                    Rect w = screen(q, *s, b);
                    for (double x = w.x; x + 2 <= w.right(); x += 4) { p.line(x, w.bottom() - 1, x + 2, w.bottom() - 3, theme.error, 1.1); p.line(x + 2, w.bottom() - 3, x + 4, w.bottom() - 1, theme.error, 1.1); }
                }
        }
        if (picture) { p.frame(*picture, theme.selectionFill, 0, 1.5); for (const Rect& h : handles(*picture)) { p.fill(h, 0xFFFFFF, 2); p.frame(h, theme.selectionFill, 2, 1.5); } }
        if (dropAt) if (auto k = layout->caret(dropStory, *dropAt); k.page >= 0) if (const Slot* s = slotOf(k.page)) { Rect r = screen(q, *s, k.rect); if (k.vertical) p.fill({r.x, r.y - 1, r.width, 2}, theme.selectionFill); else p.fill({r.x - 1, r.y, 2, r.height}, theme.selectionFill); }
        if (activeOne) paintCaret(p, q);
        if (drag == Drag::column) p.line(pointer.x, q.rect.y, pointer.x, q.rect.bottom(), theme.selectionFill);
    }
    c.restore();
}
void EditorImpl::paintOutline(Pen& p) {
    const Pane& q = pane();
    p.c.save();
    p.c.clipRect(skRect(q.rect));
    p.fill(q.rect, theme.chromeSurface);
    auto all = headings();
    if (all.empty()) p.text(say("outline.empty"), {q.rect.x + 20, q.rect.y + 12, q.rect.width - 40, 26}, theme.chromeMuted);
    double y = q.rect.y - q.y;
    for (std::size_t i = 0; i < all.size(); ++i, y += 26) {
        const Heading& h = all[i];
        Rect r{q.rect.x + 6, y, q.rect.width - 12, 26};
        if (!r.meets(q.rect)) continue;
        std::int32_t next = i + 1 < all.size() ? all[i + 1].position : h.end;
        bool here = area->selection.story.frame == frameText && area->selection.caret >= h.position && area->selection.caret < std::max(next, h.position + 1);
        if (here) p.fill(r, theme.chromeHover, 4);
        double x = r.x + 10 + (h.level - 1) * 20;
        p.fill({x, y + 11, 4, 4}, theme.chromeAccent, 2);
        p.text(h.text, {x + 14, y, r.right() - x - 20, 26}, theme.chromeText, h.level == 1 ? 14 : 12.5, 0, h.level == 1);
        if (drag == Drag::outline && dropAt && *dropAt == h.position) p.fill({r.x, y - 1, r.width, 2}, theme.chromeAccent);
    }
    p.c.restore();
}
void EditorImpl::paint(SkCanvas& c) {
    Pen p(c, theme);
    p.fill({0, 0, width, height}, theme.chromeBackground);
    if (outlineView()) paintOutline(p);
    else for (int i = 0; i < paneCount; ++i) paintCanvas(p, panes[std::size_t(i)], i == activePane);
    paintScrollbars(p);
    if (ruler.height) paintRuler(p, ruler, false);
    if (sideRuler.width) paintRuler(p, sideRuler, true);
    paintChrome(p);
    if (panel) paintPanel(p);
    if (area->view[docProp::areaFrame]) p.frame({0, 0, width, height}, theme.chromeBorder);
    paintMenus(p);
    paintTip(p);
}

// ---- the interface for hosts -------------------------------------------------------------------------------------------------

Editor::Editor(AreaPtr a) { std::lock_guard g(a->mutex); impl_ = std::make_unique<EditorImpl>(a); }
Editor::~Editor() { std::lock_guard g(impl_->area->mutex); impl_->area->toPage = nullptr; }
void Editor::setViewport(double w, double h, double s) {
    EditorImpl& i = *impl_;
    if (i.width == w && i.height == h && i.scale == s) return;
    i.width = w; i.height = h; i.scale = s;
    i.dirty = true;
    std::lock_guard g(i.area->mutex);
    i.arrange();
}
void Editor::setTheme(bool dark, bool contrast) { EditorImpl& i = *impl_; if (i.systemDark != dark || i.contrast != contrast) { i.systemDark = dark; i.contrast = contrast; i.dirty = true; } }
void Editor::setLanguage(const std::string& l) { if (impl_->language != l) { impl_->language = l; impl_->dirty = true; } }
bool Editor::handle(const Input& e) { std::lock_guard g(impl_->area->mutex); impl_->arrange(); bool taken = impl_->handle(e); impl_->arrange(); return taken; }
void Editor::run(Host& h) { impl_->run(h); }
bool Editor::render(void* pixels, int w, int h, std::size_t row) {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    i.arrange();
    auto surface = SkSurfaces::WrapPixels(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()), pixels, row);
    if (!surface) return false;
    SkCanvas& c = *surface->getCanvas();
    c.clear(SK_ColorTRANSPARENT);
    c.scale(float(i.scale), float(i.scale));
    i.paint(c);
    i.dirty = false;
    return true;
}
bool Editor::wantsFrame() const {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    if (i.dirty || i.seenRedraws != i.area->redraws || i.layout != i.area->currentLayout() || i.seenVersion != i.area->version || i.tipVisible() != i.tipPainted) return true;
    static thread_local long long last = 0;
    if (!i.focused || i.panel) return false;
    long long now = std::chrono::duration_cast<std::chrono::milliseconds>(EditorImpl::Clock::now() - i.lastBlink).count() / 530;
    return std::exchange(last, now) != now;
}
bool Editor::takesText() const { EditorImpl& i = *impl_; if (!i.menus.empty()) return false; if (i.panel) return true; std::lock_guard g(i.area->mutex); return !i.area->locked() && !i.outlineView(); }
bool Editor::inPanel() const { return impl_->panel || !impl_->menus.empty(); }
std::optional<Rect> Editor::caret() const {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    if (i.panel && i.panel->focus >= 0) { const Control& c = i.panel->controls[std::size_t(i.panel->focus)]; Rect r = i.controlRect(c); return c.role == Control::Role::field ? std::optional<Rect>{{r.x + fieldOffset(c, c.caret), r.y, 1, r.height}} : std::nullopt; }
    return i.typingRect(i.pane());
}
std::optional<Rect> Editor::composed(std::int32_t at) const {
    EditorImpl& i = *impl_;
    { std::lock_guard g(i.area->mutex); if (auto c = i.composition(i.pane())) return i.screen(i.pane(), *c->slot, c->cell(at)); }
    return caret();
}
bool Editor::composing() const { return !impl_->marked.empty(); }
bool Editor::vertical() const { EditorImpl& i = *impl_; std::lock_guard g(i.area->mutex); return !(i.panel && i.panel->focus >= 0) && i.writingAtCaret() != Writing::horizontal; }
std::string Editor::cursor() const { return impl_->cursor.empty() ? "arrow" : impl_->cursor; }
std::string Editor::tooltip() const { return impl_->tip; }
bool Editor::tooltipVisible() const { return impl_->tipVisible(); }
Rect Editor::textRect() const { return impl_->canvas; }
std::optional<std::int32_t> Editor::positionAt(Point p) const { std::lock_guard g(impl_->area->mutex); auto h = impl_->hitAt(p, false); return h ? std::optional(h->position) : std::nullopt; }
std::optional<Rect> Editor::rectOf(std::int32_t at) const {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    if (!i.layout) return {};
    auto c = i.layout->caret(i.area->selection.story, at);
    const Slot* s = c.page >= 0 ? i.slotOf(c.page) : nullptr;
    return s ? std::optional(i.screen(i.pane(), *s, c.rect)) : std::nullopt;
}
bool Editor::dragging() const { return impl_->drag == EditorImpl::Drag::text; }
bool Editor::dragCopies() const { return impl_->held & copyModifier(); }
bool Editor::dropAt(Point p) {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    if (i.area->locked() || i.outlineView() || !i.canvas.contains(p)) { i.dropAt.reset(); return false; }
    auto h = i.hitAt(p, false);
    if (!h) return false;
    i.dropAt = h->position;
    i.dropStory = h->story;
    i.dirty = true;
    return true;
}
std::optional<std::int32_t> Editor::dropPosition() const { return impl_->dropAt; }
StoryRef Editor::dropStory() const { return impl_->dropStory; }
void Editor::endDrop() { impl_->dropAt.reset(); impl_->dirty = true; }

Accessible Editor::accessible() const {
    EditorImpl& i = *impl_;
    std::lock_guard g(i.area->mutex);
    i.arrange();
    using R = Accessible::Role;
    auto of = [&](const Control& c, Rect r, bool inFocus) {
        Accessible a{c.role, c.name.empty() ? c.text : c.name, {}, r, c.enabled, inFocus, c.on == 1, c.id, {}};
        if (c.role == R::label && !c.text.empty()) a.name = c.text;                 // what it shows: a number has the name of its caption
        if (c.role == R::field) a.value = c.text + (c.unit.empty() ? "" : " " + c.unit);
        if (c.role == R::choice || c.role == R::list) a.value = c.selected >= 0 && std::size_t(c.selected) < c.options.size() ? c.options[std::size_t(c.selected)] : c.text;
        if (c.role == R::check) a.value = c.on == 1 ? "1" : c.on ? "2" : "0";
        if (c.role == R::slider) a.value = std::to_string(std::int32_t(std::lround(c.value)));
        return a;
    };
    Accessible root{R::group, "4D Write", {}, {0, 0, i.width, i.height}, true, false, false, 0, {}};
    Accessible bar{R::toolbar, i.say("toolbar"), {}, i.tools, true, false, false, 0, {}};
    for (const Control& c : i.chrome) if (c.visible) { if (c.id >= 100 && c.id < 900) bar.children.push_back(of(c, c.rect, false)); else root.children.push_back(of(c, c.rect, false)); }
    if (!bar.children.empty()) root.children.push_back(std::move(bar));
    const Flat& f = i.area->flat();
    root.children.push_back({R::text, i.say("document"), toUtf8(f.text({0, f.length()})), i.canvas, true, i.focused && !i.panel, false, 0, {}});
    if (i.panel) {
        Accessible p{R::group, i.panel->title, {}, i.panelBox, true, false, false, 0, {}};
        for (std::size_t k = 0; k < i.panel->controls.size(); ++k) if (i.panel->controls[k].visible) p.children.push_back(of(i.panel->controls[k], i.controlRect(i.panel->controls[k]), std::int32_t(k) == i.panel->focus));
        root.children.push_back(std::move(p));
    }
    for (const OpenMenu& m : i.menus) {
        Accessible p{R::menu, "", {}, m.rect, true, false, false, 0, {}};
        double y = m.rect.y + 4;
        for (std::size_t k = 0; k < m.items.size(); ++k) { const MenuItem& t = m.items[k]; double h = t.separator ? 9 : kRowHeight; if (!t.separator) p.children.push_back({R::menuItem, t.text, t.shortcut, {m.rect.x, y, m.rect.width, h}, t.enabled, std::int32_t(k) == m.hot, t.on == 1, 0, {}}); y += h; }
        root.children.push_back(std::move(p));
    }
    return root;
}
void Editor::press(int id) {
    EditorImpl& i = *impl_;
    std::optional<Point> at;
    {
        std::lock_guard g(i.area->mutex);
        if (!i.menus.empty()) {                   // it may cover the control, and would take the click
            const bool same = std::exchange(i.menuOwner, 0) == id;
            i.menus.clear();
            i.dirty = true;
            if (same) return;                     // the same menu again: closed
        }
        i.arrange();
        for (const Control& c : i.chrome) if (c.id == id) at = Point{c.rect.x + c.rect.width / 2, c.rect.y + c.rect.height / 2};
        if (i.panel) if (Control* c = i.panel->at(id)) {                          // brought into sight first
            double room = i.panelBox.height - 40 - 28;
            i.panel->scroll = std::clamp(i.panel->scroll, std::max(0.0, c->rect.bottom() + 8 - room), std::max(0.0, c->rect.y - 8));
            Rect r = i.controlRect(*c); at = Point{r.x + std::min(8.0, r.width / 2), r.y + r.height / 2}; }
    }
    if (!at) return;
    Input e{Input::Type::mouseDown};
    e.at = *at;
    handle(e);
    e.type = Input::Type::mouseUp;
    handle(e);
}

}  // namespace wr::ui
