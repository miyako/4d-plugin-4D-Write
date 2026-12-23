// The panels at the right side of the area (UI-6). A panel changes nothing before its button is pressed (UI-8).
// Most of them are lists of bound controls: each has a property, and only those that the user changed are written.
#include "EditorImpl.h"
#include "typography/Typography.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include <algorithm>
#include <cmath>
#include <functional>

namespace wr::ui {
using R = Control::Role;

namespace {
constexpr double kLeft = 12, kWide = 272, kSplit = 112, kSwatch = 5000;
struct Bound {
    int id = 0;
    std::function<Err(double)> set;
    std::vector<double> values;                   // of a choice
    std::string was;                              // the state it began with
};
std::string hex(double v) { if (v < 0) return {}; char b[16]; std::snprintf(b, sizeof b, "#%06X", unsigned(v)); return b; }
std::optional<double> color(std::string s) {      // empty: none
    s = trim(s);
    if (s.empty()) return -1;
    if (s[0] == '#') s.erase(0, 1);
    if (s.size() != 6 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return {};
    return double(std::stoul(s, nullptr, 16));
}
std::string plain(double v) { return json::formatNumber(std::round(v * 100) / 100); }
std::string state(const Control& c) { return c.role == R::check ? std::to_string(c.on) : c.role == R::field ? c.text : std::to_string(c.selected); }
Err invoke(Host& h, const char* name, std::vector<Arg> args) { const CommandInfo* c = findCommand(name); return c ? call(h, c->selector, args).error : Err::command; }

// Puts controls one below the other.
struct Form {
    EditorImpl& e;
    Panel& p;
    std::shared_ptr<std::vector<Bound>> bound = std::make_shared<std::vector<Bound>>();
    double y = 4;
    int next = 100;
    std::string say(const char* k) const { return e.say(k); }
    Control& add(R role, int id, Rect r, std::string name) { Control c; c.role = role; c.id = id; c.rect = r; c.name = std::move(name); p.controls.push_back(std::move(c)); return p.controls.back(); }
    void label(const std::string& text, double width = kSplit - 6) { Control& c = add(R::label, 0, {kLeft, y, width, 24}, text); c.text = text; }
    void heading(const char* key) { y += 6; Control& c = add(R::group, 0, {kLeft, y, kWide, 22}, say(key)); c.text = say(key); y += 26; }
    void note(const std::string& text) { label(text, kWide); y += 22; }
    Control& field(int id, const char* key, const std::string& text, const std::string& unit = {}) {
        label(say(key));
        Control& c = add(R::field, id, {kLeft + kSplit, y, kWide - kSplit, 24}, say(key));
        c.text = text;
        c.unit = unit;
        c.caret = std::int32_t(toUtf16(text).size());
        y += 30;
        return c;
    }
    Control& wideField(int id, const char* key, const std::string& text) {
        label(say(key), kWide);
        y += 22;
        Control& c = add(R::field, id, {kLeft, y, kWide, 24}, say(key));
        c.text = text;
        c.caret = std::int32_t(toUtf16(text).size());
        y += 32;
        return c;
    }
    Control& choice(int id, const char* key, std::vector<std::string> options, std::int32_t selected) {
        label(say(key));
        Control& c = add(R::choice, id, {kLeft + kSplit, y, kWide - kSplit, 24}, say(key));
        c.options = std::move(options);
        c.selected = selected;
        y += 30;
        return c;
    }
    Control& check(int id, const char* key, std::int32_t on) { Control& c = add(R::check, id, {kLeft, y, kWide, 22}, say(key)); c.text = say(key); c.on = on; y += 26; return c; }
    Control& list(int id, const char* key, std::vector<std::string> options, std::int32_t selected, double height) {
        Control& c = add(R::list, id, {kLeft, y, kWide, height}, say(key));
        c.options = std::move(options);
        c.selected = selected;
        if (selected >= 0) c.scroll = std::clamp((selected + 1) * kRowHeight - height / 2, 0.0, std::max(0.0, double(c.options.size()) * kRowHeight + 4 - height));
        y += height + 8;
        return c;
    }
    void colorField(int id, const char* key, double v, bool same) {
        label(say(key));
        Control& c = add(R::field, id, {kLeft + kSplit, y, kWide - kSplit - 34, 24}, say(key));
        c.text = same ? hex(v) : std::string();
        c.caret = std::int32_t(c.text.size());
        Control& s = add(R::menu, id + int(kSwatch), {kLeft + kWide - 28, y, 28, 24}, say(key));
        s.color = same ? std::int32_t(v) : -1;
        y += 30;
    }
    // Buttons side by side; the first one is the main one.
    void buttons(std::vector<std::pair<int, const char*>> all, bool main = true) {
        double w = (kWide - 8 * double(all.size() - 1)) / double(all.size()), x = kLeft;
        bool first = main;
        for (auto [id, key] : all) { Control& c = add(R::button, id, {x, y, w, 26}, say(key)); c.text = say(key); c.on = first ? 1 : 0; first = false; x += w + 8; }
        y += 34;
    }
    void okCancel(const char* ok = "ok") { y += 6; buttons({{panelOk, ok}, {panelCancel, "cancel"}}); }

    // ---- bound controls
    std::string unitName() const { static const char* n[] = {"cm", "in", "pt", "mm", "pt"}; return n[std::clamp(e.area->document.settings.unit, 0, 4)]; }
    void keep(std::function<Err(double)> set, std::vector<double> values = {}) { bound->push_back({p.controls.back().id, std::move(set), std::move(values), state(p.controls.back())}); }
    void number(const char* key, Property v, std::function<Err(double)> set, const std::string& unit = {}) { if (v.error != Err::ok) return; field(next++, key, v.same ? plain(v.value) : "", unit); keep(std::move(set)); }
    void length(const char* key, Property v, std::function<Err(double)> set) { number(key, v, std::move(set), unitName()); }
    void flag(const char* key, Property v, std::function<Err(double)> set) { if (v.error != Err::ok) return; check(next++, key, !v.same ? 2 : v.value != 0); keep(std::move(set)); }
    void one(const char* key, Property v, std::function<Err(double)> set, std::vector<std::string> names, std::vector<double> values = {}) {
        if (v.error != Err::ok) return;
        if (values.empty()) for (std::size_t i = 0; i < names.size(); ++i) values.push_back(double(i));
        std::int32_t at = -1;
        for (std::size_t i = 0; i < values.size(); ++i) if (v.same && std::fabs(values[i] - v.value) < 1e-6) at = std::int32_t(i);
        choice(next++, key, std::move(names), at);
        keep(std::move(set), std::move(values));
    }
    void paint(const char* key, Property v, std::function<Err(double)> set) {
        if (v.error != Err::ok) return;
        colorField(next++, key, v.value, v.same);
        const Control& c = p.controls[p.controls.size() - 2];
        bound->push_back({c.id, std::move(set), {-1e9}, state(c)});
    }
    std::vector<std::string> words(std::initializer_list<const char*> keys) const { std::vector<std::string> v; for (const char* k : keys) v.push_back(say(k)); return v; }
    // Shorthands for properties of the text and of the document.
    Property t(int id) const { return textProperty(*e.area, id); }
    std::function<Err(double)> st(int id) const { AreaPtr a = e.area; return [a, id](double v) { return setTextProperty(*a, id, v); }; }
    Property d(int id) const { return documentProperty(*e.area, id); }
    std::function<Err(double)> sd(int id) const { AreaPtr a = e.area; return [a, id](double v) { return setDocumentProperty(*a, id, v); }; }
    // Writes what has changed as one step; an error takes everything back.
    static Err write(EditorImpl& e, const std::vector<Bound>& all, const char* undo) {
        std::lock_guard g(e.area->mutex);
        Area& a = *e.area;
        if (a.locked()) return Err::unavailable;
        a.beginGroup();
        for (const Bound& b : all) {
            const Control* c = e.panel ? e.panel->at(b.id) : nullptr;
            if (!c || state(*c) == b.was) continue;
            Err x = Err::ok;
            if (c->role == R::check) { if (c->on != 2) x = b.set(c->on); }
            else if (c->role == R::choice) { if (c->selected >= 0) x = b.set(b.values[std::size_t(c->selected)]); }
            else if (!b.values.empty()) { auto v = color(c->text); x = v ? b.set(*v) : Err::optionValue; }
            else if (!trim(c->text).empty()) { auto v = e.panel->number(b.id); x = v ? b.set(*v) : Err::optionValue; }
            if (x != Err::ok) { a.cancelGroup(); return x; }
        }
        a.endGroup(undo);
        ++a.redraws;
        return Err::ok;
    }
    void apply(const char* undo) { EditorImpl* x = &e; p.act = [x, all = bound, undo](Host&, int id) { if (id == panelOk) x->finishPanel(write(*x, *all, undo)); }; }
};
// Text in the look that a search asks for (FND-1, FND-4).
bool looksLike(const Props& have, const Props& want) {
    for (const Props::Item& i : want.items()) { if (i.id == prop::font || i.id == prop::style) { if (have.text(i.id) != i.s) return false; } else if (have.get(i.id) != i.n) return false; }
    return true;
}
Props lookOf(Area& a, const Entry& e, std::int32_t in) {
    Props all = effective(a.document, *e.paragraph, &e.paragraph->runAt(in)), q;
    for (int id : {prop::bold, prop::italic, prop::shadow, prop::strike, prop::underline, prop::script, prop::caps, prop::size, prop::color, prop::align, prop::borderLeft, prop::borderRight, prop::borderTop, prop::borderBottom}) q.set(id, all.get(id));
    for (int id : {prop::font, prop::style}) q.set(id, all.text(id));
    return q;
}
std::optional<Finder::Hit> findLook(Area& a, Finder& finder, const Search& s, const Props& want, std::int32_t from) {
    const Flat& f = a.flat();
    if (s.text.empty()) {                         // text in that look alone, one paragraph at a time
        for (std::size_t i = f.indexAt(from); i < f.entries().size(); ++i) {
            const Entry& e = f.entries()[i];
            std::int32_t start = 0, first = -1;
            for (const Run& r : e.paragraph->runs) {
                std::int32_t end = start + r.length;
                bool ok = r.length > 0 && e.start + end > from && looksLike(lookOf(a, e, end), want);
                if (ok && first < 0) first = std::max(e.start + start, from);
                if (!ok && first >= 0) return Finder::Hit{{first, e.start + start}, {}};
                start = end;
            }
            if (first >= 0) return Finder::Hit{{first, e.start + start}, {}};
        }
        return {};
    }
    std::u16string text = f.text({0, f.length()}, true);
    for (std::int32_t at = from;;) {
        auto h = finder.find(text, at);
        if (!h || h->range.empty()) return {};
        const Range* r = &h->range;
        bool ok = true;
        for (std::int32_t k = r->first; k < r->last && ok; ++k) { const Entry& e = f.entries()[f.indexAt(k)]; if (k - e.start < e.paragraph->length()) ok = looksLike(lookOf(a, e, k - e.start + 1), want); }
        if (ok) return h;
        at = r->last;
    }
}
}  // namespace

std::optional<double> Panel::number(int id) {
    std::string s = trim(text(id));
    std::size_t comma = s.find(',');
    if (comma != std::string::npos && s.find('.') == std::string::npos) s[comma] = '.';                       // 1,5 is written so in much of Europe
    double v = 0;
    if (s.empty() || !json::parseNumber(s, v)) return {};
    return v;
}
void EditorImpl::finishPanel(Err e) {
    dirty = true;
    if (e == Err::ok) { closePanel(); return; }
    if (e == Err::cancelled) return;
    if (panel) panel->message = errorMessage(e, language);
}

void EditorImpl::openPanel(std::int32_t c) {
    auto q = std::make_unique<Panel>();
    Panel& p = *q;
    p.command = c;
    p.title = c == kPicturePanel ? say("picture") : c == kTablePanel ? say("table.properties") : commandName(language, c);
    Form f{*this, p};
    Area& a = *area;
    AreaPtr ar = area;
    auto id = Arg{a.id};
    ObjectPtr chosen = a.selectedObject();
    auto command = [&](std::function<Err(Host&, Panel&)> run) { p.act = [this, run = std::move(run)](Host& h, int b) { if (b == panelOk && panel) finishPanel(run(h, *panel)); }; };
    auto align = f.words({"align.left", "align.center", "align.right", "align.full"});
    auto section = [&](int n) { return sectionProperty(a, 0, n); };
    auto setSection = [&](int n) -> std::function<Err(double)> { return [ar, n](double v) { return setSectionProperty(*ar, 0, n, v); }; };
    auto writing = f.words({"writing.horizontal", "writing.verticalRl", "writing.verticalLr"});
    auto numbers = std::vector<std::string>{"1, 2, 3", "a, b, c", "A, B, C", "i, ii, iii", "I, II, III", "\u4E00, \u4E8C, \u4E09"};
    switch (c) {
        case 10:
            f.note("4D Write 1.0.0");
            f.note("Copyright \u00A9 2026 Keisuke Miyako");
            f.note(say("about.licences"));
            f.buttons({{panelCancel, "close"}});
            break;
        case 105:
            f.one("prefs.unit", f.d(docProp::unit), f.sd(docProp::unit), {"cm", "in", "pt", "mm", "px"});
            f.length("prefs.tab", f.d(docProp::defaultTab), f.sd(docProp::defaultTab));
            f.number("prefs.firstPage", f.d(docProp::firstPage), f.sd(docProp::firstPage));
            f.flag("prefs.opposite", f.d(docProp::opposite), f.sd(docProp::opposite));
            f.flag("prefs.rightFirst", f.d(docProp::rightFirst), f.sd(docProp::rightFirst));
            f.flag("prefs.widow", f.d(docProp::widow), f.sd(docProp::widow));
            f.flag("prefs.hyphenation", f.d(docProp::hyphenation), f.sd(docProp::hyphenation));
            f.flag("prefs.kinsoku", f.d(docProp::strictKinsoku), f.sd(docProp::strictKinsoku));
            f.flag("prefs.hanging", f.d(docProp::hanging), f.sd(docProp::hanging));
            f.length("prefs.grid", f.d(docProp::lineGrid), f.sd(docProp::lineGrid));
            f.paint("prefs.link", f.d(docProp::linkColor), f.sd(docProp::linkColor));
            f.paint("prefs.visited", f.d(docProp::visitedColor), f.sd(docProp::visitedColor));
            f.okCancel();
            f.apply("undo.document");
            break;
        case 106: {
            const PageSetup s = a.section().page;
            f.heading("page.paper");
            std::vector<std::string> names{say("page.custom")};
            auto papers = std::make_shared<std::vector<Host::Paper>>(known.papers());
            std::int32_t at = 0;
            bool wide = s.width > s.height;
            for (std::size_t i = 0; i < papers->size(); ++i) { const auto& x = (*papers)[i]; names.push_back(x.name); if (std::fabs(x.width - std::min(s.width, s.height)) < 1.5 && std::fabs(x.height - std::max(s.width, s.height)) < 1.5) at = std::int32_t(i) + 1; }
            f.choice(20, "page.size", names, at);
            f.choice(21, "page.orientation", f.words({"page.portrait", "page.landscape"}), wide);
            f.length("width", f.d(docProp::paperWidth), f.sd(docProp::paperWidth));
            int widthId = f.next - 1;
            f.length("height", f.d(docProp::paperHeight), f.sd(docProp::paperHeight));
            f.heading("page.margins");
            for (auto [key, n] : {std::pair{"top", int(docProp::topMargin)}, {"bottom", int(docProp::bottomMargin)}, {"left", int(docProp::leftMargin)}, {"right", int(docProp::rightMargin)}, {"page.binding", int(docProp::binding)}}) f.length(key, f.d(n), f.sd(n));
            f.heading("page.headers");
            for (auto [key, n] : {std::pair{"page.headerTop", int(docProp::headerTop)}, {"page.headerBottom", int(docProp::headerBottom)}, {"page.footerTop", int(docProp::footerTop)}, {"page.footerBottom", int(docProp::footerBottom)}}) f.length(key, f.d(n), f.sd(n));
            f.flag("page.differentFirst", f.d(docProp::differentFirst), f.sd(docProp::differentFirst));
            f.flag("page.differentSides", f.d(docProp::differentSides), f.sd(docProp::differentSides));
            f.one("page.writing", section(1), setSection(1), writing);
            f.okCancel();
            p.act = [this, all = f.bound, papers, widthId](Host&, int b) {
                if (b == 20 || b == 21) {         // the paper fills in its size
                    std::lock_guard g(area->mutex);
                    std::int32_t n = panel->choice(20);
                    auto w = panel->number(widthId), h2 = panel->number(widthId + 1);
                    double x = w.value_or(0) * area->unit(), y = h2.value_or(0) * area->unit();
                    if (n > 0) { x = (*papers)[std::size_t(n - 1)].width; y = (*papers)[std::size_t(n - 1)].height; }
                    if ((x > y) != (panel->choice(21) == 1)) std::swap(x, y);
                    panel->at(widthId)->text = plain(area->toUnit(x));
                    panel->at(widthId + 1)->text = plain(area->toUnit(y));
                    dirty = true;
                }
                if (b == panelOk) finishPanel(Form::write(*this, *all, "undo.document"));
            };
            break;
        }
        case 107: {
            f.y = 2;
            f.buttons({{20, "previous"}, {21, "next"}}, false);
            Control& l = f.add(R::label, 22, {kLeft, f.y, kWide, 20}, say("page"));
            l.on = 1;
            f.y += 24 + 384;
            f.buttons({{panelOk, "print"}, {panelCancel, "close"}});
            auto show = [this] { if (Control* x = panel->at(22)) x->text = say("page") + " " + std::to_string(panel->page + 1) + " / " + std::to_string(panel->preview ? panel->preview->pages() : 0); dirty = true; };
            p.act = [this, show](Host& h, int b) {
                if (b == 0) {                     // the document with its values, on the paper (KEEP-6)
                    Document d;
                    { std::lock_guard g(area->mutex); d = area->document; }
                    if (mayRunNow()) if (Err x = computeDocument(h, area, d, true); x != Err::ok) panel->message = errorMessage(x, language);
                    panel->preview = Layout::of(d, false);
                }
                std::int32_t n = panel->preview ? panel->preview->pages() : 0;
                if (b == 20) panel->page = std::max(0, panel->page - 1);
                if (b == 21) panel->page = std::max(0, std::min(n - 1, panel->page + 1));
                show();
                if (b == panelOk) { closePanel(); execute(108); }
            };
            break;
        }
        case 109: {
            f.note(say("merge.text"));
            f.field(20, "merge.table", "1");
            f.label(std::string(), kWide);
            p.controls.back().id = 21;
            f.y += 24;
            f.check(22, "merge.dialog", 1);
            f.okCancel("print");
            p.act = [this](Host& h, int b) {
                std::int32_t n = std::int32_t(panel->number(20).value_or(0));
                if (b == 0 || b == 20) { auto t = h.fieldInfo(n, 1); panel->at(21)->text = t ? t.value.table : say("merge.noTable"); dirty = true; }
                if (b == panelOk) finishPanel(printMerge(h, area, n, panel->on(22)));
            };
            break;
        }
        case 208: case 210: {
            f.wideField(20, "find.what", toUtf8(!a.selection.empty() && a.range().length() < 80 && a.flat().text(a.range()).find(u'\r') == std::u16string::npos ? a.flat().text(a.range()) : a.search.text));
            p.controls.back().anchor = 0;
            f.wideField(21, "find.with", toUtf8(a.search.with));
            f.check(22, "find.word", a.search.wholeWord);
            f.check(23, "find.case", a.search.matchCase);
            f.check(24, "find.wrap", a.search.wrap);
            f.check(27, "find.regex", a.search.regex);
            f.check(25, "find.look", 0);
            f.check(26, "find.withLook", 0);
            f.y += 4;
            f.buttons({{panelOk, "find.next"}, {31, "find.replace"}});
            f.buttons({{32, "find.all"}, {panelCancel, "close"}}, false);
            auto want = std::make_shared<Props>();
            auto give = std::make_shared<std::optional<Run>>();
            p.act = [this, want, give](Host& h, int b) {
                std::lock_guard g(area->mutex);
                Area& x = *area;
                const Flat& fl = x.flat();
                if (b == 25 && panel->on(25)) { const Entry& e = fl.entries()[fl.indexAt(x.range().first)]; *want = lookOf(x, e, std::min(x.range().first - e.start + 1, e.paragraph->length())); panel->message = say("find.lookTaken"); }
                if (b == 26) { *give = panel->on(26) ? std::optional(x.look()) : std::nullopt; if (panel->on(26)) panel->message = say("find.lookTaken"); }
                dirty = true;
                if (b != panelOk && b != 31 && b != 32) return;
                x.search = {toUtf16(panel->text(20)), toUtf16(panel->text(21)), panel->on(22), panel->on(23), panel->on(24), panel->on(27)};
                bool byLook = panel->on(25);
                if (x.search.text.empty() && !byLook) return;
                Finder finder(x.search);
                if (!x.search.text.empty() && !finder.valid()) { panel->message = say("find.badPattern"); h.beep(); return; }
                auto next = [&](std::int32_t from) { return byLook ? findLook(x, finder, x.search, *want, from) : finder.find(x.flat().text({0, x.length()}, true), from); };
                auto put = [&](const Finder::Hit& hit) { const Range r = hit.range;        // in the look of the text there, or in the one that was asked for
                    x.select(r.first, r.last);
                    if (*give) { if (x.search.text.empty()) { formatCharacters(x.document, x.selection.story, r, [&](Run& run) { run.props = (*give)->props; }); ++x.version; return r.last; } x.typing = **give; }
                    if (x.search.text.empty()) return r.last;
                    x.insertText(hit.with);
                    return x.selection.caret;
                };
                auto go = [&](std::int32_t from) { auto r = next(from); if (!r && x.search.wrap && from > 0) r = next(0); if (r) { x.select(r->range.first, r->range.last); ++x.scrolls; panel->message.clear(); } else { panel->message = say("find.none"); h.beep(); } };
                Range now = x.range();
                if (b == panelOk) go(now.empty() ? now.first : now.last);
                if (x.locked()) return;
                if (b == 31) {
                    auto here = next(now.first);
                    if (here && !now.empty() && here->range.first == now.first && here->range.last == now.last) { std::int32_t to = now.last; x.change("undo.replace", [&] { to = put(*here); x.afterEdit(to); }); go(to); } else go(now.first);
                }
                if (b == 32) {
                    std::int32_t n = 0;
                    x.change("undo.replace", [&] { 
                        std::vector<Finder::Hit> all;
                        if (byLook) for (std::int32_t at = 0; at <= x.length();) { auto r = next(at); if (!r || r->range.empty()) break; at = r->range.last; all.push_back(std::move(*r)); }
                        else all = finder.all(x.flat().text({0, x.length()}, true));
                        const std::int32_t before = x.length();
                        for (std::size_t i = all.size(); i-- > 0;) put(all[i]);          // from the end: positions stay
                        n = std::int32_t(all.size());
                        x.afterEdit(all.empty() ? std::min(x.selection.caret, x.length()) : std::clamp(all.back().range.last + x.length() - before, 0, x.length()));
                    });
                    panel->message = std::to_string(n) + " " + say("find.replaced");
                }
            };
            break;
        }
        case 401: {
            bool have = chosen && chosen->kind == Object::Kind::dateTime;
            f.choice(20, "date", f.words({"none", "date.1", "date.2", "date.3", "date.4", "date.5", "date.6", "date.7"}), have ? chosen->dateFormat : 1);
            f.choice(21, "time", f.words({"none", "time.1", "time.2", "time.3", "time.4", "time.5"}), have ? chosen->timeFormat : 0);
            f.okCancel(have ? "ok" : "insert");
            command([id](Host& h, Panel& x) { return invoke(h, "WR INSERT DATE AND TIME", {id, Arg{x.choice(20)}, Arg{x.choice(21)}}); });
            break;
        }
        case 402:
            f.choice(20, "number.what", f.words({"number.page", "number.count"}), 0);
            f.choice(21, "number.format", numbers, 0);
            f.okCancel("insert");
            command([id](Host& h, Panel& x) { return invoke(h, "WR INSERT PAGE NUMBER", {id, Arg{x.choice(21)}, Arg{x.choice(20)}}); });
            break;
        case 407: {
            bool have = chosen && chosen->reference(), isField = have && chosen->kind == Object::Kind::field;
            f.choice(20, "ref.kind", f.words({"ref.expression", "ref.field"}), isField);
            f.wideField(21, "ref.expression", have ? chosen->source : "");
            f.field(22, "ref.table", isField ? std::to_string(chosen->table) : "1");
            f.field(23, "ref.fieldNumber", isField ? std::to_string(chosen->field) : "1");
            f.label("", kWide);
            p.controls.back().id = 24;
            f.y += 24;
            f.field(25, "ref.format", have ? chosen->format : "");
            f.choice(26, "date", f.words({"none", "date.1", "date.2", "date.3", "date.4", "date.5", "date.6", "date.7"}), have ? chosen->dateFormat : 0);
            f.choice(27, "time", f.words({"none", "time.1", "time.2", "time.3", "time.4", "time.5"}), have ? chosen->timeFormat : 0);
            f.okCancel(have ? "ok" : "insert");
            p.act = [this, id](Host& h, int b) {
                bool byField = panel->choice(20) == 1;
                std::int32_t t = std::int32_t(panel->number(22).value_or(0)), n = std::int32_t(panel->number(23).value_or(0));
                panel->at(21)->enabled = !byField;
                panel->at(22)->enabled = panel->at(23)->enabled = byField;
                auto i = byField ? h.fieldInfo(t, n) : Result<FieldInfo>{{}, Err::ok};
                panel->at(24)->text = !byField ? "" : i ? "[" + i.value.table + "]" + i.value.field : errorMessage(i.error, language);
                dirty = true;
                if (b != panelOk) return;
                Arg fm{panel->text(25)}, dt{panel->choice(26)}, tm{panel->choice(27)};
                bool blocked;
                { std::lock_guard g(area->mutex); blocked = byField && area->noFields; }
                if (blocked) { finishPanel(Err::unavailable); return; }
                finishPanel(byField ? invoke(h, "WR INSERT FIELD", {id, Arg{t}, Arg{n}, fm, dt, tm}) : invoke(h, "WR INSERT EXPRESSION", {id, Arg{panel->text(21)}, fm, dt, tm}));
            };
            break;
        }
        case 408: case 9002:
            f.field(20, "table.rows", "3");
            f.field(21, "table.columns", "3");
            f.check(22, "table.header", 1);
            f.okCancel("insert");
            command([this, id](Host& h, Panel& x) {
                bool header = x.on(22);
                { std::lock_guard g(area->mutex); area->beginGroup(); }
                Err r = invoke(h, "WR INSERT TABLE", {id, Arg{std::int32_t(x.number(20).value_or(0))}, Arg{std::int32_t(x.number(21).value_or(0))}});
                std::lock_guard g(area->mutex);
                if (r != Err::ok) { area->cancelGroup(); return r; }
                if (header) setTableProperty(*area, 3, 1);
                area->endGroup("undo.table");
                return r;
            });
            break;
        case 409: {
            static const char32_t all[] = {0xA9, 0xAE, 0x2122, 0x20AC, 0xA3, 0xA5, 0xA7, 0xB6, 0x2020, 0x2021, 0x2022, 0x2026, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0xAB, 0xBB, 0xB0, 0xB1, 0xD7, 0xF7, 0x2260, 0x2264, 0x2265, 0x221E,
                0xBC, 0xBD, 0xBE, 0xB5, 0x3A9, 0x3C0, 0x2211, 0x221A, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x21D2, 0x25A0, 0x25A1, 0x25CF, 0x25CB, 0x2605, 0x2606, 0x2713, 0x2717, 0x3012, 0x203B, 0x3001, 0x3002, 0x300C, 0x300D, 0x2030, 0xBF, 0xA1, 0x2002, 0x2003, 0x2009};
            int n = 0;
            for (char32_t ch : all) {
                Control& b = f.add(R::button, 1000 + n, {kLeft + (n % 8) * 34.0, f.y + (n / 8) * 30.0, 30, 26}, "");
                std::u16string s(1, char16_t(ch));
                b.text = ch == 0x2002 ? "en" : ch == 0x2003 ? "em" : ch == 0x2009 ? "th" : toUtf8(s);
                char code[16];
                std::snprintf(code, sizeof code, "U+%04X", unsigned(ch));
                b.name = b.text + " " + code;
                ++n;
            }
            f.y += (n + 7) / 8 * 30.0 + 6;
            f.field(20, "char.code", "");
            f.buttons({{panelOk, "insert"}, {panelCancel, "close"}});
            p.act = [this](Host&, int b) {
                char32_t ch = b >= 1000 ? all[b - 1000] : 0;
                if (b == panelOk) { std::string s = trim(panel->text(20)); if (s.size() > 2 && (s[0] == 'U' || s[0] == 'u') && s[1] == '+') s.erase(0, 2); if (!s.empty() && s.size() <= 6 && s.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) ch = char32_t(std::stoul(s, nullptr, 16)); if (ch < 0x20 || ch > 0x10FFFF || (ch >= 0xD800 && ch < 0xE000) || ch == kObject) { finishPanel(Err::optionValue); return; } }
                if (!ch) return;
                std::u16string s = ch > 0xFFFF ? std::u16string{char16_t(0xD800 + ((ch - 0x10000) >> 10)), char16_t(0xDC00 + ((ch - 0x10000) & 0x3FF))} : std::u16string(1, char16_t(ch));
                std::lock_guard g(area->mutex);
                if (!area->locked()) area->change("undo.insert", [&] { area->insertText(s); });
                dirty = true;
            };
            break;
        }
        case 413: {
            const Flat& fl = a.flat();
            const Entry& e = fl.entries()[fl.indexAt(a.selection.caret)];
            std::int32_t in = std::min(a.range().first - e.start + 1, e.paragraph->length());
            auto link = in > 0 && a.range().first >= e.start ? e.paragraph->runAt(in).link : nullptr;
            auto whole = std::make_shared<std::optional<Range>>();
            std::string text = toUtf8(a.flat().text(a.range()));
            if (link) {                           // all of the link is changed
                std::int32_t at = e.start;
                for (const Run& r : e.paragraph->runs) { if (r.link == link) { if (!*whole) *whole = Range{at, at}; (*whole)->last = at + r.length; } at += r.length; }
                text = toUtf8(a.flat().text(**whole));
            }
            f.choice(20, "link.type", f.words({"link.method", "link.url", "link.document", "link.bookmark"}), link ? link->type : 1);
            f.wideField(21, "link.label", text);
            f.wideField(22, "link.target", link ? link->target : "");
            f.field(23, "link.value", link ? std::to_string(link->value) : "0");
            f.okCancel(link ? "ok" : "insert");
            if (link) f.buttons({{30, "link.remove"}}, false);
            p.act = [this, id, whole](Host& h, int b) {
                if (b == 30 && *whole) {
                    std::lock_guard g(area->mutex);
                    if (!area->locked()) area->change("undo.format", [&] { formatCharacters(area->document, area->selection.story, **whole, [](Run& r) { r.link = nullptr; }); ++area->version; });
                    closePanel();
                    return;
                }
                if (b != panelOk) return;
                std::string target = trim(panel->text(22)), label = panel->text(21);
                std::int32_t type = panel->choice(20), value = std::int32_t(panel->number(23).value_or(0));
                if (target.empty()) { finishPanel(Err::optionValue); return; }
                if (*whole) { std::lock_guard g(area->mutex); area->select((*whole)->first, (*whole)->last); }
                if (type != 3) { finishPanel(invoke(h, "WR INSERT HYPERLINK", {id, Arg{type}, Arg{1}, Arg{label}, Arg{target}, Arg{value}})); return; }
                std::lock_guard g(area->mutex);
                if (!area->locked()) area->change("undo.insert", [&] { Run look = area->look(); look.link = std::make_shared<const Link>(Link{3, target, 0, false}); Props q = *look.props; look.props = share(q.set(prop::linkLook, 1)); area->typing = look; area->insertText(toUtf16(label.empty() ? target : label)); });
                closePanel();
            };
            break;
        }
        case 414: {
            bool rtf = chosen && chosen->kind == Object::Kind::rtf, have = chosen && (rtf || chosen->kind == Object::Kind::html);
            f.choice(20, "code.kind", {"HTML", "RTF"}, rtf);
            f.wideField(21, "code.source", have ? chosen->source : "");
            f.note(say("code.note"));
            f.okCancel(have ? "ok" : "insert");
            command([id](Host& h, Panel& x) { return invoke(h, x.choice(20) ? "WR INSERT RTF EXPRESSION" : "WR INSERT HTML EXPRESSION", {id, Arg{x.text(21)}}); });
            break;
        }
        case 613: case 627: case 644: case 658: case 665: case 683: case 697: {
            int n = c == 613 ? prop::color : c == 627 ? prop::backColor : c == 644 ? prop::strikeColor : c == 658 ? prop::underlineColor : c == 665 ? prop::shadowColor : c == 683 ? prop::borderBack : prop::borderColor;
            f.paint("color", f.t(n), f.st(n));
            int field = f.next - 1;
            static const std::int32_t palette[] = {0x000000, 0x434343, 0x666666, 0x999999, 0xB7B7B7, 0xCCCCCC, 0xEFEFEF, 0xFFFFFF, 0x980000, 0xFF0000, 0xFF9900, 0xFFE600, 0x00CC19, 0x00B8D4, 0x3399FF, 0xCC00FF,
                0xE6B8AF, 0xF4CCCC, 0xFCE5CD, 0xFFF2CC, 0xD9EAD3, 0xD0E0E3, 0xCFE2F3, 0xEAD1DC, 0x85200C, 0x990000, 0xB45F06, 0xBF9000, 0x38761D, 0x134F5C, 0x0B5394, 0x741B47};
            int k = 0;
            for (std::int32_t v : palette) { Control& b = f.add(R::menu, 1000 + k, {kLeft + (k % 8) * 34.0, f.y + (k / 8) * 32.0, 30, 28}, hex(v)); b.color = v; ++k; }
            f.y += (k + 7) / 8 * 32.0 + 4;
            f.okCancel();
            p.act = [this, all = f.bound, field](Host&, int b) {
                if (b >= 1000 && b < 1100) { panel->at(field)->text = hex(palette[b - 1000]); panel->at(field + int(kSwatch))->color = palette[b - 1000]; dirty = true; }
                if (b == panelOk) finishPanel(Form::write(*this, *all, "undo.format"));
            };
            break;
        }
        case 724: case 752: {
            const Flat& fl = a.flat();
            Props now = effective(a.document, *fl.entries()[fl.indexAt(a.range().first)].paragraph, nullptr);
            std::int32_t rule = std::int32_t(now.get(prop::spacingRule));
            if (c == 752) {
                f.one("align", f.t(prop::align), f.st(prop::align), align);
                f.length("left", f.t(prop::left), f.st(prop::left));
                f.length("para.first", f.t(prop::indent), f.st(prop::indent));
                f.length("right", f.t(prop::right), f.st(prop::right));
            }
            f.choice(20, "para.rule", f.words({"para.multiple", "para.atLeast", "para.exact"}), rule);
            Property sp = f.t(prop::lineSpacing);
            f.field(21, "spacing", sp.same ? plain(now.get(prop::lineSpacing)) : "");
            std::string was = p.controls.back().text;
            if (c == 752) {
                f.length("para.before", f.t(prop::spaceBefore), f.st(prop::spaceBefore));
                f.length("para.after", f.t(prop::spaceAfter), f.st(prop::spaceAfter));
                std::vector<std::string> levels{say("para.body")};
                for (int i = 1; i <= 9; ++i) levels.push_back(say("para.level") + " " + std::to_string(i));
                f.one("para.outline", f.t(prop::outline), f.st(prop::outline), levels);
                f.flag("para.keepNext", f.t(prop::keepNext), f.st(prop::keepNext));
                f.flag("para.keepLines", f.t(prop::keepLines), f.st(prop::keepLines));
                f.flag("para.widow", f.t(prop::widow), f.st(prop::widow));
            }
            f.okCancel();
            p.act = [this, all = f.bound, rule, was](Host&, int b) {
                if (b != panelOk) return;
                std::int32_t r = panel->choice(20);
                auto v = panel->number(21);
                bool other = r != rule || panel->text(21) != was;
                if (other && (!v || *v <= 0 || *v > (r ? 1000 : 20) || (!r && *v < 0.5))) { finishPanel(Err::optionValue); return; }
                { std::lock_guard g(area->mutex); area->beginGroup(); }
                Err e = Form::write(*this, *all, "undo.format");
                std::lock_guard g(area->mutex);
                if (e != Err::ok) { area->cancelGroup(); finishPanel(e); return; }
                if (other) area->change("undo.format", [&] { area->setParagraphs([&](Props& q) { q.set(prop::lineSpacing, *v); if (r) q.set(prop::spacingRule, r); else q.unset(prop::spacingRule); }); });
                area->endGroup("undo.format");
                finishPanel(Err::ok);
            };
            break;
        }
        case 751: {
            bool same = false;
            std::string now = fontOf(a, same);
            auto fonts = std::make_shared<std::vector<std::string>>(fontFamilies());
            std::int32_t at = -1;
            for (std::size_t i = 0; i < fonts->size(); ++i) if (same && sameName((*fonts)[i], now)) at = std::int32_t(i);
            f.list(20, "font", *fonts, at, 112);
            f.number("char.size", f.t(prop::size), f.st(prop::size), "pt");
            for (auto [key, n] : {std::pair{"cmd.502", int(prop::bold)}, {"cmd.503", int(prop::italic)}, {"cmd.505", int(prop::strike)}, {"cmd.504", int(prop::shadow)}}) f.flag(key, f.t(n), f.st(n));
            f.one("underline", f.t(prop::underline), f.st(prop::underline), f.words({"none", "cmd.523", "cmd.524", "cmd.525", "cmd.530"}));
            f.one("char.position", f.t(prop::script), f.st(prop::script), f.words({"char.normal", "cmd.506", "cmd.507"}));
            f.one("char.caps", f.t(prop::caps), f.st(prop::caps), f.words({"char.normal", "cmd.508", "cmd.509"}));
            f.paint("color.text", f.t(prop::color), f.st(prop::color));
            f.paint("color.back", f.t(prop::backColor), f.st(prop::backColor));
            f.number("char.spacing", f.t(prop::spacing), f.st(prop::spacing), "pt");
            f.flag("char.kerning", f.t(prop::kerning), f.st(prop::kerning));
            f.flag("char.ligatures", f.t(prop::ligatures), f.st(prop::ligatures));
            f.one("char.emphasis", f.t(prop::emphasis), f.st(prop::emphasis), f.words({"none", "char.sesame", "char.dot", "char.circle"}));
            f.one("char.tcy", f.t(prop::tateChuYoko), f.st(prop::tateChuYoko), f.words({"off", "on", "automatic"}));
            f.okCancel();
            p.act = [this, all = f.bound, fonts, at](Host&, int b) {
                if (b != panelOk) return;
                std::int32_t n = panel->choice(20);
                { std::lock_guard g(area->mutex); area->beginGroup(); if (n != at && n >= 0) setFont(*area, (*fonts)[std::size_t(n)]); }
                Err e = Form::write(*this, *all, "undo.format");
                std::lock_guard g(area->mutex);
                if (e == Err::ok) area->endGroup("undo.format"); else area->cancelGroup();
                finishPanel(e);
            };
            break;
        }
        case 753: {
            const Flat& fl = a.flat();
            auto tabs = std::make_shared<std::vector<Tab>>(effective(a.document, *fl.entries()[fl.indexAt(a.selection.caret)].paragraph, nullptr).tabs());
            auto kinds = f.words({"cmd.1031", "cmd.1032", "cmd.1033", "cmd.1034", "cmd.1035"});
            f.list(20, "tabs", {}, tabs->empty() ? -1 : 0, 112);
            f.field(21, "tabs.at", "", f.unitName());
            f.choice(22, "tabs.kind", kinds, a.tabKind - 1);
            f.choice(23, "tabs.leader", {say("none"), ". . .", "- - -", "_____", "\u00B7\u00B7\u00B7"}, 0);
            f.buttons({{30, "tabs.set"}, {31, "tabs.remove"}, {32, "tabs.removeAll"}}, false);
            f.okCancel();
            static const char16_t leaders[] = {0, u'.', u'-', u'_', u'\u00B7'};
            p.act = [this, tabs, kinds](Host&, int b) {
                std::lock_guard g(area->mutex);
                Control& l = *panel->at(20);
                auto fill = [&] { l.options.clear(); for (const Tab& t : *tabs) l.options.push_back(plain(area->toUnit(t.at)) + "  " + kinds[std::size_t(std::clamp(t.align, 1, 5) - 1)] + (t.leader.empty() ? "" : "  " + toUtf8(t.leader + t.leader + t.leader))); l.selected = std::min(l.selected, std::int32_t(tabs->size()) - 1); };
                if (b == 30) {
                    auto v = panel->number(21);
                    double at = v ? *v * area->unit() : -1;
                    if (at < 0 || at > 14400 || tabs->size() >= 200) { finishPanel(Err::optionValue); return; }
                    std::erase_if(*tabs, [&](const Tab& t) { return std::fabs(t.at - at) < 0.05; });
                    char16_t c1 = leaders[std::clamp(panel->choice(23), 0, 4)];
                    tabs->push_back({at, panel->choice(22) + 1, c1 ? std::u16string(1, c1) : std::u16string()});
                    std::sort(tabs->begin(), tabs->end(), [](const Tab& x, const Tab& y) { return x.at < y.at; });
                    for (std::size_t i = 0; i < tabs->size(); ++i) if ((*tabs)[i].at == at) l.selected = std::int32_t(i);
                }
                if (b == 31 && l.selected >= 0 && std::size_t(l.selected) < tabs->size()) tabs->erase(tabs->begin() + l.selected);
                if (b == 32) tabs->clear();
                fill();
                if ((b == 0 || b == 20) && l.selected >= 0) {
                    const Tab& t = (*tabs)[std::size_t(l.selected)];
                    panel->at(21)->text = plain(area->toUnit(t.at));
                    panel->at(22)->selected = std::clamp(t.align, 1, 5) - 1;
                    panel->at(23)->selected = 0;
                    for (int i = 1; i < 5; ++i) if (!t.leader.empty() && t.leader[0] == leaders[i]) panel->at(23)->selected = i;
                }
                dirty = true;
                if (b == panelOk) { if (!area->locked()) area->change("undo.tabs", [&] { area->setParagraphs([&](Props& q) { q.setTabs(*tabs); }); }); closePanel(); }
            };
            break;
        }
        case 754: {
            for (auto [n, k] : {std::pair{"cmd.1005", int(prop::borderLeft)}, {"cmd.1007", int(prop::borderRight)}, {"cmd.1015", int(prop::borderTop)}, {"cmd.1016", int(prop::borderBottom)}, {"cmd.1006", int(prop::borderInTop)}, {"cmd.1008", int(prop::borderInBottom)}}) f.flag(n, f.t(k), f.st(k));
            std::vector<std::string> styles;
            for (const char* t : {"1 pt", "2 pt", "3 pt"}) styles.push_back(t);
            for (const char* k : {"border.dotted", "border.dashed", "border.longDashes", "border.double", "border.thickThin", "border.triple", "border.thinThick"}) styles.push_back(say(k));
            for (const char* t : {"0.5 pt", "0.25 pt"}) styles.push_back(t);
            f.one("border.style", f.t(prop::borderStyle), f.st(prop::borderStyle), styles);
            f.paint("color.border", f.t(prop::borderColor), f.st(prop::borderColor));
            f.paint("color.borderBack", f.t(prop::borderBack), f.st(prop::borderBack));
            f.length("border.space", f.t(prop::borderSpace), f.st(prop::borderSpace));
            f.okCancel();
            f.apply("undo.format");
            break;
        }
        case 755: {
            Property s = f.t(prop::style);
            f.list(20, "styles", {}, s.same && s.value > 0 ? std::int32_t(s.value) - 1 : 0, 156);
            f.buttons({{panelOk, "style.apply"}, {31, "style.update"}, {32, "delete"}});
            f.heading("style.new");
            f.field(21, "name", "");
            f.field(22, "style.shortcut", "");
            f.check(23, "style.paragraph", 1);
            f.buttons({{33, "style.create"}, {34, "style.rename"}}, false);
            f.buttons({{panelCancel, "close"}}, false);
            p.act = [this](Host&, int b) {
                std::lock_guard g(area->mutex);
                Area& x = *area;
                Control& l = *panel->at(20);
                std::int32_t n = l.selected + 1;
                bool any = n >= 1 && std::size_t(n) <= x.document.styles.size();
                Err e = Err::ok;
                std::string name = trim(panel->text(21));
                auto shortcut = [&] { std::u16string u = toUtf16(panel->text(22)); if (u.size() > 1) u.resize(std::size_t(clusterEnd(u, 1))); return toUtf8(u); };
                auto taken = [&](std::int32_t but) { for (std::size_t i = 0; i < x.document.styles.size(); ++i) if (std::int32_t(i) + 1 != but && sameName(x.document.styles[i].name, name)) return true; return false; };
                if (b >= 30 || b == panelOk) { if (x.locked()) e = Err::unavailable; }
                if (e == Err::ok && any && b == panelOk) e = applyStyle(x, n);
                if (e == Err::ok && any && b == 31) {                              // takes the look of the selection, and all text that uses it
                    Props look = x.look().props->without({});
                    const Flat& fl = x.flat();
                    const Paragraph& q = *fl.entries()[fl.indexAt(x.range().first)].paragraph;
                    x.beginGroup();
                    x.change("undo.style", [&] { Style& s2 = x.document.styles[std::size_t(n - 1)]; Props v = s2.paragraph ? look.over(*q.props) : look; s2.props = v.unset(prop::style); });
                    e = updateStyle(x, n);
                    x.endGroup("undo.style");
                }
                if (e == Err::ok && any && b == 32) e = deleteStyle(x, n);
                if (e == Err::ok && (b == 33 || (b == 34 && any))) {
                    if (name.empty() || taken(b == 34 ? n : 0)) e = Err::optionValue;
                    else if (b == 33) {
                        Style s2;
                        s2.id = newId('y'); s2.name = name; s2.shortcut = shortcut(); s2.paragraph = panel->on(23);
                        const Flat& fl = x.flat();
                        s2.props = *x.look().props;
                        if (s2.paragraph) s2.props = s2.props.over(*fl.entries()[fl.indexAt(x.range().first)].paragraph->props);
                        s2.props.unset(prop::style);
                        x.change("undo.style", [&] { x.document.styles.push_back(s2); });
                        l.selected = std::int32_t(x.document.styles.size()) - 1;
                    } else x.change("undo.style", [&] { Style& s2 = x.document.styles[std::size_t(n - 1)]; if (!s2.reserved) s2.name = name; s2.shortcut = shortcut(); s2.paragraph = panel->on(23); });
                }
                panel->message = e == Err::ok ? "" : errorMessage(e, language);
                l.options.clear();
                for (const Style& s2 : x.document.styles) l.options.push_back(s2.name + (s2.shortcut.empty() ? "" : "   \u21E7\u2318" + s2.shortcut));
                l.selected = std::min(l.selected, std::int32_t(l.options.size()) - 1);
                if ((b == 0 || b == 20) && l.selected >= 0) { const Style& s2 = x.document.styles[std::size_t(l.selected)]; panel->at(21)->text = s2.name; panel->at(22)->text = s2.shortcut; panel->at(23)->on = s2.paragraph; }
                dirty = true;
            };
            break;
        }
        case 756:
            f.number("columns", f.d(docProp::columns), f.sd(docProp::columns));
            f.length("columns.space", f.d(docProp::columnSpace), f.sd(docProp::columnSpace));
            f.flag("columns.line", f.d(docProp::columnSeparators), f.sd(docProp::columnSeparators));
            f.okCancel();
            f.apply("undo.section");
            break;
        case 801: {
            const Info& i = a.document.info;
            f.wideField(20, "info.title", i.title); f.wideField(21, "info.subject", i.subject); f.wideField(22, "info.author", i.author); f.wideField(23, "info.company", i.company); f.wideField(24, "info.notes", i.notes);
            f.okCancel();
            command([id](Host& h, Panel& x) { return invoke(h, "WR SET DOCUMENT INFO", {id, Arg{x.text(20)}, Arg{x.text(21)}, Arg{x.text(22)}, Arg{x.text(23)}, Arg{x.text(24)}}); });
            break;
        }
        case 802: case 9012:
            for (auto [key, n] : {std::pair{"stats.characters", 0}, {"stats.words", 1}, {"stats.paragraphs", 2}, {"stats.lines", 10}, {"stats.pages", 11}, {"stats.sections", 101}, {"stats.tables", 100}, {"stats.pictures", 13}, {"stats.footnotes", 102}, {"stats.bookmarks", 103}, {"stats.styles", 12}}) {
                f.label(say(key), 170);
                Control& v = f.add(R::label, 0, {kLeft + 180, f.y, kWide - 180, 24}, say(key));
                v.text = std::to_string(countOf(a, n));
                v.on = 2;
                f.y += 24;
            }
            f.y += 8;
            f.buttons({{panelCancel, "close"}});
            break;
        case 805: {
            f.note(say("spell.word"));
            Control& w = f.add(R::field, 20, {kLeft, f.y, kWide, 24}, say("spell.word"));
            (void)w;
            f.y += 32;
            f.list(21, "spell.suggestions", {}, -1, 134);
            f.buttons({{panelOk, "spell.change"}, {31, "spell.changeAll"}});
            f.buttons({{32, "spell.ignore"}, {33, "spell.ignoreAll"}}, false);
            f.buttons({{34, "spell.learn"}, {panelCancel, "close"}}, false);
            auto at = std::make_shared<Range>();
            p.act = [this, at](Host& h, int b) {
                std::string word, with = panel->text(20);
                if (b == 21) { const Control& l = *panel->at(21); if (l.selected >= 0) panel->at(20)->text = l.options[std::size_t(l.selected)]; dirty = true; return; }
                if (b != 0 && b < 30 && b != panelOk) return;
                std::int32_t from = 0;
                {
                    std::lock_guard g(area->mutex);
                    from = b == 0 ? 0 : at->last;
                    if (b != 0 && at->last <= area->length()) word = toUtf8(area->flat().text(*at));
                    if ((b == panelOk || b == 31) && !at->empty() && !area->locked()) {
                        if (b == panelOk) { area->select(at->first, at->last); area->change("undo.replace", [&] { area->insertText(toUtf16(with)); }); from = at->first + std::int32_t(toUtf16(with).size()); }
                        else { std::int32_t keep = at->first; area->select(0, 0); replaceText(*area, {toUtf16(word), toUtf16(with), true, true, true, false}, true); from = keep; }
                    }
                }
                if (b == 33) ignoredWords.insert(word);
                if (b == 34) { h.learn(word); spelled.clear(); }
                for (;;) {                        // the next word that is wrong
                    ParagraphPtr q;
                    std::int32_t start = 0;
                    std::string lang;
                    {
                        std::lock_guard g(area->mutex);
                        const Flat& fl = area->flat();
                        if (from > fl.length()) break;
                        const Entry& e = fl.entries()[fl.indexAt(from)];
                        q = e.paragraph; start = e.start;
                        lang = q->runs[0].props->text(prop::languageTag);
                        if (lang.empty()) lang = languageTagOf(area->document.settings.language);
                    }
                    for (Range r : h.misspelled(q->text, lang)) {
                        if (start + r.first < from || ignoredWords.count(toUtf8(q->text.substr(std::size_t(r.first), std::size_t(r.length()))))) continue;
                        std::string bad = toUtf8(q->text.substr(std::size_t(r.first), std::size_t(r.length())));
                        auto better = h.suggestions(bad, lang);
                        std::lock_guard g(area->mutex);
                        *at = {start + r.first, start + r.last};
                        area->select(at->first, at->last);
                        ++area->scrolls;
                        panel->at(20)->text = better.empty() ? bad : better[0];
                        panel->at(21)->options = better;
                        panel->at(21)->selected = better.empty() ? -1 : 0;
                        panel->message = say("spell.notFound") + " " + bad;
                        dirty = true;
                        return;
                    }
                    from = start + q->length() + 1;
                }
                *at = {};
                panel->at(20)->text.clear();
                panel->at(21)->options.clear();
                panel->message = say("spell.done");
                dirty = true;
            };
            break;
        }
        case 806: {
            std::vector<double> ids;
            std::vector<std::string> names;
            for (const auto& [lcid, name] : knownLanguages()) { ids.push_back(lcid); names.push_back(name); }
            f.one("language.text", f.t(prop::language), f.st(prop::language), names, ids);
            f.one("language.document", f.d(docProp::language), f.sd(docProp::language), names, ids);
            f.okCancel();
            f.apply("undo.format");
            break;
        }
        case 807:
            f.field(20, "page", std::to_string(a.document.settings.firstPage));
            f.okCancel("goto");
            command([this](Host&, Panel& x) {
                auto n = x.number(20);
                std::lock_guard g(area->mutex);
                auto l = area->layout();
                for (std::int32_t i = 0; n && i < l->pages(); ++i) if (double(l->page(i).number) == *n) { area->selectStory({}); std::int32_t to = l->page(i).low + l->shift(i); area->select(to, to); ++area->scrolls; return Err::ok; }
                return Err::optionValue;
            });
            break;
        case 1028:
            f.field(20, "bullet.char", "\u2022");
            f.okCancel();
            command([this](Host&, Panel& x) {
                std::u16string u = toUtf16(trim(x.text(20)));
                if (u.empty()) return Err::optionValue;
                std::lock_guard g(area->mutex);
                return setTextProperty(*area, prop::bullet, u[0]);
            });
            break;
        case 9003:
            f.choice(20, "section.kind", f.words({"section.nextPage", "section.continuous", "section.even", "section.odd"}), 0);
            f.okCancel("insert");
            command([id](Host& h, Panel& x) { return invoke(h, "WR INSERT SECTION BREAK", {id, Arg{x.choice(20)}}); });
            break;
        case 9004: {
            const Flat& fl = a.flat();
            const Entry& e = fl.entries()[fl.indexAt(a.range().first)];
            auto r = a.selection.empty() || !e.paragraph->length() ? nullptr : e.paragraph->runAt(std::min(a.range().first - e.start + 1, e.paragraph->length())).ruby;
            f.note(toUtf8(a.flat().text(a.range())));
            f.wideField(20, "ruby.text", r ? toUtf8(r->text) : "");
            f.choice(21, "align", f.words({"align.center", "ruby.distribute", "ruby.start", "ruby.end"}), r ? r->align : 0);
            f.okCancel();
            command([id](Host& h, Panel& x) { return invoke(h, "WR SET RUBY", {id, Arg{x.text(20)}, Arg{x.choice(21)}}); });
            break;
        }
        case 9005:
            f.wideField(20, "note.text", "");
            f.okCancel("insert");
            command([id](Host& h, Panel& x) { return invoke(h, "WR INSERT FOOTNOTE", {id, Arg{x.text(20)}}); });
            break;
        case 9006: {
            std::vector<std::string> names;
            auto places = std::make_shared<std::vector<std::int32_t>>();
            for (const Entry& e : Flat(a.document, {}).entries()) for (const Bookmark& b : e.paragraph->bookmarks) { names.push_back(b.name); places->push_back(e.start + b.first); }
            f.list(20, "bookmarks", names, names.empty() ? -1 : 0, 112);
            f.buttons({{30, "goto"}}, false);
            f.field(21, "name", "");
            f.okCancel("insert");
            p.act = [this, id, places](Host& h, int b) {
                std::int32_t n = panel->choice(20);
                if (b == 30 && n >= 0) { std::lock_guard g(area->mutex); area->selectStory({}); std::int32_t to = std::min((*places)[std::size_t(n)], area->length()); area->select(to, to); ++area->scrolls; }
                if (b == panelOk) finishPanel(invoke(h, "WR INSERT BOOKMARK", {id, Arg{panel->text(21)}}));
            };
            break;
        }
        case kPicturePanel: {
            std::int32_t n = a.selectedPicture();
            if (PagePicture* x = n ? a.pagePicture(n) : nullptr) {
                auto set = [ar, n](auto fn) -> std::function<Err(double)> { return [ar, n, fn](double v) { PagePicture* y = ar->pagePicture(n); if (!y) return Err::picture; PagePicture z = *y; if (!fn(z, v * ar->unit(), v)) return Err::optionValue; ar->change("undo.picture", [&] { *ar->pagePicture(n) = z; ++ar->version; }); return Err::ok; }; };
                auto ln = [&](double v) { return Property{Err::ok, a.toUnit(v)}; };
                f.length("width", ln(x->width), set([](PagePicture& z, double v, double) { z.width = v; return v > 0 && v <= 14400; }));
                f.length("height", ln(x->height), set([](PagePicture& z, double v, double) { z.height = v; return v > 0 && v <= 14400; }));
                f.length("picture.x", ln(x->x), set([](PagePicture& z, double v, double) { z.x = v; return std::fabs(v) <= 14400; }));
                f.length("picture.y", ln(x->y), set([](PagePicture& z, double v, double) { z.y = v; return std::fabs(v) <= 14400; }));
                f.number("picture.rotation", {Err::ok, x->rotation}, set([](PagePicture& z, double, double v) { z.rotation = v; return std::fabs(v) <= 360; }), "\u00B0");
                f.one("picture.pages", {Err::ok, double(std::min(x->page, 0) < -9 ? x->page : 1)}, set([page = std::max(1, x->page)](PagePicture& z, double, double v) { z.page = v > 0 ? page : std::int32_t(v); return true; }), f.words({"picture.thisPage", "picture.everyPage", "picture.rightPages", "picture.leftPages"}), {1, -10, -11, -12});
                f.one("picture.wrap", {Err::ok, double(x->wrap)}, set([](PagePicture& z, double, double v) { z.wrap = std::int32_t(v); return true; }), f.words({"none", "picture.square", "picture.tight", "picture.topBottom"}));
                f.one("picture.mode", {Err::ok, double(x->mode)}, set([](PagePicture& z, double, double v) { z.mode = std::int32_t(v); return true; }), f.words({"picture.cropped", "picture.croppedCentered", "picture.tiled", "picture.stretched", "picture.fitted", "picture.fittedCentered"}));
                f.flag("picture.behind", {Err::ok, double(x->behind)}, set([](PagePicture& z, double, double v) { z.behind = v != 0; return true; }));
                f.flag("picture.lock", {Err::ok, double(x->lockAspect)}, set([](PagePicture& z, double, double v) { z.lockAspect = v != 0; return true; }));
                f.wideField(20, "picture.alt", x->alt);
            } else if (chosen && chosen->kind == Object::Kind::picture) {
                std::int32_t at = a.range().first;
                auto set = [ar, at](auto fn) -> std::function<Err(double)> { return [ar, at, fn](double v) { ar->select(at, at + 1); ObjectPtr y = ar->selectedObject(); if (!y) return Err::picture; Object z = *y; if (!fn(z, v * ar->unit(), v)) return Err::optionValue; ar->change("undo.picture", [&] { replaceObject(ar->document, ar->selection.story, at, std::make_shared<const Object>(std::move(z))); ++ar->version; ar->select(at, at + 1); }); return Err::ok; }; };
                f.length("width", {Err::ok, a.toUnit(chosen->width)}, set([](Object& z, double v, double) { z.width = v; return v > 0 && v <= 14400; }));
                f.length("height", {Err::ok, a.toUnit(chosen->height)}, set([](Object& z, double v, double) { z.height = v; return v > 0 && v <= 14400; }));
                f.number("picture.rotation", {Err::ok, chosen->rotation}, set([](Object& z, double, double v) { z.rotation = v; return std::fabs(v) <= 360; }), "\u00B0");
                f.flag("picture.lock", {Err::ok, double(chosen->lockAspect)}, set([](Object& z, double, double v) { z.lockAspect = v != 0; return true; }));
                f.wideField(20, "picture.alt", chosen->alt);
            } else return;
            f.okCancel();
            p.act = [this, id, all = f.bound, was = p.text(20)](Host& h, int b) {
                if (b != panelOk) return;
                std::string alt = panel->text(20);
                { std::lock_guard g(area->mutex); area->beginGroup(); }
                Err e = Form::write(*this, *all, "undo.picture");
                if (e == Err::ok && alt != was) e = invoke(h, "WR SET ATTRIBUTE", {id, Arg{std::string("picture")}, Arg{std::string("altText")}, Arg{alt}});
                std::lock_guard g(area->mutex);
                if (e == Err::ok) area->endGroup("undo.picture"); else area->cancelGroup();
                finishPanel(e);
            };
            break;
        }
        case kTablePanel: {
            auto g = [&](int n) { return tableProperty(a, n); };
            auto s = [ar](int n) -> std::function<Err(double)> { return [ar, n](double v) { return setTableProperty(*ar, n, v); }; };
            f.heading("table");
            f.number("table.headerRows", g(3), s(3));
            f.flag("table.splitRows", g(4), s(4));
            f.one("align", g(5), s(5), f.words({"align.left", "align.center", "align.right"}));
            f.heading("table.cells");
            f.length("table.columnWidth", g(6), s(6));
            f.length("table.rowHeight", g(7), s(7));
            f.one("table.rowRule", g(8), s(8), f.words({"automatic", "para.atLeast", "para.exact"}));
            f.one("table.vertical", g(9), s(9), f.words({"top", "middle", "bottom"}));
            f.paint("table.shading", g(10), s(10));
            f.length("table.border", g(15), s(15));
            f.paint("color.border", g(16), s(16));
            for (auto [key, n] : {std::pair{"top", 11}, {"right", 12}, {"bottom", 13}, {"left", 14}}) f.length(key, g(n), s(n));
            f.okCancel();
            f.apply("undo.table");
            break;
        }
        default: return;
    }
    p.height = f.y;
    menus.clear();
    marked.clear();
    panel = std::move(q);
    dirty = true;
    for (std::size_t i = 0; i < p.controls.size() && p.focus < 0; ++i) { const Control& k = p.controls[i]; if (k.enabled && k.id && (k.role == R::field || k.role == R::choice || k.role == R::check || k.role == R::list)) p.focus = std::int32_t(i); }
    if (p.focus < 0) for (std::size_t i = 0; i < p.controls.size(); ++i) if (p.controls[i].role == R::button) { p.focus = std::int32_t(i); break; }
    tellPanel(0);                                 // fills in what the panel needs from the host
}

void EditorImpl::paintPanel(Pen& p) {
    const Rect& b = panelBox;
    p.fill(b, theme.chromeBackground);
    p.line(b.x + 0.5, b.y, b.x + 0.5, b.bottom(), theme.chromeBorder);
    p.text(panel->title, {b.x + kLeft, b.y + 8, kWide - 24, 24}, theme.chromeText, 14, 0, true);
    p.icon(-3, {b.right() - 30, b.y + 11, 16, 16}, theme.chromeMuted);
    double foot = panel->message.empty() ? 0 : 28;
    p.c.save();
    p.c.clipRect(skRect({b.x + 1, b.y + 38, b.width - 1, b.height - 38 - foot}));
    for (std::size_t i = 0; i < panel->controls.size(); ++i) {
        Control c = panel->controls[i];
        c.rect = controlRect(c);
        if (c.rect.bottom() < b.y || c.rect.y > b.bottom()) continue;
        bool focus = focused && std::int32_t(i) == panel->focus && menus.empty();
        paintControl(p, c, hot == 100000 + c.id && c.id, pressedId == 100000 + c.id && c.id, focus, focus ? marked : std::u16string());
    }
    if (panel->preview && panel->page < panel->preview->pages()) {
        const Page& g = panel->preview->page(panel->page);
        double k = std::min(kWide / g.width, 376 / g.height), w = g.width * k, h = g.height * k;
        Rect at{b.x + kLeft + (kWide - w) / 2, b.y + 40 + 62 - panel->scroll, w, h};
        int pw = 0, ph = 0;
        PageLook look;
        look.scale = scale;
        if (auto image = pageImage(*panel->preview, panel->page, k * scale, look, &pw, &ph)) {
            SkPixmap m(SkImageInfo::Make(pw, ph, kBGRA_8888_SkColorType, kPremul_SkAlphaType), image.value.data(), std::size_t(pw) * 4);
            p.c.drawImageRect(SkImages::RasterFromPixmapCopy(m), skRect(at), SkSamplingOptions(SkFilterMode::kLinear), nullptr);
        }
        p.frame(at, theme.chromeBorder);
    }
    p.c.restore();
    if (foot) { p.fill({b.x + 1, b.bottom() - foot, b.width - 1, foot}, theme.chromeSurface); p.line(b.x, b.bottom() - foot, b.right(), b.bottom() - foot, theme.chromeBorder); p.text(panel->message, {b.x + kLeft, b.bottom() - foot, kWide, foot}, theme.chromeText, 11); }
}
void EditorImpl::press(Control& c) {              // what a click or the space bar does
    if (!c.enabled) return;
    if (c.role == R::check) { c.on = c.on == 1 ? 0 : 1; tellPanel(c.id); }
    else if (c.role == R::button && c.id == panelCancel) { tellPanel(c.id); closePanel(); }
    else if (c.role == R::button || (c.role == R::menu && c.id < int(kSwatch))) tellPanel(c.id);
    else if (c.role == R::menu) {                 // the colours of a colour field
        std::vector<MenuItem> m;
        auto one = [&](std::int32_t v, const std::string& name) { MenuItem i; i.text = name; i.color = v; i.act = [this, v, id = c.id] { if (!panel) return; if (Control* f = panel->at(id - int(kSwatch))) { f->text = hex(v); f->caret = f->anchor = std::int32_t(f->text.size()); } if (Control* s = panel->at(id)) s->color = v; tellPanel(id - int(kSwatch)); }; m.push_back(i); };
        one(-1, say("none"));
        for (std::int32_t k = 602; k <= 612; ++k) { MenuItem i = item(k); static constexpr std::int32_t v[] = {0x000000, 0xFF0000, 0xFF9900, 0xFFE600, 0x00CC19, 0x3399FF, 0xCC00FF, 0xFFFFFF, 0xCCCCCC, 0x999999, 0x666666}; one(v[k - 602], i.text); }
        openMenu(100000 + c.id, m, controlRect(c));
    } else if (c.role == R::choice) {
        std::vector<MenuItem> m;
        for (std::size_t k = 0; k < c.options.size(); ++k) { MenuItem i; i.text = c.options[k]; i.on = std::int32_t(k) == c.selected; i.act = [this, k, id = c.id] { if (!panel) return; if (Control* x = panel->at(id)) x->selected = std::int32_t(k); tellPanel(id); }; m.push_back(i); }
        openMenu(100000 + c.id, m, controlRect(c));
        if (!menus.empty()) menus[0].hot = c.selected;
    }
    dirty = true;
}
bool EditorImpl::panelPointer(const Input& e) {
    using T = Input::Type;
    if (!panel) return false;
    if (e.type == T::mouseDown) {
        if (e.at.y < panelBox.y + 38) { if (e.at.x > panelBox.right() - 38) closePanel(); return true; }
        for (std::size_t i = 0; i < panel->controls.size(); ++i) {
            Control& c = panel->controls[i];
            Rect r = controlRect(c);
            if (!r.contains(e.at) || c.role == R::label || c.role == R::group || !c.enabled) continue;
            panel->focus = std::int32_t(i);
            dragId = c.id;
            pressedId = 100000 + c.id;
            drag = c.role == R::field ? Drag::field : Drag::list;
            if (c.role == R::field) {
                Control on = c;
                on.rect = r;
                c.caret = fieldPosition(on, e.at.x);
                if (!(e.modifiers & shift)) c.anchor = c.caret;
                if (e.clicks > 1) { c.anchor = 0; c.caret = std::int32_t(toUtf16(c.text).size()); drag = Drag::list; }
            } else if (c.role == R::list) {
                std::int32_t row = std::int32_t((e.at.y - r.y - 2 + c.scroll) / kRowHeight);
                if (row >= 0 && std::size_t(row) < c.options.size()) { c.selected = row; tellPanel(c.id); if (e.clicks > 1 && panel->at(panelOk)) tellPanel(panelOk); }
            } else if (c.role == R::choice) { press(c); drag = Drag::none; pressedId = 0; }
            return true;
        }
        return true;
    }
    Control* c = panel->at(dragId);
    if (!c) return true;
    if (e.type == T::mouseMove && drag == Drag::field) { Control on = *c; on.rect = controlRect(*c); c->caret = fieldPosition(on, e.at.x); dirty = true; }
    if (e.type == T::mouseUp && c->role != R::field && c->role != R::list && c->role != R::choice && controlRect(*c).contains(e.at)) press(*c);
    return true;
}
bool EditorImpl::panelKey(const Input& e) {
    using T = Input::Type;
    if (!panel || panel->focus < 0 || std::size_t(panel->focus) >= panel->controls.size()) return false;
    Control& c = panel->controls[std::size_t(panel->focus)];
    dirty = true;
    if (e.type == T::key && e.key == Key::tab) {
        std::int32_t n = std::int32_t(panel->controls.size()), d = e.modifiers & shift ? -1 : 1, i = panel->focus;
        for (std::int32_t k = 0; k < n; ++k) { i = (i + d + n) % n; const Control& x = panel->controls[std::size_t(i)]; if (x.enabled && x.id && x.role != R::label && x.role != R::group) break; }
        panel->focus = i;
        Control& x = panel->controls[std::size_t(i)];
        if (x.role == R::field) { x.anchor = 0; x.caret = std::int32_t(toUtf16(x.text).size()); }
        double room = panelBox.height - 40 - 28;
        panel->scroll = std::clamp(panel->scroll, std::max(0.0, x.rect.bottom() + 8 - room), std::max(0.0, x.rect.y - 8));
        return true;
    }
    bool enter = e.type == T::key && (e.key == Key::enter || e.key == Key::keypadEnter), space = e.type == T::text && e.text == u" ";
    if (enter) { if (c.role == R::button || c.role == R::menu) press(c); else if (Control* ok = panel->at(panelOk)) press(*ok); return true; }
    if (c.role == R::field) {
        std::string before = c.text;
        int id = c.id;
        if (e.type == T::text && (e.modifiers & command)) {                       // the clipboard needs the host
            post([this, e, p = panel.get()](Host& h) {
                if (panel.get() != p || panel->focus < 0) return;
                Control& f = panel->controls[std::size_t(panel->focus)];
                char16_t k = e.text.empty() ? 0 : char16_t(e.text[0] | 0x20);
                Host::Clipboard clip = k == u'v' ? h.readClipboard() : Host::Clipboard{};
                bool had = !clip.text.empty();
                editField(f, e, &clip);
                if (!had && !clip.text.empty()) h.writeClipboard(clip);
                tellPanel(f.id);
                dirty = true;
            });
            return true;
        }
        bool done = editField(c, e);
        if (c.text != before) { if (Control* s = panel->at(id + int(kSwatch))) if (auto v = color(c.text)) s->color = std::int32_t(*v); tellPanel(id); }
        return done || e.type == T::text;
    }
    if (space) { press(c); return true; }
    if (e.type == T::key && (c.role == R::list || c.role == R::choice) && (e.key == Key::up || e.key == Key::down)) {
        std::int32_t to = std::clamp(c.selected + (e.key == Key::up ? -1 : 1), 0, std::max(0, std::int32_t(c.options.size()) - 1));
        if (to != c.selected && !c.options.empty()) {
            c.selected = to;
            if (c.role == R::list) c.scroll = std::clamp(c.scroll, std::max(0.0, (to + 1) * kRowHeight + 4 - c.rect.height), to * kRowHeight);
            tellPanel(c.id);
        }
        return true;
    }
    if (e.type == T::text && !(e.modifiers & command) && !e.text.empty() && (c.role == R::list || c.role == R::choice)) {              // by first letter
        std::string want = lower(toUtf8(e.text));
        std::int32_t n = std::int32_t(c.options.size());
        for (std::int32_t k = 1; k <= n; ++k) { std::int32_t i = (std::max(0, c.selected) + k) % n; if (lower(c.options[std::size_t(i)]).rfind(want, 0) == 0) { c.selected = i; if (c.role == R::list) c.scroll = std::clamp(c.scroll, std::max(0.0, (i + 1) * kRowHeight + 4 - c.rect.height), i * kRowHeight); tellPanel(c.id); break; } }
        return true;
    }
    return e.type == T::text && !(e.modifiers & command);
}

}  // namespace wr::ui
