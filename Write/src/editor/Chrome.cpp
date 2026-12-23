// Menus, toolbars, ruler, scroll bars, status bar and the notice about documents that are not trusted.
#include "EditorImpl.h"
#include <algorithm>
#include <cmath>

namespace wr::ui {
using R = Control::Role;

namespace {
constexpr std::int32_t kFind = -30, kTable = -20, kOverflow = -40;                       // menus without a number of their own
struct Group { int shown; std::vector<std::int32_t> items; };                         // 0 is a gap. Negative: a colour button of that menu
const Group kGroups[] = {
    {docProp::standardBar, {101, 102, 103, 108, 0, 3, 4, 5, 0, 1, 2, 0, 208, 316, 314}},
    {docProp::formatBar, {1002, 1001, 0, 502, 503, 521, 505, 506, 507, 0, -601, -615, 0, 9002, 413, 407}},
    {docProp::styleBar, {1000, 0, 711, 712, 713, 714, 0, 721, 722, 723, 0, 1024}},
    {docProp::bordersBar, {1005, 1007, 1015, 1016, 1006, 1008, 1009, 1010, 1011, 0, 1031, 1032, 1033, 1034, 1035, 0, 9001}},
};
MenuItem rule() { MenuItem i; i.separator = true; return i; }
double heightOf(const std::vector<MenuItem>& items) { double h = 8; for (const MenuItem& i : items) h += i.separator ? 9 : kRowHeight; return h; }
}

MenuItem EditorImpl::item(std::int32_t c) {
    MenuItem i;
    i.command = c;
    CommandState s = commandState(known, *area, c);
    i.text = commandName(language, c);
    if ((c == 1 || c == 2) && !s.value.empty()) i.text += " " + s.value;
    if (opensPanel(c)) i.text += "\u2026";
    i.enabled = s.enabled && !area->lockedCommands.count(c);
    i.on = s.applied;
    i.shortcut = shortcutText(c);
    return i;
}
std::vector<MenuItem> EditorImpl::menuFor(std::int32_t menu) {
    std::vector<MenuItem> m;
    auto list = [&](std::initializer_list<std::int32_t> l) { std::vector<MenuItem> v; for (std::int32_t c : l) v.push_back(c ? item(c) : rule()); return v; };
    auto sub = [&](const std::string& name, std::vector<MenuItem> items) { MenuItem i; i.text = name; i.items = std::move(items); return i; };
    auto colors = [&](std::int32_t first, std::int32_t last, std::int32_t none, std::int32_t other) {
        static constexpr std::int32_t strong[] = {0x000000, 0xFF0000, 0xFF9900, 0xFFE600, 0x00CC19, 0x3399FF, 0xCC00FF, 0xFFFFFF, 0xCCCCCC, 0x999999, 0x666666}, soft[] = {0xFFFFFF, 0xFFB3B3, 0xFFD9A6, 0xFFFFCC, 0xB3FFB3, 0xB3E6FF, 0xFFC0FF, 0xCCCCCC, 0x999999, 0x666666, 0x000000};
        std::vector<MenuItem> v;
        if (none) { v.push_back(item(none)); v.push_back(rule()); }
        for (std::int32_t c = first; c <= last; ++c) { v.push_back(item(c)); std::int32_t k = c - first + (last - first == 2 ? 8 : 0); v.back().color = first == 616 || first == 672 ? soft[k] : strong[k]; }
        v.push_back(rule());
        v.push_back(item(other));
        return v;
    };
    switch (menu) {
        case 100: return list({101, 102, 103, 104, 110, 0, 9011, 0, 106, 107, 108, 109, 0, 801, 802, 9012, 0, 105, 0, 20});
        case 200: m = list({1, 2, 0, 3, 4, 5}); m.push_back(sub(say("paste.special"), {})); 
            for (int k : {1, 2, 3, 4}) { MenuItem i; i.text = say(k == 1 ? "paste.text" : k == 2 ? "paste.html" : k == 3 ? "paste.rtf" : "paste.picture"); i.enabled = !area->locked(); i.act = [this, k] { post([this, k](Host& h) { if (Err e = paste(h, area, k); e != Err::ok && e != Err::unavailable) reportError(h, area, e); }); }; m.back().items.push_back(i); }
            for (auto& i : list({6, 0, 7, 0})) m.push_back(i);
            m.push_back(sub(commandName(language, 220), list({221, 222, 223, 224})));
            for (auto& i : list({0, 806})) m.push_back(i);
            return m;
        case 330: {
            m = list({303, 302, 9008, 0, 311, 312, 313, 317, 316, 314, 315, 0});
            m.push_back(sub(commandName(language, 330), list({310, 331, 332, 333, 334, 320, 0, 318, 319})));
            std::vector<MenuItem> z;
            for (std::int32_t p : {50, 75, 100, 125, 150, 200, 400, 800}) { MenuItem i; i.text = std::to_string(p) + " %"; i.on = std::lround(zoom * 100) == p; i.act = [this, p] { setZoom(p, {canvas.x + canvas.width / 2, canvas.y + canvas.height / 2}); }; z.push_back(i); }
            z.push_back(rule());
            for (int k : {2, 1}) { MenuItem i; i.text = say(k == 1 ? "zoom.page" : "zoom.width"); i.on = area->fit == k; i.act = [this, k] { area->fit = area->fit == k ? 0 : k; dirty = true; }; z.push_back(i); }
            m.push_back(sub(say("zoom"), z));
            MenuItem s1, s2;
            s1.text = say("split.columns"); s1.on = splitX > 0; s1.act = [this] { splitX = splitX > 0 ? 0 : 0.5; panes[1] = panes[0]; area->view[docProp::vSplitter] = splitX > 0; };
            s2.text = say("split.rows"); s2.on = splitY > 0; s2.act = [this] { splitY = splitY > 0 ? 0 : 0.5; panes[1] = panes[2] = panes[0]; area->view[docProp::hSplitter] = splitY > 0; };
            m.push_back(s1); m.push_back(s2);
            for (auto& i : list({0, 309, 20})) m.push_back(i);
            return m;
        }
        case 400: m = list({407, 401, 402, 413, 414, 0, 411, 412, 0, 9002, 9004, 9005, 9006, 9007, 0, 406, 410, 9003, 404, 405, 409}); return m;
        case 750: m = list({751, 752, 753, 754, 756, 755, 0, 701, 702, 0});
            m.push_back(sub(say("align"), list({711, 712, 713, 714})));
            m.push_back(sub(say("spacing"), list({721, 722, 723, 724})));
            m.push_back(sub(commandName(language, 1012), list({1021, 0, 1022, 1023, 1024, 1025, 1026, 1027, 0, 1028})));
            m.push_back(rule());
            m.push_back(sub(say("table"), menuFor(kTable)));
            m.push_back(item(9001));
            return m;
        case 500:
            m = list({501, 0, 502, 503, 504, 505, 506, 507, 0, 508, 509, 0});
            m.push_back(sub(say("underline"), list({522, 523, 524, 525, 530})));
            m.push_back(rule());
            m.push_back(sub(say("color.text"), colors(602, 612, 0, 613)));
            m.push_back(sub(say("color.back"), colors(616, 626, 628, 627)));
            m.push_back(sub(say("color.strike"), colors(633, 643, 632, 644)));
            m.push_back(sub(say("color.underline"), colors(647, 657, 646, 658)));
            m.push_back(sub(say("color.shadow"), colors(662, 664, 0, 665)));
            m.push_back(sub(say("color.borderBack"), colors(672, 682, 684, 683)));
            m.push_back(sub(say("color.border"), colors(686, 696, 0, 697)));
            return m;
        case -601: return colors(602, 612, 0, 613);
        case -615: return colors(616, 626, 628, 627);
        case 800: {
            m = list({805});
            MenuItem s;
            s.text = say("spell.typing");
            s.on = area->options.get(areaProp::spelling);
            s.act = [this, now = s.on] { post([this, now](Host&) { for (const AreaPtr& a : Registry::shared().all()) { std::lock_guard g(a->mutex); a->options.set(areaProp::spelling, !now); } Registry::shared().setDefaults([&](AreaOptions& o) { o.set(areaProp::spelling, !now); }); dirty = true; }); };          // SPL-4
            m.push_back(s);
            for (auto& i : list({0, 803, 804, 9010, 0, 9009, 0, 11, 10})) m.push_back(i);
            return m;
        }
        case kFind: return list({208, 209, 0, 210, 211, 212, 0, 807});
        case kTable: {
            auto cells = selectedCells(*area);
            auto change = [&](const char* key, bool enabled, std::function<void(Table&, const TableSpan&)> fn) {
                MenuItem i;
                i.text = say(key);
                i.enabled = cells && enabled && !area->locked();
                i.act = [this, fn] {
                    auto now = selectedCells(*area);
                    if (!now) return;
                    std::int32_t at = area->range().first;
                    area->change("undo.table", [&] { updateTable(area->document, area->selection.story, now->cell.table, [&](Table& t) { fn(t, *now); }); area->afterEdit(at); });
                };
                m.push_back(i);
            };
            bool many = cells && (cells->bottom > cells->top || cells->right > cells->left);
            change("table.rowAbove", true, [](Table& t, const TableSpan& s) { insertRows(t, s.top, 1); });
            change("table.rowBelow", true, [](Table& t, const TableSpan& s) { insertRows(t, s.bottom + 1, 1); });
            change("table.columnLeft", true, [](Table& t, const TableSpan& s) { insertColumns(t, s.left, 1); });
            change("table.columnRight", true, [](Table& t, const TableSpan& s) { insertColumns(t, s.right + 1, 1); });
            m.push_back(rule());
            const Table* t = cells ? tableAt(area->document, area->selection.story, cells->cell.table) : nullptr;
            change("table.deleteRows", t && cells->bottom - cells->top + 1 < std::int32_t(t->rows.size()), [](Table& x, const TableSpan& s) { deleteRows(x, s.top, s.bottom - s.top + 1); });
            change("table.deleteColumns", t && cells->right - cells->left + 1 < std::int32_t(t->columns.size()), [](Table& x, const TableSpan& s) { deleteColumns(x, s.left, s.right - s.left + 1); });
            MenuItem gone;
            gone.text = say("table.delete");
            gone.enabled = cells && !area->locked();
            gone.act = [this] { if (auto now = selectedCells(*area)) { std::int32_t at = area->range().first; area->change("undo.table", [&] { removeTable(area->document, area->selection.story, now->cell.table); area->afterEdit(std::min(at, Flat(area->document, area->selection.story).length())); }); } };
            m.push_back(gone);
            m.push_back(rule());
            change("table.merge", many, [](Table& x, const TableSpan& s) { mergeCells(x, s.top, s.left, s.bottom, s.right); });
            change("table.split", true, [](Table& x, const TableSpan& s) { splitCell(x, s.top, s.left); });
            change("table.header", true, [](Table& x, const TableSpan& s) { x.headerRows = x.headerRows ? 0 : s.bottom + 1; });
            if (t) m.back().on = t->headerRows > 0;
            m.push_back(rule());
            m.push_back(item(9009));
            MenuItem more;
            more.text = say("table.properties") + "\u2026";
            more.enabled = cells && !area->locked();
            more.act = [this] { openPanel(kTablePanel); };
            m.push_back(more);
            return m;
        }
        case 1002: {
            bool same = false;
            std::string now = fontOf(*area, same);
            for (const std::string& f : fontFamilies()) { MenuItem i; i.text = f; i.on = same && sameName(f, now); i.enabled = !area->locked(); i.act = [this, f] { setFont(*area, f); }; m.push_back(i); }
            return m;
        }
        case 1001: {
            Property now = textProperty(*area, prop::size);
            for (double s : {8., 9., 10., 10.5, 11., 12., 14., 16., 18., 20., 24., 28., 36., 48., 72.}) { MenuItem i; i.text = json::formatNumber(s); i.on = now.same && now.value == s; i.enabled = !area->locked(); i.act = [this, s] { setTextProperty(*area, prop::size, s); }; m.push_back(i); }
            m.push_back(rule());
            m.push_back(item(751));
            return m;
        }
        case 1000: {
            Property now = textProperty(*area, prop::style);
            for (std::size_t k = 0; k < area->document.styles.size(); ++k) { MenuItem i; i.text = area->document.styles[k].name; i.on = now.same && now.value == double(k + 1); i.enabled = !area->locked(); i.act = [this, k] { applyStyle(*area, std::int32_t(k) + 1); }; if (!area->document.styles[k].shortcut.empty()) i.shortcut = "\u21E7\u2318" + area->document.styles[k].shortcut; m.push_back(i); }
            m.push_back(rule());
            m.push_back(item(755));
            return m;
        }
        case kOverflow:
            for (const Control& c : chrome) if (!c.visible && c.id >= 100 && c.id < 900) { if (c.role == R::choice || c.role == R::menu) m.push_back(sub(c.name, menuFor(c.command))); else m.push_back(item(c.command)); }
            return m;
        default: return m;
    }
}

void EditorImpl::buildChrome() {
    chrome.clear();
    const Area& a = *area;
    if (menuBar.height) {
        struct Top { std::int32_t command; const char* key; };
        double x = 6;
        int id = 10;
        for (const Top& t : {Top{100, "menu.file"}, Top{200, "menu.edit"}, Top{330, "menu.view"}, Top{400, "menu.insert"}, Top{750, "menu.format"}, Top{500, "menu.style"}, Top{800, "menu.tools"}, Top{kFind, "menu.find"}}) {
            Control c;
            c.role = R::menu;
            c.id = id++;
            c.command = t.command;
            c.name = c.text = say(t.key);
            double w = textWidth(c.text) + 16;
            c.rect = {x, 2, w, 22};
            c.visible = x + w <= width;
            c.on = menuOwner == c.id && !menus.empty();
            x += w;
            chrome.push_back(c);
        }
    }
    // The toolbars flow in one or two rows. Whole groups that find no place go into the overflow menu (UI-2).
    constexpr double kButton = 26, kLine = 32;
    double x = 6, y = tools.y + 3;
    int row = 0, id = 100, rows = height > 260 ? 2 : 1;
    bool any = false, hidden = false;
    for (const Group& g : kGroups) {
        if (!a.view[std::size_t(g.shown)]) continue;
        any = true;
        std::vector<Control> part;
        double at = 0;
        auto flush = [&] {
            if (part.empty()) return;
            double w = at;
            if (x + w > width - 34 && row + 1 < rows && !hidden) { ++row; x = 6; y += kLine - 2; }
            bool fits = !hidden && x + w <= width - (row + 1 < rows ? 6 : 34);
            if (!fits) hidden = true;
            for (Control& c : part) { c.rect.x += x; c.rect.y = y; c.visible = fits; chrome.push_back(c); }
            if (fits) x += w + 9;
            part.clear();
            at = 0;
        };
        for (std::int32_t n : g.items) {
            if (!n) { flush(); continue; }
            Control c;
            c.id = id++;
            c.command = n;
            double w = n == 1002 ? 142 : n == 1001 ? 56 : n == 1000 ? 128 : kButton;
            c.rect = {at, 0, w, kButton};
            if (n < 0) {
                c.role = R::menu;
                c.name = say(n == -601 ? "color.text" : "color.back");
                Property p = textProperty(*area, n == -601 ? prop::color : prop::backColor);
                c.color = p.same ? std::int32_t(p.value) : -1;
                if (n == -601 && c.color < 0) c.color = 0;
                c.enabled = !a.locked();
            } else {
                CommandState s = commandState(known, *area, n);
                c.role = n == 1000 || n == 1001 || n == 1002 ? R::choice : (n >= 502 && n <= 509) || n == 521 || (n >= 711 && n <= 723) || (n >= 1005 && n <= 1035) || n == 314 || n == 316 ? R::toggle : R::button;
                c.name = commandName(language, n);
                c.enabled = s.enabled && !a.lockedCommands.count(n);
                c.on = n >= 1031 && n <= 1035 ? a.tabKind == n - 1030 : s.applied;
                if (c.role == R::choice) { c.text = s.value; c.rect.height = 24; }
            }
            at += w + 1;
            part.push_back(c);
        }
        flush();
    }
    tools.height = any ? (row + 1) * (kLine - 2) + 3 : 0;
    if (hidden) {
        Control c;
        c.role = R::menu;
        c.id = 899;
        c.command = kOverflow;
        c.text = "\u00BB";
        c.name = say("more");
        c.rect = {width - 30, y, 24, kButton};
        chrome.push_back(c);
    }
    // A document from outside with code in it asks before that runs (15.4).
    notice = {0, 0, width, 0};
    if (!noticeClosed && a.options.get(areaProp::trust) == 2 && !mayRun(a)) {
        bool code = false;
        eachObject(a.document, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { code = code || o->kind == Object::Kind::expression; });
        if (code) {
            notice.height = 32;
            std::string allow = say("trust.allow"), close = say("trust.dismiss");
            double w2 = textWidth(close) + 20, w1 = textWidth(allow) + 20;
            Control b;
            b.id = 951; b.text = b.name = allow; b.rect = {width - w1 - w2 - 16, 0, w1, 22}; b.on = 1;
            chrome.push_back(b);
            b.id = 952; b.text = b.name = close; b.rect = {width - w2 - 8, 0, w2, 22}; b.on = 0;
            chrome.push_back(b);
        }
    }
    if (!a.view[docProp::statusBar]) return;
    double sx = 8;
    auto put = [&](int sid, std::int32_t command, const std::string& text, const std::string& name, std::int32_t on = 0) {
        Control c;
        c.id = sid; c.command = command; c.text = text; c.name = name; c.on = on;
        if (!command) c.role = R::label;
        double w = textWidth(text) + 12;
        c.rect = {sx, 0, w, 20};
        c.visible = sx + w < width - 170;
        sx += w + 4;
        chrome.push_back(c);
    };
    std::int32_t page = 0, section = area->caretSection() + 1;
    if (layout && layout->pages()) { Point q; if (const Slot* s = slots.empty() || outlineView() ? nullptr : slotAt(pane(), {pane().rect.x + pane().rect.width / 2, pane().rect.y + pane().rect.height / 3}, q)) page = s->page; }
    page = std::min(page, layout ? layout->pages() - 1 : 0);
    put(900, 807, say("page") + " " + (layout && layout->pages() ? layout->pageText(page) : "1") + " / " + std::to_string(layout ? layout->pages() : 1), commandName(language, 807));
    if (a.document.sections.size() > 1) put(901, 0, say("section") + " " + std::to_string(section), "");
    put(902, 9012, std::to_string(words) + " " + say("words"), commandName(language, 9012));
    put(903, 806, languageTagOf(a.document.settings.language), commandName(language, 806));
    put(904, 314, say(a.view[docProp::references] ? "references" : "values"), commandName(language, 314), a.view[docProp::references] != 0);
    if (width > 330) {
        Control z;
        z.role = R::slider;
        z.id = 910;
        z.name = say("zoom");
        z.low = 0; z.high = 1;
        double p = zoom * 100;
        z.value = p < 100 ? (p - 25) / 150 : std::min(1.0, 0.5 + (p - 100) / 600);
        z.rect = {width - 152, 0, 92, 20};
        chrome.push_back(z);
        Control t;
        t.role = R::label;
        t.id = 911;
        t.on = 2;
        t.text = std::to_string(std::lround(p)) + " %";
        t.rect = {width - 54, 0, 46, 20};
        chrome.push_back(t);
    }
}
void EditorImpl::paintChrome(Pen& p) {
    double top = menuBar.height + tools.height;
    if (top) { p.fill({0, 0, width, top}, theme.chromeBackground); p.line(0, top - 0.5, width, top - 0.5, theme.chromeBorder); }
    if (notice.height) { p.fill(notice, theme.chromeAccent, 0, theme.dark ? 0.3 : 0.12); p.text(say("trust.text"), {12, notice.y, std::max(0.0, width - 260), notice.height}, theme.chromeText); }
    if (status.height) { p.fill(status, theme.chromeBackground); p.line(0, status.y + 0.5, width, status.y + 0.5, theme.chromeBorder); }
    for (const Control& c : chrome) paintControl(p, c, hot == c.id, pressedId == c.id, false);
}

// ---- the ruler ------------------------------------------------------------------------------------------------------------------

EditorImpl::RulerScale EditorImpl::rulerScale(bool tall) const {
    RulerScale r;
    if (!layout) return r;
    auto s = layout->find(area->selection.story, area->selection.caret, area->selection.lineEnd);
    const Slot* t = s.page >= 0 && s.line >= 0 ? slotOf(s.page) : nullptr;
    if (!t) return r;
    const LineBox& l = layout->line(s);
    const Flat& f = area->flat();
    Props e = effective(area->document, *f.entries()[f.indexAt(area->selection.caret)].paragraph, nullptr);
    r.left = e.get(prop::left); r.indent = e.get(prop::indent); r.right = e.get(prop::right);
    double from = l.box0;                         // the column of text; cells and page columns have their own
    Rect at = screen(pane(), *t, tall ? Rect{0, from, 1, 1} : Rect{from, 0, 1, 1});
    r.origin = tall ? at.y : at.x;
    r.length = l.box1 - l.box0;
    Rect paper = screen(pane(), *t, {0, 0, 1, 1});
    const Rect& text = layout->page(s.page).text;
    r.index = s.page;
    r.page = tall ? paper.y : paper.x;
    r.from = tall ? text.y : text.x;
    r.to = tall ? text.bottom() : text.right();
    r.valid = true;
    return r;
}
double EditorImpl::snap(double v, std::uint32_t m) const {
    if (m & command) return v;                    // KEEP-9
    double step = area->document.settings.unit == 0 || area->document.settings.unit == 3 ? 72 / 2.54 / 4 : area->document.settings.unit == 1 ? 9 : 10;
    return std::round(v / step) * step;
}
void EditorImpl::paintRuler(Pen& p, const Rect& r, bool tall) {
    p.fill(r, theme.chromeBackground);
    if (tall) p.line(r.x + 0.5, r.y, r.x + 0.5, r.bottom(), theme.chromeBorder); else p.line(r.x, r.bottom() - 0.5, r.right(), r.bottom() - 0.5, theme.chromeBorder);
    RulerScale k = rulerScale(tall);
    if (!k.valid) return;
    p.c.save();
    p.c.clipRect(skRect(r));
    if (tall) { p.c.translate(float(r.right()), float(r.y)); p.c.rotate(90); } else p.c.translate(float(r.x), float(r.y));
    double o = k.origin - (tall ? r.y : r.x), len = k.length * zoom, h = tall ? r.width : r.height, room = tall ? r.height : r.width;
    p.fill({o, 3, len, h - 7}, theme.chromeSurface);
    bool metric = area->document.settings.unit == 0 || area->document.settings.unit == 3, inch = area->document.settings.unit == 1;
    double unit = metric ? 72 / 2.54 : inch ? 72 : 36;
    int parts = metric ? 4 : inch ? 8 : 4, every = std::max(1, int(std::ceil(24 / (unit * zoom))));
    int first = std::max(-200, int(std::floor(-o / (unit * zoom)))), last = std::min(4000, int(std::ceil((room - o) / (unit * zoom))));
    for (int i = first; i <= last; ++i) {
        double x = o + i * unit * zoom;
        if (i && i % every == 0) p.text(std::to_string(std::abs(i) * (metric || inch ? 1 : 36) * (area->document.settings.unit == 3 ? 10 : 1)), {x - 20, 3, 40, h - 9}, theme.rulerTick, 9, 1);
        if (unit * zoom / parts > 3) for (int s = 1; s < parts; ++s) { double t = x + s * unit * zoom / parts; p.line(t, h / 2 - (s * 2 == parts ? 4 : 2), t, h / 2 + (s * 2 == parts ? 1 : 0), theme.rulerTick); }
    }
    for (bool end : {false, true}) {              // the margins of the page
        double x = k.page - (tall ? r.y : r.x) + (end ? k.to : k.from) * zoom;
        p.fill({end ? x : x - 3, 3, 3, h - 7}, theme.chromeMuted, 1, drag == (end ? Drag::pageEnd : Drag::pageStart) ? 1 : 0.6);
    }
    auto mark = [&](double at, bool up) {
        double x = o + at * zoom;
        SkPaint q;
        q.setAntiAlias(true);
        q.setColor(opaque(theme.chromeAccent));
        SkPoint pts[] = {{float(x), float(up ? h - 11 : 9)}, {float(x + 5), float(up ? h - 6 : 4)}, {float(x + 5), float(up ? h - 3 : 1)}, {float(x - 5), float(up ? h - 3 : 1)}, {float(x - 5), float(up ? h - 6 : 4)}};
        for (int i = 0; i < 5; ++i) { q.setStrokeWidth(1.3f); q.setStrokeCap(SkPaint::kRound_Cap); p.c.drawLine(pts[i], pts[(i + 1) % 5], q); }
    };
    mark(k.left + k.indent, false);
    mark(k.left, true);
    mark(k.length - k.right, true);
    const Flat& f = area->flat();
    Props e = effective(area->document, *f.entries()[f.indexAt(area->selection.caret)].paragraph, nullptr);
    for (const Tab& t : e.tabs()) p.icon(1030 + std::clamp(t.align, 1, 5), {o + t.at * zoom - 7, h - 17, 14, 14}, theme.chromeText);
    p.c.restore();
}
EditorImpl::RulerPart EditorImpl::rulerPart(Point e) const {
    bool tall = sideRuler.contains(e);
    RulerScale k = rulerScale(tall);
    if (!k.valid || (!tall && !ruler.contains(e))) return {};
    double where = tall ? e.y : e.x, at = (where - k.origin) / zoom, across = tall ? sideRuler.right() - e.x : e.y - ruler.y, near = 6 / zoom;
    bool upper = across < kRowHeight / 2;
    if (upper && std::fabs(at - k.left - k.indent) < near) return {Drag::indent, -1, at};
    if (!upper && std::fabs(at - k.left) < near) return {Drag::leftMargin, -1, at};
    if (!upper && std::fabs(at - (k.length - k.right)) < near) return {Drag::rightMargin, -1, at};
    const Flat& f = area->flat();
    const Props p = effective(area->document, *f.entries()[f.indexAt(area->selection.caret)].paragraph, nullptr);
    for (std::size_t i = 0; i < p.tabs().size(); ++i) if (std::fabs(p.tabs()[i].at - at) < near) return {Drag::tab, std::int32_t(i), at};
    // The indents usually sit on the margin, so it can also be taken from the paper beside it.
    double off = where - k.page - k.from * zoom, end = where - k.page - k.to * zoom;
    if (off > -14 && off < 4) return {Drag::pageStart, -1, at};
    if (end > -4 && end < 14) return {Drag::pageEnd, -1, at};
    return {Drag::none, -1, at};
}
std::pair<double*, double> EditorImpl::pageMargin(Section& s, const Page& page, bool end) const {
    PageSetup& p = s.page;
    if (s.writing != Writing::horizontal) return {p.differentFirst && page.first ? end ? &p.firstBottom : &p.firstTop : end ? &p.bottom : &p.top, 0.0};
    bool turned = (p.facing || area->document.settings.oppositePages) && !page.right;                    // left is inside
    return {end != turned ? &p.right : &p.left, end == turned ? p.binding : 0.0};
}
std::string EditorImpl::rulerTip(const RulerPart& r, bool withValue) const {
    bool tall = sideRuler.width > 0;
    const char* key = r.kind == Drag::indent ? "ruler.indent" : r.kind == Drag::leftMargin ? tall ? "ruler.topIndent" : "ruler.leftIndent" : r.kind == Drag::rightMargin ? tall ? "ruler.bottomIndent" : "ruler.rightIndent" :
                      r.kind == Drag::tab ? "ruler.tab" : r.kind == Drag::pageStart ? tall ? "ruler.topMargin" : "ruler.leftMargin" : r.kind == Drag::pageEnd ? tall ? "ruler.bottomMargin" : "ruler.rightMargin" : nullptr;
    if (!key) return {};
    std::string s = say(key);
    if (!withValue) return s;
    const Flat& f = area->flat();
    const Props p = effective(area->document, *f.entries()[f.indexAt(area->selection.caret)].paragraph, nullptr);
    double v = 0;
    if (r.kind == Drag::indent) v = p.get(prop::indent);
    else if (r.kind == Drag::leftMargin) v = p.get(prop::left);
    else if (r.kind == Drag::rightMargin) v = p.get(prop::right);
    else if (r.kind == Drag::tab) { if (r.index < 0 || std::size_t(r.index) >= p.tabs().size()) return s; v = p.tabs()[std::size_t(r.index)].at; }
    else {
        RulerScale k = rulerScale(tall);
        if (!k.valid) return s;
        Section copy = area->section();
        v = *pageMargin(copy, layout->page(k.index), r.kind == Drag::pageEnd).first;
    }
    static const char* units[] = {"cm", "in", "pt", "mm", "pt"};
    return s + "  " + json::formatNumber(std::round(area->toUnit(v) * 100) / 100) + " " + units[std::clamp(area->document.settings.unit, 0, 4)];
}
bool EditorImpl::rulerDown(const Input& e) {
    RulerScale k = rulerScale(sideRuler.contains(e.at));
    if (!k.valid || area->locked()) return true;
    RulerPart r = rulerPart(e.at);
    dragIndex = r.index;
    dragValue = r.at;
    drag = r.kind;
    moving = false;
    if (r.kind == Drag::tab && e.clicks > 1) { drag = Drag::none; execute(753); return true; }
    if (r.kind != Drag::none || r.at < 0 || r.at > k.length) return true;
    Tab t;                                        // a new one
    t.at = snap(r.at, e.modifiers);
    t.align = area->tabKind;
    area->change("undo.tabs", [&] { area->setParagraphs([&](Props& q) { auto all = q.tabs(); all.push_back(t); q.setTabs(all); }); }, 7100);
    const Flat& now = area->flat();
    auto all = now.entries()[now.indexAt(area->selection.caret)].paragraph->props->tabs();
    for (std::size_t i = 0; i < all.size(); ++i) if (all[i].at == t.at) dragIndex = std::int32_t(i);
    drag = Drag::tab;
    return true;
}
void EditorImpl::rulerMove(const Input& e) {
    bool tall = sideRuler.width > 0;
    RulerScale k = rulerScale(tall);
    if (!k.valid) return;
    if (e.type == Input::Type::mouseUp) {
        area->endTyping();
        std::int32_t f = flags(e.modifiers);
        const char* target = drag == Drag::pageStart || drag == Drag::pageEnd ? "margin" : "ruler";
        post([this, f, target](Host& h) { fire(h, area, event::ruler, 0, f, eventInfo("ruler", target)); });
        return;
    }
    if (drag == Drag::pageStart || drag == Drag::pageEnd) {
        const bool end = drag == Drag::pageEnd;
        if (std::hypot(e.at.x - pressed.x, e.at.y - pressed.y) < 3 && !moving) return;                   // a click changes nothing
        moving = true;
        const Page& page = layout->page(k.index);
        Section copy = area->section();
        auto [margin, more] = pageMargin(copy, page, end);
        double size = tall ? page.height : page.width, other = end ? k.from : size - k.to;
        double least = std::max(36.0, copy.columns * 24.0 + (copy.columns - 1) * copy.columnSpace), where = ((tall ? e.at.y : e.at.x) - k.page) / zoom;
        double most = std::max(0.0, size - other - least - more), want = std::clamp(snap((end ? size - where : where) - more, e.modifiers), 0.0, most);
        if (*margin == want) return;
        area->change("undo.section", [&] { *pageMargin(mutableSection(area->document, area->caretSection()), page, end).first = want; }, 7101);
        dirty = true;
        return;
    }
    double at = snap(((tall ? e.at.y : e.at.x) - k.origin) / zoom, e.modifiers);
    Drag now = drag;
    double least = 12;
    area->change(now == Drag::tab ? "undo.tabs" : "undo.format", [&] {
        area->setParagraphs([&](Props& q) {
            Props full = q.over(area->document.settings.defaults);
            double left = full.get(prop::left), indent = full.get(prop::indent), right = full.get(prop::right);
            if (now == Drag::indent) q.set(prop::indent, std::min(at, k.length - right - least) - left);
            else if (now == Drag::leftMargin) { double v = std::min(at, k.length - right - least - std::max(0.0, indent)); q.set(prop::left, v); if (e.modifiers & shift) q.set(prop::indent, indent + left - v); }        // Shift: the first line stays
            else if (now == Drag::rightMargin) q.set(prop::right, std::max(k.length - std::max(at, left + std::max(0.0, indent) + least), -1000.0));
            else {
                auto all = q.tabs();
                double off = tall ? sideRuler.x - 20 - e.at.x : e.at.y - ruler.bottom() - 20;                  // pulled out of the ruler: gone
                if (std::size_t(dragIndex) >= all.size()) return;
                if (off > 0) { all.erase(all.begin() + dragIndex); dragIndex = 1 << 20; } else all[std::size_t(dragIndex)].at = std::clamp(at, 0.0, k.length);
                q.setTabs(all);
            }
        });
    }, 7100);
    if (now == Drag::tab && dragIndex < 1000) { const Flat& f = area->flat(); auto all = f.entries()[f.indexAt(area->selection.caret)].paragraph->props->tabs(); for (std::size_t i = 0; i < all.size(); ++i) if (all[i].at == std::clamp(at, 0.0, k.length)) dragIndex = std::int32_t(i); }
    dirty = true;
}

// ---- tooltips ---------------------------------------------------------------------------------------------------------------------

int& tooltipDelay() { static int ms = 600; return ms; }
void EditorImpl::setTip(std::string s) {
    if (s == tip) return;
    bool shown = tipVisible();                    // from one button to the next there is no waiting
    tip = std::move(s);
    tipOff = false;
    tipSince = Clock::now() - std::chrono::milliseconds(shown ? tooltipDelay() : 0);
    if (shown) { tipPainted = false; dirty = true; }
}
bool EditorImpl::tipVisible() const {
    if (tip.empty() || tipOff || !menus.empty()) return false;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - tipSince).count();
    return ms >= tooltipDelay() && ms < tooltipDelay() + 10000;
}
void EditorImpl::paintTip(Pen& p) {
    bool now = tipVisible();
    if (now && !tipPainted) tipPoint = pointer;   // it stays where it came up
    tipPainted = now;
    if (!now) return;
    double w = std::min(textWidth(tip, 11) + 16, std::max(40.0, width - 8)), h = 22;
    Rect r{std::clamp(tipPoint.x - 4, 4.0, std::max(4.0, width - w - 4)), tipPoint.y + 20, w, h};
    if (r.bottom() > height - 2) r.y = std::max(2.0, tipPoint.y - h - 8);
    p.fill({r.x - 1, r.y + 1, r.width + 2, r.height + 1}, 0, 5, 0.18);
    p.fill(r, theme.chromeSurface, 4);
    p.frame(r, theme.chromeBorder, 4);
    p.text(tip, {r.x + 8, r.y, r.width - 16, r.height}, theme.chromeText, 11);
}

