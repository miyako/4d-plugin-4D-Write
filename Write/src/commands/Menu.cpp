// The commands of menus and toolbars, with the numbers of the original (7.6). New ones start at 9001.
#include "Internal.h"
#include "typography/Typography.h"
#include <algorithm>
#include <cmath>

namespace wr {
using namespace detail;

const std::vector<std::int32_t>& allCommands() {
    static const std::vector<std::int32_t> v{
        1, 2, 3, 4, 5, 6, 7, 10, 11, 20, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 200, 208, 209, 210, 211, 212, 220, 221, 222, 223, 224, 302,
        303, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 330, 331, 332, 333, 334, 400, 401, 402, 404, 405, 406, 407, 408, 409, 410, 411, 412,
        413, 414, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 521, 522, 523, 524, 525, 530, 600, 602, 603, 604, 605, 606, 607, 608, 609, 610, 611, 612,
        613, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 632, 633, 634, 635, 636, 637, 638, 639, 640, 641, 642, 643, 644, 646, 647, 648,
        649, 650, 651, 652, 653, 654, 655, 656, 657, 658, 662, 663, 664, 665, 672, 673, 674, 675, 676, 677, 678, 679, 680, 681, 682, 683, 684, 686, 687, 688,
        689, 690, 691, 692, 693, 694, 695, 696, 697, 700, 701, 702, 711, 712, 713, 714, 721, 722, 723, 724, 750, 751, 752, 753, 754, 755, 756, 800, 801, 802,
        803, 804, 805, 806, 807, 1000, 1001, 1002, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012, 1015, 1016, 1021, 1022, 1023, 1024, 1025, 1026, 1027,
        1028, 1031, 1032, 1033, 1034, 1035, 9001, 9002, 9003, 9004, 9005, 9006, 9007, 9008, 9009, 9010, 9011, 9012};
    return v;
}
namespace {
struct Set { std::int32_t command; int property; double value; };                       // sets a text property
const Set kSets[] = {{711, prop::align, 0}, {712, prop::align, 1}, {713, prop::align, 2}, {714, prop::align, 3}, {721, prop::lineSpacing, 1}, {722, prop::lineSpacing, 1.5}, {723, prop::lineSpacing, 2},
    {522, prop::underline, 0}, {523, prop::underline, 1}, {524, prop::underline, 2}, {525, prop::underline, 3}, {530, prop::underline, 4},
    {1012, prop::bullet, 108}, {1021, prop::bullet, 0}, {1022, prop::bullet, 110}, {1023, prop::bullet, 111}, {1024, prop::bullet, 108}, {1025, prop::bullet, 109}, {1026, prop::bullet, 117}, {1027, prop::bullet, 118}};
const Set kToggles[] = {{502, prop::bold, 1}, {503, prop::italic, 1}, {504, prop::shadow, 1}, {505, prop::strike, 1}, {506, prop::script, 1}, {507, prop::script, 2}, {508, prop::caps, 1}, {509, prop::caps, 2}, {521, prop::underline, 1},
    {1005, prop::borderLeft, 1}, {1006, prop::borderInTop, 1}, {1007, prop::borderRight, 1}, {1008, prop::borderInBottom, 1}, {1015, prop::borderTop, 1}, {1016, prop::borderBottom, 1}};
const Set kViews[] = {{310, docProp::menuBar, 0}, {311, docProp::rulers, 0}, {312, docProp::headers, 0}, {313, docProp::footers, 0}, {314, docProp::references, 0}, {315, docProp::pictures, 0}, {316, docProp::invisibles, 0}, {317, docProp::frames, 0}, {318, docProp::hScroll, 0},
    {319, docProp::vScroll, 0}, {320, docProp::statusBar, 0}, {331, docProp::standardBar, 0}, {332, docProp::formatBar, 0}, {333, docProp::styleBar, 0}, {334, docProp::bordersBar, 0}};
constexpr std::int32_t kStrong[] = {0x000000, 0xFF0000, 0xFF9900, 0xFFE600, 0x00CC19, 0x3399FF, 0xCC00FF, 0xFFFFFF, 0xCCCCCC, 0x999999, 0x666666};       // black red orange yellow green blue violet white and three greys
constexpr std::int32_t kSoft[] = {0xFFFFFF, 0xFFB3B3, 0xFFD9A6, 0xFFFFCC, 0xB3FFB3, 0xB3E6FF, 0xFFC0FF, 0xCCCCCC, 0x999999, 0x666666, 0x000000};
std::optional<Set> colorOf(std::int32_t c) {
    if (c >= 602 && c <= 612) return Set{c, prop::color, double(kStrong[c - 602])};
    if (c >= 616 && c <= 626) return Set{c, prop::backColor, double(kSoft[c - 616])};
    if (c == 628) return Set{c, prop::backColor, -1};
    if (c == 632) return Set{c, prop::strikeColor, -1};
    if (c >= 633 && c <= 643) return Set{c, prop::strikeColor, double(kStrong[c - 633])};
    if (c == 646) return Set{c, prop::underlineColor, -1};
    if (c >= 647 && c <= 657) return Set{c, prop::underlineColor, double(kStrong[c - 647])};
    if (c >= 662 && c <= 664) return Set{c, prop::shadowColor, double(kStrong[c - 662 + 8])};
    if (c >= 672 && c <= 682) return Set{c, prop::borderBack, double(kSoft[c - 672])};
    if (c == 684) return Set{c, prop::borderBack, -1};
    if (c >= 686 && c <= 696) return Set{c, prop::borderColor, double(kStrong[c - 686])};
    return std::nullopt;
}
template <std::size_t N> const Set* in(const Set (&t)[N], std::int32_t c) { for (const Set& s : t) if (s.command == c) return &s; return nullptr; }
constexpr std::int32_t kPanels[] = {10, 105, 106, 107, 109, 208, 210, 401, 402, 407, 408, 409, 413, 414, 613, 627, 644, 658, 665, 683, 697, 724, 751, 752, 753, 754, 755, 756, 801, 802, 805, 806, 807, 1028, 9002, 9003, 9004, 9005, 9006, 9012};
constexpr std::int32_t kMenus[] = {100, 200, 220, 330, 400, 500, 600, 700, 750, 800, 1000, 1001, 1002};             // do nothing by themselves
template <std::size_t N> bool has(const std::int32_t (&t)[N], std::int32_t c) { return std::find(std::begin(t), std::end(t), c) != std::end(t); }
bool allBorders(Area& a, bool inside) {
    for (int p : inside ? std::vector<int>{prop::borderInTop, prop::borderInBottom} : std::vector<int>{prop::borderLeft, prop::borderRight, prop::borderTop, prop::borderBottom}) { Property v = textProperty(a, p); if (!v.same || v.value != 1) return false; }
    return true;
}
bool hasReferences(Area& a) { bool any = false; eachObject(a.document, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { any = any || o->reference() || o->kind == Object::Kind::dateTime || o->kind == Object::Kind::toc; }); return any; }
void changeCase(Area& a, Case kind) {
    a.change("undo.case", [&] {
        Range r = a.range();
        Selection keep = a.selection;
        for (const Entry& e : Flat(a.document, a.selection.story).entries()) {
            std::int32_t from = std::max(0, r.first - e.start), to = std::min(e.paragraph->length(), r.last - e.start);
            if (from >= to) continue;
            Paragraph p = *e.paragraph;
            p.text.replace(std::size_t(from), std::size_t(to - from), withCase(std::u16string_view(p.text).substr(std::size_t(from), std::size_t(to - from)), kind));
            updateParagraph(a.document, a.selection.story, e.path, std::make_shared<const Paragraph>(std::move(p)));
        }
        ++a.version;
        a.selection = keep;
    });
}
// What copy and paste ruler carry (KEEP-7).
constexpr int kRuler[] = {prop::align, prop::lineSpacing, prop::spacingRule, prop::bullet, prop::left, prop::indent, prop::right, prop::borderBack, prop::borderColor, prop::borderStyle, prop::borderLeft, prop::borderRight, prop::borderInTop, prop::borderInBottom,
    prop::borderSpace, prop::borderTop, prop::borderBottom, prop::spaceBefore, prop::spaceAfter, prop::tabs};
Props onlyRuler(const Props& p) { Props q; for (int id : kRuler) if (auto* i = p.find(id)) { if (id == prop::tabs) q.setTabs(i->tabs); else q.set(id, i->n); } return q; }
}  // namespace

bool opensPanel(std::int32_t c) { return has(kPanels, c); }
void requestPanel(Area& a, std::int32_t c) { a.panel = c; }
std::int32_t takePanel(Area& a) { return std::exchange(a.panel, 0); }
std::string commandName(const std::string& language, std::int32_t c) { return tr(language, ("cmd." + std::to_string(c)).c_str()); }
std::string interfaceLanguage(Host& host, const Area& a) {
    std::int32_t l = a.options.get(areaProp::language);
    return l >= 1 && std::size_t(l) <= languages().size() ? languages()[std::size_t(l - 1)] : host.language();
}

CommandState commandState(Host& host, Area& a, std::int32_t c) {
    CommandState s;
    const auto& all = allCommands();
    s.known = std::binary_search(all.begin(), all.end(), c);
    if (!s.known) return s;
    s.enabled = true;
    auto needs = [&](bool ok) { s.enabled = s.enabled && ok; };
    auto property = [&](int p, double v) {
        Property x = textProperty(a, p);
        if (x.same) s.applied = x.value == v;
        else {                                    // partly: some of the selection has it
            s.applied = 2;
        }
    };
    bool changes = (c >= 1 && c <= 6 && c != 4) || (c >= 210 && c <= 224) || (c >= 400 && c <= 697) || (c >= 701 && c <= 756 && c != 750) || c == 803 || c == 804 || c == 806 || c >= 1000;
    if (c == 9008 || c == 9011 || c == 9012 || c == 105 || c == 106) changes = c == 106;
    if (changes) needs(!a.locked());
    bool selected = !a.selection.empty() || a.selectedPicture();
    if (const Set* t = in(kViews, c)) { s.applied = a.view[std::size_t(t->property)]; if (c == 312 || c == 313) needs(a.view[docProp::viewMode] == 0); }
    else if (const Set* t2 = in(kSets, c)) property(t2->property, t2->value);
    else if (const Set* t3 = in(kToggles, c)) { if (c == 521) { Property x = textProperty(a, prop::underline); s.applied = !x.same ? 2 : x.value != 0; } else property(t3->property, t3->value); }
    else if (auto k = colorOf(c)) property(k->property, k->value);
    else switch (c) {
        case 1:
            needs(a.canUndo());
            if (a.canUndo()) s.value = tr(interfaceLanguage(host, a), a.undoLabel().c_str());
            break;
        case 2: needs(a.canRedo()); if (a.canRedo()) s.value = tr(interfaceLanguage(host, a), a.redoLabel().c_str()); break;
        case 3: case 4: case 6: needs(selected); break;
        case 20: needs(!a.offscreen); break;
        case 209: case 211: case 212: needs(!a.search.text.empty()); break;
        case 221: case 222: case 223: case 224: needs(!a.selection.empty()); break;
        case 302: s.applied = a.view[docProp::viewMode] == 1; break;
        case 303: s.applied = a.view[docProp::viewMode] == 0; break;
        case 9008: s.applied = a.view[docProp::viewMode] == 2; break;
        case 406: case 410: needs(a.selection.story.frame == frameText && a.selection.story.note.empty()); break;
        case 501: { bool plain = true; for (int p : {int(prop::bold), int(prop::italic), int(prop::shadow), int(prop::strike), int(prop::underline), int(prop::script), int(prop::caps)}) { Property x = textProperty(a, p); plain = plain && x.same && x.value == 0; } s.applied = plain; break; }
        case 702: needs(a.ruler.has_value()); break;
        case 803: case 804: case 9010: needs(hasReferences(a)); break;
        case 1000: { Property x = textProperty(a, prop::style); if (x.same && x.value > 0) s.value = a.document.styles[std::size_t(x.value) - 1].name; break; }
        case 1001: { Property x = textProperty(a, prop::size); if (x.same) { s.value = std::to_string(x.value); s.value.erase(s.value.find_last_not_of('0') + 1); if (s.value.back() == '.') s.value.pop_back(); } break; }
        case 1002: { bool same; std::string f = fontOf(a, same); if (same) s.value = f; break; }
        case 1009: s.applied = allBorders(a, false); break;
        case 1010: s.applied = allBorders(a, true); break;
        case 9001: s.applied = a.document.sections[0]->writing != Writing::horizontal; break;
        case 9003: case 9005:
            needs(a.selection.story.frame == frameText && a.selection.story.note.empty());
            if (c == 9003) needs(!cellAt(a.document, a.selection.story, a.selection.caret));
            break;
        case 9004: case 9009: needs(!a.selection.empty()); break;
        case 109: needs(host.tableCount() > 0); break;
        case 407: needs(!a.noFields); break;
        default: break;
    }
    return s;
}

Err userCommand(Host& host, const AreaPtr& area, std::int32_t c, std::int32_t* panel) {
    std::string method;
    {
        std::lock_guard g(area->mutex);
        CommandState s = commandState(host, *area, c);
        if (!s.known) return Err::command;
        if (!s.enabled || area->lockedCommands.count(c)) return Err::ok;
        method = area->options.onCommand;
    }
    if (method.empty()) method = Registry::shared().defaults().onCommand;
    if (!method.empty() && host.callMethod(method, {Arg{area->id}, Arg{c}})) return Err::ok;             // the method replaces the command
    return runCommand(host, area, c, panel);
}

Err runCommand(Host& host, const AreaPtr& area, std::int32_t c, std::int32_t* panel) {
    CommandState state;
    bool offscreen;
    {
        std::lock_guard g(area->mutex);
        state = commandState(host, *area, c);
        offscreen = area->offscreen;
    }
    if (!state.known) return Err::command;
    if (has(kMenus, c)) return Err::ok;
    if (opensPanel(c)) {
        if (offscreen) return Err::needsForm;
        if (!state.enabled) return Err::unavailable;
        if (panel) *panel = c;
        return Err::ok;
    }
    if (!state.enabled) return Err::unavailable;
    auto text = [&](const char* label, std::u16string s) { std::lock_guard g(area->mutex); area->change(label, [&] { area->insertText(s); }); return Err::ok; };
    auto choose = [&](Format f) {
        std::string name;
        bool own = false;                         // the template that new areas of this name start with
        {
            std::lock_guard g(area->mutex);
            own = f == Format::nativeTemplate && !area->name.empty();
            name = own ? area->name + "_" : !area->path.empty() ? area->path : area->name;
            own = own && area->options.get(areaProp::saveTemplates) && name.find_first_of("/\\:") == std::string::npos;
        }
        if (own) {                                // it has one place: there is nothing to choose (area property 10)
            const std::string l = host.language();
            if (host.readTemplate(name + extensionOf(f), true) && !host.confirm(std::string(tr(l, "template.replace")) + "\n" + name + extensionOf(f), tr(l, "template.replaceIt"), tr(l, "cancel"))) return Err::cancelled;
            return saveFile(host, area, name, f);
        }
        auto slash = name.find_last_of("/\\:");
        if (slash != std::string::npos) name = name.substr(slash + 1);
        if (formatOfExtension(name) != Format::unknown) name.resize(name.find_last_of('.'));
        auto p = host.chooseFile(true, name + extensionOf(f), f);
        if (!p) return p.error;
        std::string path = p.value;
        return saveFile(host, area, path, f);
    };
    switch (c) {                                  // these call 4D
        case 3: case 4: return copySelection(host, area, c == 3);
        case 5: return paste(host, area);
        case 11: host.openUrl("https://miyako.github.io/4d-plugin-4D-Write/"); return Err::ok;
        case 20: return host.fullWindow(area);
        case 101: if (!saveChanges(host, area)) return Err::cancelled; { std::lock_guard g(area->mutex); area->reset(); area->options.set(areaProp::modified, 0); } return Err::ok;
        case 102: {
            if (offscreen) return Err::needsForm;
            if (!saveChanges(host, area)) return Err::cancelled;
            Format f = Format::unknown;
            auto p = host.chooseFile(false, "", f);
            return p ? openFile(host, area, p.value, Format::unknown, Origin::user) : p.error;
        }
        case 103: {
            std::string path;
            Format f;
            { std::lock_guard g(area->mutex); path = area->path; f = area->format; }
            if (path.empty()) return offscreen ? Err::path : choose(Format::docx);
            return saveFile(host, area, path, f);
        }
        case 104: return offscreen ? Err::needsForm : choose(Format::docx);
        case 110: return offscreen ? Err::needsForm : choose(Format::nativeTemplate);
        case 9011: return offscreen ? Err::needsForm : choose(Format::pdf);
        case 108: { bool refs; { std::lock_guard g(area->mutex); refs = area->view[docProp::references] == 1; } return printArea(host, area, refs, 0, !offscreen); }
        case 411: case 412: {
            Object o;
            o.kind = Object::Kind::dateTime;
            (c == 411 ? o.timeFormat : o.dateFormat) = 1;
            auto v = host.compute(o);
            return v ? text("undo.insert", toUtf16(v.value.text)) : v.error;
        }
        case 803: return computeReferences(host, area);
        case 9010: return freezeReferences(area, true);
        case 804: {
            bool some = false;
            {
                std::lock_guard g(area->mutex);
                Range r = area->range();
                for (const Entry& e : area->flat().entries()) for (std::int32_t i = std::max(0, r.first - e.start); i < e.paragraph->length() && e.start + i < r.last; ++i) if (e.paragraph->text[std::size_t(i)] == kObject) if (auto o = e.paragraph->objectAt(i); o && (o->reference() || o->kind == Object::Kind::dateTime)) some = true;
            }
            return freezeReferences(area, !some);
        }
        default: break;
    }
    std::lock_guard g(area->mutex);
    Area& a = *area;
    if (const Set* t = in(kViews, c)) return setDocumentProperty(a, t->property, a.view[std::size_t(t->property)] ? 0 : 1);
    if (const Set* t = in(kSets, c)) return setTextProperty(a, t->property, t->value);
    if (const Set* t = in(kToggles, c)) return setTextProperty(a, t->property, state.applied == 1 ? 0 : t->value);
    if (auto k = colorOf(c)) return setTextProperty(a, k->property, k->value);
    auto several = [&](const char* label, std::initializer_list<int> list, double v) { a.beginGroup(); for (int p : list) setTextProperty(a, p, v); a.endGroup(label); return Err::ok; };
    switch (c) {
        case 1: a.undo(); return Err::ok;
        case 2: a.redo(); return Err::ok;
        case 6: a.change("undo.delete", [&] { if (std::int32_t n = a.selectedPicture()) { a.document.pictures.erase(a.document.pictures.begin() + (n - 1)); a.selection.picture.clear(); } else a.removeSelection(); }); return Err::ok;
        case 7: a.select(0, a.length()); return Err::ok;
        case 209: if (!findNext(a, a.search)) host.beep(); else ++a.scrolls; return Err::ok;
        case 211: {
            // Replaces the match that is selected, then goes to the next one.
            const Range now = a.range();
            if (auto h = now.empty() ? std::nullopt : Finder(a.search).find(a.flat().text({0, a.length()}, true), now.first); h && h->range.first == now.first && h->range.last == now.last) a.change("undo.replace", [&] { a.insertText(h->with); });
            if (!findNext(a, a.search)) host.beep(); else ++a.scrolls;
            return Err::ok;
        }
        case 212: replaceText(a, a.search, true); return Err::ok;
        case 221: changeCase(a, Case::lower); return Err::ok;
        case 222: changeCase(a, Case::upper); return Err::ok;
        case 223: changeCase(a, Case::title); return Err::ok;
        case 224: changeCase(a, Case::toggle); return Err::ok;
        case 302: return setDocumentProperty(a, docProp::viewMode, 1);
        case 303: return setDocumentProperty(a, docProp::viewMode, 0);
        case 9008: return setDocumentProperty(a, docProp::viewMode, a.view[docProp::viewMode] == 2 ? 0 : 2);
        case 309: ++a.scrolls; return Err::ok;
        case 404: a.change("undo.insert", [&] { a.insertText(std::u16string(1, kSoftHyphen)); }); return Err::ok;
        case 405: a.change("undo.insert", [&] { a.insertText(u"\u00A0"); }); return Err::ok;
        case 406: a.change("undo.insert", [&] { a.insertText(std::u16string(1, kPageBreak)); }); return Err::ok;
        case 410: a.change("undo.insert", [&] { a.insertText(std::u16string(1, kColumnBreak)); }); return Err::ok;
        case 501: return several("undo.format", {prop::bold, prop::italic, prop::shadow, prop::strike, prop::underline, prop::script, prop::caps}, 0);
        case 701: { const Flat& f = a.flat(); a.ruler = onlyRuler(*f.entries()[f.indexAt(a.range().first)].paragraph->props); return Err::ok; }
        case 702: a.change("undo.format", [&] { a.setParagraphs([&](Props& p) { for (int id : kRuler) p.unset(id); p.merge(*a.ruler); }); }); return Err::ok;
        case 1009: return several("undo.format", {prop::borderLeft, prop::borderRight, prop::borderTop, prop::borderBottom}, state.applied == 1 ? 0 : 1);
        case 1010: return several("undo.format", {prop::borderInTop, prop::borderInBottom}, state.applied == 1 ? 0 : 1);
        case 1011: return several("undo.format", {prop::borderLeft, prop::borderRight, prop::borderTop, prop::borderBottom, prop::borderInTop, prop::borderInBottom}, 0);
        case 1031: case 1032: case 1033: case 1034: case 1035: a.tabKind = c - 1030; return Err::ok;       // the kind that a click in the ruler makes
        case 9001: { bool vertical = a.document.sections[0]->writing != Writing::horizontal; a.change("undo.document", [&] { for (std::size_t i = 0; i < a.document.sections.size(); ++i) mutableSection(a.document, std::int32_t(i)).writing = vertical ? Writing::horizontal : Writing::verticalRl; }); return Err::ok; }
        case 9007: { Object o; o.kind = Object::Kind::toc; o.id = newId('o'); a.change("undo.insert", [&] { a.insert(std::move(o)); }); return Err::ok; }
        case 9009: a.change("undo.table", [&] { if (tabbedToTable(a.document, a.selection.story, a.range(), textWidth(a.section()))) a.afterEdit(a.range().first); }); return Err::ok;
        default: return Err::unavailable;
    }
}

}  // namespace wr