// ---- scroll bars ------------------------------------------------------------------------------------------------------------------

Rect EditorImpl::thumb(const Pane& p, bool tall) const {
    if (!area->view[std::size_t(tall ? docProp::vScroll : docProp::hScroll)]) return {};
    double full = (tall ? extent.height : extent.width) * zoom + 32, room = tall ? p.rect.height : p.rect.width, at = (tall ? p.y : p.x) + 16;
    if (outlineView()) { full = tall ? double(headings().size()) * 26 + 32 : 0; }
    if (full <= room + 1 || room < 30) return {};
    double size = std::max(24.0, room * room / full), where = std::clamp(at / (full - room), 0.0, 1.0) * (room - size);
    return tall ? Rect{p.rect.right() + 3, p.rect.y + where, 8, size} : Rect{p.rect.x + where, p.rect.bottom() + 3, size, 8};
}
void EditorImpl::paintScrollbars(Pen& p) {
    if (canvas.width <= 0) return;
    double right = panes[std::size_t(paneCount - 1)].rect.right(), bottom = panes[std::size_t(paneCount - 1)].rect.bottom();
    p.fill({right, canvas.y, canvas.right() - right, canvas.height}, theme.chromeBackground);
    p.fill({canvas.x, bottom, canvas.width, canvas.bottom() - bottom}, theme.chromeBackground);
    if (splitX > 0 && paneCount > 1) p.fill({panes[0].rect.right(), canvas.y, 5, bottom - canvas.y}, theme.chromeBorder);
    if (splitY > 0 && paneCount > 1) p.fill({canvas.x, panes[0].rect.bottom(), right - canvas.x, 5}, theme.chromeBorder);
    for (int i = 0; i < paneCount; ++i) for (bool v : {true, false}) {
        Rect t = thumb(panes[std::size_t(i)], v);
        if (!t.width) continue;
        bool held = (drag == Drag::vThumb && v) || (drag == Drag::hThumb && !v);
        p.fill(t, theme.chromeMuted, 4, held && i == activePane ? 0.9 : 0.55);
    }
}

// ---- menus ------------------------------------------------------------------------------------------------------------------------

void EditorImpl::openMenu(std::int32_t owner, std::vector<MenuItem> items, const Rect& under) {
    menus.clear();
    menuOwner = owner;
    if (items.empty()) return;
    OpenMenu m;
    double w = 120;
    for (const MenuItem& i : items) w = std::max(w, textWidth(i.text) + (i.shortcut.empty() ? 0 : textWidth(i.shortcut, 11) + 24) + 52);
    m.rect = {under.x, under.bottom(), std::min(w, width), std::min(heightOf(items), std::max(60.0, height - 8))};
    if (m.rect.bottom() > height - 4) m.rect.y = std::max(4.0, under.y - m.rect.height > 4 ? under.y - m.rect.height : height - 4 - m.rect.height);
    m.rect.x = std::clamp(m.rect.x, 0.0, std::max(0.0, width - m.rect.width));
    m.items = std::move(items);
    for (std::size_t i = 0; i < m.items.size(); ++i) if (m.items[i].on == 1 && heightOf(m.items) > m.rect.height) m.scroll = std::clamp(double(i) * kRowHeight - m.rect.height / 2, 0.0, heightOf(m.items) - m.rect.height);
    menus.push_back(std::move(m));
    dirty = true;
}
void EditorImpl::paintMenus(Pen& p) {
    for (const OpenMenu& m : menus) {
        p.fill({m.rect.x - 1, m.rect.y + 2, m.rect.width + 2, m.rect.height + 1}, 0, 7, 0.18);
        p.fill(m.rect, theme.chromeSurface, 6);
        p.frame(m.rect, theme.chromeBorder, 6);
        p.c.save();
        p.c.clipRect(skRect({m.rect.x + 1, m.rect.y + 1, m.rect.width - 2, m.rect.height - 2}));
        double y = m.rect.y + 4 - m.scroll;
        for (std::size_t i = 0; i < m.items.size(); ++i) {
            const MenuItem& t = m.items[i];
            if (t.separator) { p.line(m.rect.x + 8, y + 4.5, m.rect.right() - 8, y + 4.5, theme.chromeBorder); y += 9; continue; }
            Rect r{m.rect.x + 4, y, m.rect.width - 8, kRowHeight};
            bool lit = std::int32_t(i) == m.hot && t.enabled;
            if (lit) p.fill(r, theme.chromeAccent, 4);
            std::uint32_t ink = lit ? theme.chromeOnAccent : t.enabled ? theme.chromeText : theme.chromeMuted;
            if (!t.enabled) p.c.saveLayerAlphaf(nullptr, 0.6f);
            if (t.on == 1) p.icon(-2, {r.x + 3, r.y + 4, 14, 14}, ink);
            if (t.on == 2) p.fill({r.x + 7, r.y + 10, 7, 2}, ink);
            double x = r.x + 22;
            if (t.color > -2) { Rect s{x, r.y + 5, 12, 12}; p.fill(s, std::uint32_t(std::max(0, t.color)), 2); p.frame(s, theme.chromeBorder, 2); x += 18; }
            p.text(t.text, {x, r.y, r.right() - x - (t.shortcut.empty() ? 8 : textWidth(t.shortcut, 11) + 14), r.height}, ink);
            p.text(t.shortcut, {r.x, r.y, r.width - 8, r.height}, ink, 11, 2);
            if (!t.items.empty()) p.icon(-4, {r.right() - 16, r.y + 5, 12, 12}, ink);
            if (!t.enabled) p.c.restore();
            y += kRowHeight;
        }
        p.c.restore();
    }
}
void EditorImpl::choose(MenuItem i) {
    menus.clear();
    menuOwner = 0;
    dirty = true;
    if (i.act) i.act(); else if (i.command) execute(i.command);
}
static std::int32_t rowAt(const OpenMenu& m, double y, double* top = nullptr) {
    double at = m.rect.y + 4 - m.scroll;
    for (std::size_t i = 0; i < m.items.size(); ++i) { double h = m.items[i].separator ? 9 : kRowHeight; if (y >= at && y < at + h) { if (top) *top = at; return m.items[i].separator ? -1 : std::int32_t(i); } at += h; }
    return -1;
}
bool EditorImpl::menuPointer(const Input& e) {
    if (menus.empty()) return false;
    std::size_t level = menus.size();
    while (level > 0 && !menus[level - 1].rect.contains(e.at)) --level;
    if (!level) {
        if (e.type == Input::Type::mouseDown) {
            std::int32_t was = menuOwner;
            menus.clear();
            menuOwner = 0;
            for (const Control& c : chrome) if (c.id == was && c.rect.contains(e.at)) return true;                 // the same menu again: closed
            for (const Control& c : chrome) if (c.visible && c.rect.contains(e.at) && c.id < 20) return false;
            return true;
        }
        if (menuOwner >= 10 && menuOwner < 20) for (const Control& c : chrome) if (c.id >= 10 && c.id < 20 && c.visible && c.id != menuOwner && c.rect.contains(e.at)) { openMenu(c.id, menuFor(c.command), c.rect); break; }       // along the bar
        return true;
    }
    OpenMenu& m = menus[level - 1];
    if (e.at.y < m.rect.y + 14 && m.scroll > 0) m.scroll = std::max(0.0, m.scroll - kRowHeight);
    if (e.at.y > m.rect.bottom() - 14 && m.scroll < heightOf(m.items) - m.rect.height) m.scroll = std::min(heightOf(m.items) - m.rect.height, m.scroll + kRowHeight);
    double top = 0;
    std::int32_t row = rowAt(m, e.at.y, &top);
    if (row != m.hot) {
        m.hot = row;
        menus.resize(level);
        if (row >= 0 && !menus[level - 1].items[std::size_t(row)].items.empty() && menus[level - 1].items[std::size_t(row)].enabled) {
            auto items = menus[level - 1].items[std::size_t(row)].items;
            Rect from = menus[level - 1].rect;
            auto keep = menus;
            std::int32_t owner = menuOwner;
            openMenu(owner, items, {from.right() - 4, top - 4, 0, 0});
            OpenMenu sub = std::move(menus[0]);
            if (sub.rect.x < from.right() - 5) sub.rect.x = std::max(0.0, from.x - sub.rect.width + 4);
            menus = std::move(keep);
            menus.push_back(std::move(sub));
        }
        dirty = true;
    }
    if (e.type == Input::Type::mouseMove || row < 0) return true;
    const MenuItem i = menus[level - 1].items[std::size_t(row)];
    if (i.enabled && i.items.empty()) choose(i);
    return true;
}
bool EditorImpl::menuKey(const Input& e) {
    OpenMenu& m = menus.back();
    dirty = true;
    auto step = [&](int d) {
        std::int32_t n = std::int32_t(m.items.size()), i = m.hot < 0 ? (d > 0 ? -1 : n) : m.hot;
        for (std::int32_t k = 0; k < n; ++k) { i = (i + d + n) % n; if (!m.items[std::size_t(i)].separator && m.items[std::size_t(i)].enabled) break; }
        m.hot = i;
        double y = 4;
        for (std::int32_t k = 0; k < i; ++k) y += m.items[std::size_t(k)].separator ? 9 : kRowHeight;
        m.scroll = std::clamp(m.scroll, std::max(0.0, y + kRowHeight + 4 - m.rect.height), y - 4);
    };
    auto along = [&](int d) {
        if (menuOwner < 10 || menuOwner >= 20) return;
        std::int32_t to = 10 + (menuOwner - 10 + d + 8) % 8;
        for (const Control& c : chrome) if (c.id == to) { openMenu(to, menuFor(c.command), c.rect); return; }
    };
    if (e.type == Input::Type::text) {                                           // the next item with that first letter
        if (e.text.empty()) return true;
        std::string want = lower(toUtf8(e.text));
        std::int32_t n = std::int32_t(m.items.size());
        for (std::int32_t k = 1; k <= n; ++k) { std::int32_t i = (std::max(0, m.hot) + k) % n; if (lower(m.items[std::size_t(i)].text).rfind(want, 0) == 0) { m.hot = i; break; } }
        return true;
    }
    switch (e.key) {
        case Key::escape: menus.pop_back(); if (menus.empty()) menuOwner = 0; break;
        case Key::up: step(-1); break;
        case Key::down: step(1); break;
        case Key::left: if (menus.size() > 1) menus.pop_back(); else along(-1); break;
        case Key::right: case Key::enter: case Key::keypadEnter: {
            if (m.hot < 0) { if (e.key == Key::right) along(1); break; }
            const MenuItem i = m.items[std::size_t(m.hot)];
            if (!i.enabled) break;
            if (i.items.empty()) { if (e.key == Key::right) along(1); else choose(i); break; }
            Rect from = m.rect;
            auto keep = menus;
            double y = from.y + 4 - m.scroll;
            for (std::int32_t k = 0; k < m.hot; ++k) y += m.items[std::size_t(k)].separator ? 9 : kRowHeight;
            openMenu(menuOwner, i.items, {from.right() - 4, y - 4, 0, 0});
            OpenMenu sub = std::move(menus[0]);
            sub.hot = 0;
            menus = std::move(keep);
            menus.push_back(std::move(sub));
            break;
        }
        default: break;
    }
    return true;
}

}  // namespace wr::ui
