// The word processing area in forms, windows and printed forms.
// The event handling and its workarounds come from 4D Chart, 4D Draw and 4D View, Copyright (c) 2026 Keisuke Miyako (MIT);
// see THIRD-PARTY-NOTICES.
#include "SdkHost.h"
#include "core/Strings.h"
#include "core/Text.h"
#include "layout/FormPrint.h"
#include "render/Render.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>

namespace wr::plugin {

namespace {

using Clock = std::chrono::steady_clock;
constexpr PA_long32 kCurrentFormWindow = 827, kSetWindowTitle = 213, kGetMouse = 468;
const std::string kWindowObject = "wr_window";    // an area object with this name is an external window's

struct View final : TextInputClient {
    std::int32_t ref = 0;                         // the reference 4D keeps for this area
    AreaPtr area;
    std::unique_ptr<ui::Editor> editor;
    std::unique_ptr<TextInput> input;
    Rect rect;                                    // in the window
    std::int32_t table = 0, field = 0;            // the field that keeps the document
    bool picture = false, legacy = false;         // the field is a picture; it holds an original 4D Write document (REC-4)
    std::int32_t window = 0, process = 0;
    bool external = false, fullWindow = false, printing = false, reading = false, buttonDown = false, right = false, focused = false;
    bool selected = false;                        // 4D sees the area as the one with the focus, whatever the input view knows
    int clicks = 0;
    Clock::time_point clicked{};
    Point at, clickedAt;
    std::uint32_t modifiers = 0;
    char16_t high = 0;                            // first half of a surrogate pair
    Bytes pixels;
    std::string title;                            // that the window has
    std::optional<Clock::time_point> asked;       // for a frame, which has not come yet
    std::weak_ptr<View> over;                     // the other area that dragged text is above
    FormPages printed;                            // the whole document at the width of the object
    decltype(Area::version) printedVersion{};     // of the document that was laid out

    ~View() override { if (input) input->end(); }
    void send(ui::Input e) { editor->handle(e); }
    void insertText(std::u16string_view s) override { ui::Input e{ui::Input::Type::text}; e.text = s; send(std::move(e)); }
    void setMarkedText(std::u16string_view s, std::int32_t caret, Range clause) override { ui::Input e{ui::Input::Type::marked}; e.text = s; e.caretInMarked = caret; e.clause = clause; send(std::move(e)); }
    void unmarkText() override { setMarkedText({}, 0, {}); }
    void key(ui::Key k, std::uint32_t m) override { ui::Input e{ui::Input::Type::key}; e.key = k; e.modifiers = m; send(std::move(e)); }
    std::optional<Rect> caret() override { return editor->caret(); }
    std::optional<Rect> composed(std::int32_t at) override { return editor->composed(at); }
    bool vertical() override { return editor->vertical(); }
    void focusLost() override { focused = false; send(ui::Input{ui::Input::Type::focusOut}); }
    ui::Accessible accessible() override { return editor->accessible(); }
    void press(int id) override { editor->press(id); }                            // the next idle event runs what it asked for
    std::pair<std::u16string, Range> document() override { std::lock_guard g(area->mutex); const Flat& f = area->flat(); return {f.text({0, f.length()}), area->range()}; }
    void select(Range r) override { std::lock_guard g(area->mutex); std::int32_t n = area->flat().length(); area->select(std::clamp(r.first, 0, n), std::clamp(r.last, 0, n)); ++area->scrolls; }
    std::optional<Rect> rectOf(std::int32_t position) override { return editor->rectOf(position); }
    std::optional<std::int32_t> positionAt(Point p) override { return editor->positionAt(p); }
};
using ViewPtr = std::shared_ptr<View>;            // events nest: a view may be closed by a method it calls

std::mutex gViews;
std::map<std::int32_t, ViewPtr> views;
struct FullWindow { AreaPtr opening; PA_Dial4D dialog = nullptr; AreaId area = 0; std::int32_t process = 0; } gFull;

PA_Event* rawEvent(PA_PluginParameters p) { return reinterpret_cast<PA_Event**>(p->fParameters)[0]; }
std::uint32_t modifiersOf(const PA_Event* e) {
    short f = e ? e->fModifiers : 0;
    return (f & 0x0100 ? ui::command : 0u) | (f & 0x0200 ? ui::shift : 0u) | (f & 0x0800 ? ui::option : 0u) | (f & 0x1000 ? ui::control : 0u);
}
std::int32_t flags(std::uint32_t m) { return (m & ui::shift ? withShift : 0) | (m & ui::option ? withAlt : 0) | (m & ui::command ? withCommand : 0) | (m & ui::control ? withControl : 0); }
ViewPtr viewFor(PA_PluginParameters p) {
    std::lock_guard g(gViews);
    auto i = views.find(std::int32_t(reinterpret_cast<std::intptr_t>(PA_GetAreaReference(p))));
    return i == views.end() ? nullptr : i->second;
}
bool open(const View& v) { std::lock_guard g(gViews); return views.count(v.ref) != 0; }
Rect rectOf(PA_PluginParameters p) {
    PA_Rect r = PA_GetAreaRect(p);
    return {double(r.fLeft), double(r.fTop), std::max(1.0, double(r.fRight - r.fLeft)), std::max(1.0, double(r.fBottom - r.fTop))};
}
double portHeight(PA_PluginParameters p) { PA_Rect r = PA_GetAreaPortBounds(p); return r.fBottom - r.fTop; }

// ---- records and templates ----------------------------------------------------------------------------------------------

// The field that holds the document of an area named Letter: Letter_, a BLOB or a picture, in the form's table (REC-1).
std::int32_t fieldNamed(std::int32_t table, const std::string& area, bool& picture) {
    if (table < 1 || area.empty()) return 0;
    for (std::int32_t f = 1, n = PA_CountFields(short(table)); f <= n; ++f) {
        auto i = host().fieldInfo(table, f);
        if (!i || !sameName(i.value.field, area + "_")) continue;
        picture = i.value.type == FieldInfo::Type::picture;
        return picture || i.value.type == FieldInfo::Type::blob ? f : 0;
    }
    return 0;
}
bool load(View& v, const Bytes& b) {
    std::string text;
    Err e = openBytes(host(), v.area, b, Format::unknown, Origin::record, &text);
    if (e == Err::legacy) {                       // never written over (REC-4)
        v.legacy = true;
        std::lock_guard g(v.area->mutex);
        v.area->reset();
        v.area->readOnly = true;
    }
    if (e != Err::ok) reportError(host(), v.area, e, text);
    return e == Err::ok;
}
void startDocument(View& v) {                                                    // the template Letter_.4wwt beside the structure (SAV-1)
    std::string name;
    bool server;
    { std::lock_guard g(v.area->mutex); name = v.area->name; server = v.area->options.get(areaProp::loadTemplates) != 0; }
    if (!name.empty() && name.find_first_of("/\\:") == std::string::npos)
        if (auto b = host().readTemplate(name + "_" + extensionOf(Format::nativeTemplate), server); b && load(v, b.value)) return;
    std::lock_guard g(v.area->mutex);
    v.area->reset();
    v.area->options.set(areaProp::modified, 0);
}
Bytes fieldBytes(View& v) {
    short t = short(v.table), f = short(v.field);
    if (v.picture) return documentInPng(pictureBytes(PA_GetPictureField(t, f)));
    Bytes b(std::size_t(std::max<PA_long32>(0, PA_GetBlobField(t, f, nullptr))));
    if (!b.empty()) PA_GetBlobField(t, f, b.data());
    return b;
}
void loadRecord(View& v) {
    v.printed = {};
    if (!v.field) { computeReferences(host(), v.area); return; }
    if (v.legacy) { std::lock_guard g(v.area->mutex); v.area->readOnly = v.reading; }
    v.legacy = false;
    Bytes b = fieldBytes(v);
    if (!b.empty() && (load(v, b) || v.legacy)) return;
    if (!b.empty()) v.legacy = true;                                              // something else is in there: it stays (OLD-2)
    startDocument(v);                             // a new record
}
Err writeField(View& v) {
    if (v.legacy) return Err::legacy;
    Bytes b;
    {
        std::lock_guard g(v.area->mutex);
        Area& a = *v.area;
        b = areaBytes(a, a.options.get(areaProp::savePreview) != 0);
    }
    short t = short(v.table), f = short(v.field);
    if (v.picture) {
        const CommandInfo* c = findCommand("WR Area to picture");
        std::vector<Arg> args{Arg{v.area->id}};
        CallResult r = call(host(), c->selector, args);
        auto* q = std::get_if<Picture>(&r.result.v);
        if (r.error != Err::ok || !q) return r.error == Err::ok ? Err::picture : r.error;
        PA_SetPictureField(t, f, makePicture4D(q->bytes));
    } else PA_SetBlobField(t, f, b.data(), PA_long32(b.size()));
    if (PA_GetLastError() != eER_NoErr) return Err::field;
    std::lock_guard g(v.area->mutex);
    v.area->options.set(areaProp::modified, 0);                                   // REC-8
    return Err::ok;
}
void saveRecord(View& v) {
    if (v.field) {
        if (v.legacy) return;
        bool modified;
        { std::lock_guard g(v.area->mutex); modified = v.area->options.get(areaProp::modified) != 0; }
        if (!modified && (v.picture || PA_GetBlobField(short(v.table), short(v.field), nullptr) > 0)) return;
        if (Err e = writeField(v); e != Err::ok) reportError(host(), v.area, e);
        return;
    }
    if (!v.external && !v.area->name.empty()) { saveChanges(host(), v.area); std::lock_guard g(v.area->mutex); v.area->options.set(areaProp::modified, 0); }          // REC-5; asked once
}

// ---- life ------------------------------------------------------------------------------------------------------------------

void openArea(PA_PluginParameters p, bool window) {
    auto v = std::make_shared<View>();
    AreaPtr shown = std::exchange(gFull.opening, nullptr);
    v->fullWindow = shown != nullptr;
    std::string name, object;
    if (!shown) {
        if (PA_Unistring* n = PA_GetAreaObjectName(p); n && PA_GetUnistringLength(n) > 0) object = utf8(*n);
        if (PA_Unistring* n = PA_GetAreaName(p); n && PA_GetUnistringLength(n) > 0) name = utf8(*n);
        if (object == kWindowObject) window = true;
    }
    v->external = window && !shown;
    v->area = shown ? shown : Registry::shared().create(false);
    if (!v->area) return;
    v->ref = shown ? -1000 - v->area->id : v->area->id;
    v->process = PA_GetCurrentProcessNumber();
    v->editor = std::make_unique<ui::Editor>(v->area);
    v->editor->setLanguage(host().language());
    v->input = TextInput::create();
    v->rect = rectOf(p);
    // Read the properties from the event: PA_GetPluginProperties also marks it handled, and the area
    // then never sees the mouse.
    if (auto* q = reinterpret_cast<PA_PluginProperties*>(rawEvent(p)->fMessage); q && !window) {
        v->printing = q->fPrintingMode != 0;
        v->reading = q->fPageMode == 2;
        v->table = q->fTable;
    }
    PA_SetAreaReference(p, reinterpret_cast<void*>(std::intptr_t(v->ref)));       // 4D puts it in the area's variable
    { std::lock_guard g(gViews); views[v->ref] = v; }
    if (shown) return;
    {
        std::lock_guard g(v->area->mutex);
        v->area->name = name.empty() ? object : name;
        if (v->reading) v->area->readOnly = true;
        v->area->options.set(areaProp::modified, 0);
    }
    v->field = fieldNamed(v->table, v->area->name, v->picture);
    if (v->field && PA_RecordNumber(short(v->table)) != -1) loadRecord(*v);
    else if (!window) startDocument(*v);
    if (tracing()) std::fprintf(stderr, "WR area %d '%s' table %d field %d printing %d window %d\n", v->ref, v->area->name.c_str(), v->table, v->field, v->printing, window);
}
void closeArea(PA_PluginParameters p, const ViewPtr& v) {
    v->input->end();
    if (!v->fullWindow && !v->printing) fire(host(), v->area, event::close, 0, 0, eventInfo("close"));
    { std::lock_guard g(gViews); views.erase(v->ref); }
    if (!v->fullWindow) Registry::shared().remove(v->area->id);
    PA_SetAreaReference(p, nullptr);
}

// ---- drawing ------------------------------------------------------------------------------------------------------------------

void* contextOf(PA_PluginParameters p) {
    if (void* c = reinterpret_cast<void*>(rawEvent(p)->fMessage)) return c;
    PA_PluginProperties q{};
    PA_GetPluginProperties(p, &q);
#if defined(_WIN32)
    return q.fWinHDC;
#else
    return q.fMacPort;
#endif
}
void update(PA_PluginParameters p, View& v) {
    void* c = contextOf(p);
    if (!c) return;
    v.asked.reset();
    v.rect = rectOf(p);
    DrawTarget t{c, v.rect, portHeight(p)};
    double scale = backingScale(t);
    int w = int(std::ceil(v.rect.width * scale)), h = int(std::ceil(v.rect.height * scale));
    v.pixels.resize(std::size_t(w) * std::size_t(h) * 4);
    v.editor->setViewport(v.rect.width, v.rect.height, scale);
    v.editor->setTheme(darkMode(), highContrast());
    v.editor->render(v.pixels.data(), w, h, std::size_t(w) * 4);
    present(t, v.pixels.data(), w, h, std::size_t(w) * 4);
}
// 4D prints a form with a new instance of its areas. The area grows to its whole document (PRN-6), without the pages of that document.
void preparePrint(View& v, double width, double height) {
    Document d;
    {
        std::lock_guard g(v.area->mutex);
        if (v.printed.layout && v.printedVersion == v.area->version) return;           // the form method can still change it
        v.printedVersion = v.area->version;
        d = v.area->document;
    }
    computeDocument(host(), v.area, d, [&] { std::lock_guard g(v.area->mutex); return mayRun(*v.area); }());
    v.printed = formPages(d, width, height);
}
void paintPrinted(const DrawTarget& t, View& v) {
    preparePrint(v, t.area.width, t.area.height);
    const Layout& l = *v.printed.layout;
    for (const FormPages::Part& x : v.printed.parts) {
        const double seen = std::min(x.height, t.area.height - x.top);                 // what does not fit is cut
        if (seen <= 0) break;
        DrawTarget part = t;
        part.area = {t.area.x, t.area.y + x.top, l.page(x.page).width, seen};
        PdfOptions o;
        o.first = o.last = x.page;
        o.height = seen;
        if (t.printing) if (auto pdf = writePdf({v.printed.layout}, o); pdf && presentPdf(part, pdf.value)) continue;
        const double k = t.printing ? 300.0 / 72 : backingScale(t), band = 2000;       // in bands: a long area is a large picture
        for (double from = 0; from < seen; from += band) {
            PageLook look;
            look.from = from;
            look.height = std::min(band, seen - from);
            int w = 0, h = 0;
            auto image = pageImage(l, x.page, k, look, &w, &h);
            if (!image) return;
            DrawTarget piece = part;
            piece.area.y = part.area.y + from;
            piece.area.height = look.height;
            present(piece, image.value.data(), w, h, std::size_t(w) * 4);
        }
    }
}
bool printEvent(PA_PluginParameters p, const ViewPtr& v, PA_AreaEvent e) {
    switch (e) {
        case eAE_Deinit: return false;
        case eAE_LoadRecord: loadRecord(*v); return true;
        case eAE_TestPrintSize: return true;                                     // from PRINT RECORD, before the form method; 4D 21.3 ignores an answer
        case eAE_GetPrintSize: {
            Rect r = rectOf(p);
            double h = r.height;
            bool fixed;
            { std::lock_guard g(v->area->mutex); fixed = v->area->options.get(areaProp::fixedPrintSize) != 0; }
            if (!fixed) { preparePrint(*v, r.width, r.height); h = std::max(h, v->printed.height); }
            if (tracing()) std::fprintf(stderr, "WR print size %g x %g -> %g\n", r.width, r.height, h);
            rawEvent(p)->fMessage = PA_long32(std::ceil(h));
            return true;
        }
        case eAE_PrintBand: case eAE_Update:
            if (tracing()) { Rect r = rectOf(p); std::fprintf(stderr, "WR print at %g, %g: %g x %g\n", r.x, r.y, r.width, r.height); }
            if (void* c = reinterpret_cast<void*>(rawEvent(p)->fMessage)) paintPrinted({c, rectOf(p), portHeight(p), true}, *v);
            return true;
        default: PA_DontTakeEvent(p); return true;
    }
}
void designPicture(PA_PluginParameters p) {                                       // the form editor (REC-7)
    void* c = contextOf(p);
    if (!c) return;
    DrawTarget t{c, rectOf(p), portHeight(p)};
    std::string name;
    if (PA_Unistring* n = PA_GetAreaName(p); n && PA_GetUnistringLength(n) > 0) name = utf8(*n);
    PA_PluginProperties q{};
    PA_GetPluginProperties(p, &q);
    bool picture = false;
    std::int32_t f = fieldNamed(q.fTable, name, picture);
    std::string text = "4D Write\n" + name;
    if (f) text += "\n\u2192 [" + host().fieldInfo(q.fTable, f).value.table + "]" + name + "_";
    else if (!name.empty() && q.fTable > 0) text += "\n" + name + "_ \u2014";
    auto a = std::make_shared<Area>(0, true);
    {
        std::lock_guard g(a->mutex);
        a->insertText(toUtf16(text));
        a->selection = {};
        a->view[docProp::menuBar] = a->view[docProp::rulers] = a->view[docProp::statusBar] = 0;
        a->view[docProp::viewMode] = 1;
    }
    ui::Editor e(a);
    double scale = backingScale(t);
    int w = int(std::ceil(t.area.width * scale)), h = int(std::ceil(t.area.height * scale));
    Bytes b(std::size_t(w) * std::size_t(h) * 4);
    e.setLanguage(host().language());
    e.setViewport(t.area.width, t.area.height, scale);
    e.render(b.data(), w, h, std::size_t(w) * 4);
    present(t, b.data(), w, h, std::size_t(w) * 4);
}

// ---- input ---------------------------------------------------------------------------------------------------------------------

ui::Key keyOf(PA_KeyCode c, PA_Unichar ch) {
    using K = ui::Key;
    if (ch == 3) return K::keypadEnter;
    switch (c) {
        case KEY_BACKSPACE: return K::backspace;
        case KEY_DELETE: return K::del;
        case KEY_LEFT: return K::left;
        case KEY_RIGHT: return K::right;
        case KEY_UP: return K::up;
        case KEY_DOWN: return K::down;
        case KEY_HOME: return K::home;
        case KEY_END: return K::end;
        case KEY_PAGEUP: return K::pageUp;
        case KEY_PAGEDOWN: return K::pageDown;
        case KEY_ENTER: return K::keypadEnter;
        case KEY_RETURN: return K::enter;
        case KEY_ESCAPE: return K::escape;
        case KEY_TAB: return K::tab;
        default: break;
    }
    return ch == 8 ? K::backspace : ch == 127 ? K::del : ch == 13 ? K::enter : ch == 27 ? K::escape : ch == 9 ? K::tab : K::none;
}
void keyDown(PA_PluginParameters p, View& v) {
    PA_Unichar ch = 0;
    PA_KeyCode code = KEY_OTHER;
    char alt = 0, command = 0, shift = 0;
    PA_GetKey(p, &ch, &code, &alt, &command, &shift);
    v.modifiers = modifiersOf(rawEvent(p)) | (command ? ui::command : 0u) | (alt ? ui::option : 0u) | (shift ? ui::shift : 0u);
    ui::Input e{ui::Input::Type::key};
    e.modifiers = v.modifiers;
    e.key = keyOf(code, ch);
    if (ui::convention() == ui::Convention::windows) {                           // the other keys of Windows for copy, paste and Find Next
        char16_t as = code == KEY_INSERT && (v.modifiers & ui::command) ? u'c' : code == KEY_INSERT && (v.modifiers & ui::shift) ? u'v' : code == KEY_F3 ? u'g' : u'\0';
        if (as) { e.key = ui::Key::none; e.type = ui::Input::Type::text; e.text = std::u16string(1, as); e.modifiers = ui::command; if (v.editor->handle(e)) return; }
    }
    bool taken = false;
    if (e.key != ui::Key::none) taken = v.editor->handle(e);
    else if (ch >= 0x20) {
        if (ch >= 0xD800 && ch < 0xDC00) { v.high = char16_t(ch); return; }
        e.type = ui::Input::Type::text;
        if (char16_t high = std::exchange(v.high, u'\0'); high && ch >= 0xDC00 && ch < 0xE000) e.text += high;
        e.text += char16_t(ch);
        taken = v.editor->handle(e);
    }
    if (!taken) PA_DontTakeEvent(p);
}
void syncTextInput(View& v) {
    if (v.focused && v.editor->takesText()) v.input->begin(v, v.rect);
    else if (v.focused) v.input->rest(v, v.rect);
    else if (v.input->active()) v.input->end();
}
void nameWindow(View& v) {                        // area property 7 of an external window
    std::string t;
    { std::lock_guard g(v.area->mutex); t = v.area->options.windowTitle; }
    if (t.empty() || t == v.title || !v.window) return;
    v.title = t;
    std::vector<Var> a;
    a.push_back(Var::text(t));
    a.push_back(Var::number(v.window));
    run4D(kSetWindowTitle, a);
}
std::int32_t commandOf(PA_AreaEvent e) {
    switch (e) {
        case eAE_UndoCommand: return 1;
        case eAE_RedoCommand: return 2;
        case eAE_CutCommand: return 3;
        case eAE_CopyCommand: return 4;
        case eAE_PasteCommand: return 5;
        case eAE_ClearCommand: return 6;
        default: return 7;
    }
}
void editCommand(View& v, PA_AreaEvent e) {                                       // through the editor: a field of a panel may have the keyboard
    static const char16_t letters[] = u" zZxcv a";
    std::int32_t c = commandOf(e);
    ui::Input i{ui::Input::Type::text};
    if (c == 6) { i.type = ui::Input::Type::key; i.key = ui::Key::del; }
    else { i.text = std::u16string(1, c == 2 ? u'z' : letters[c]); i.modifiers = ui::command | (c == 2 ? ui::shift : 0u); }
    v.send(std::move(i));
}

// ---- drag and drop ------------------------------------------------------------------------------------------------------------

ViewPtr neighbour(const View& v, Point inWindow) {                               // another area of the same window
    std::lock_guard g(gViews);
    for (auto& [ref, o] : views) if (o.get() != &v && !o->printing && o->process == v.process && o->window == v.window && o->rect.contains(inWindow)) return o;
    return nullptr;
}
bool allows(const View& v, int property) { std::lock_guard g(v.area->mutex); return v.area->options.get(property) != 0 && !v.area->locked(); }
void leaveNeighbour(View& v) { if (auto o = v.over.lock()) o->editor->endDrop(); v.over.reset(); }
void followDrag(View& v) {
    if (!v.editor->dragging()) { leaveNeighbour(v); return; }
    Point w{v.rect.x + v.at.x, v.rect.y + v.at.y};
    ViewPtr o = v.rect.contains(w) ? nullptr : neighbour(v, w);
    if (o && !allows(*o, areaProp::allowDrop)) o = nullptr;
    if (v.over.lock() != o) leaveNeighbour(v);
    v.over = o;
    if (o) o->editor->dropAt({w.x - o->rect.x, w.y - o->rect.y});
}
// Puts what a clipboard holds where the editor of the area shows the drop.
bool drop(View& to, Host& clipboard, std::uint32_t modifiers) {
    auto at = to.editor->dropPosition();
    StoryRef story = to.editor->dropStory();
    to.editor->endDrop();
    if (!at) return false;
    std::int32_t f = flags(modifiers);
    { std::lock_guard g(to.area->mutex); to.area->dropInfo = std::pair{story.frame, *at}; }
    bool stopped = fire(host(), to.area, event::drop, 0, f, eventInfo("drop", "text", *at, f));
    { std::lock_guard g(to.area->mutex); to.area->dropInfo.reset(); if (stopped || to.area->locked()) return false; to.area->selectStory(story); to.area->select(*at, *at); }
    Err e = paste(clipboard, to.area);
    if (e != Err::ok) reportError(host(), to.area, e);
    return e == Err::ok;
}
void dropFrom(View& from, View& to, bool copies, std::uint32_t modifiers) {
    Host clipboard;                               // of its own: the one of the system stays as it is
    if (copySelection(clipboard, from.area, false) != Err::ok || !drop(to, clipboard, modifiers) || copies) return;
    std::lock_guard g(from.area->mutex);
    if (!from.area->locked()) from.area->change("undo.move", [&] { from.area->removeSelection(); });
}
// From other objects of the form and from other applications (KEEP-2, CLP-4).
Host::Clipboard dragged(PA_PluginParameters p, std::vector<std::string>& files) {
    Host::Clipboard c;
    PA_PasteboardRef board = PA_GetDragAndDropPasteboard(PA_GetDragAndDropContext(p));
    auto data = [&](const char16_t* kind) {
        std::u16string k = kind;
        Bytes b;
        if (!board || !PA_IsPasteboardDataAvailable(board, unichars(k))) return b;
        PA_ulong32 n = PA_GetPasteboardDataSize(board, unichars(k));
        if (PA_Handle h = PA_GetPasteboardData(board, unichars(k))) { auto* q = reinterpret_cast<const std::uint8_t*>(PA_LockHandle(h)); if (n < 200u << 20) b.assign(q, q + n); PA_UnlockHandle(h); PA_DisposeHandle(h); }
        return b;
    };
    auto string = [](const Bytes& b) { return std::string(b.begin(), std::find(b.begin(), b.end(), std::uint8_t(0))); };     // Windows ends text with a zero
    auto wide = [](const Bytes& b) { std::u16string s(b.size() / 2, 0); std::memcpy(s.data(), b.data(), s.size() * 2); return toUtf8(s.substr(0, s.find(u'\0'))); };
    for (int i = 1; i <= 50; ++i) {
        Bytes b = data((u"com.4d.private.file.url." + toUtf16(std::to_string(i))).c_str());
        if (b.empty()) b = data((u"com.4d.file.url." + toUtf16(std::to_string(i))).c_str());
        if (b.empty()) break;
        std::u16string s(b.size() / 2, 0);
        std::memcpy(s.data(), b.data(), s.size() * 2);
        while (!s.empty() && !s.back()) s.pop_back();
        files.push_back(toUtf8(s));
    }
    if (Bytes b = data(u"com.4d.private.file.url"); files.empty() && b.size() > 20) {                      // Windows: all files in one DROPFILES
        std::uint32_t start = 0, unicode = 0;
        std::memcpy(&start, b.data(), 4);
        std::memcpy(&unicode, b.data() + 16, 4);
        if (unicode && start < b.size()) {
            std::u16string s((b.size() - start) / 2, 0);
            std::memcpy(s.data(), b.data() + start, s.size() * 2);
            for (std::size_t i = 0; i < s.size() && s[i] && files.size() < 50;) { std::u16string name = s.substr(i, s.find(u'\0', i) - i); files.push_back(toUtf8(name)); i += name.size() + 1; }
        }
    }
    c.rtf = string(data(u"com.4d.private.text.rtf"));
    if (c.rtf.empty()) c.rtf = string(data(u"public.rtf"));
    c.html = string(data(u"public.html"));
    if (c.html.empty()) { c.html = string(data(u"com.4d.private.text.html")); c.html.erase(0, c.html.find('<')); }     // Windows: a header with offsets is in front
    c.picture = data(u"public.png");
    if (c.picture.empty()) c.picture = data(u"PNG");
    c.text = wide(data(u"com.4d.private.text.utf16"));
#if !defined(_WIN32)
    if (c.text.empty()) c.text = wide(data(u"com.4d.private.text.native"));     // the code page of the system on Windows
#endif
    if (c.text.empty()) c.text = string(data(u"public.utf8-plain-text"));
    if (c.text.empty() && c.rtf.empty() && c.html.empty() && c.picture.empty() && files.empty()) {       // a variable or a field: its value
        PA_DragAndDropInfo i = PA_GetDragAndDropInfo(p);
        if (PA_GetDragAndDropKind(i) == eDK_DragField) {
            short t = 0, f = 0;
            PA_GetDragAndDropTableField(i, &t, &f);
            Object o;
            o.kind = Object::Kind::field;
            o.table = t; o.field = f;
            if (auto shown = host().compute(o)) { c.text = shown.value.text; c.picture = shown.value.picture; }
        } else if (PA_GetDragAndDropKind(i) == eDK_DragVariable) {
            PA_long32 index = 0;
            PA_Variable x = PA_GetDragAndDropVariable(i, &index);
            if (PA_GetVariableKind(x) == eVK_Picture) c.picture = pictureBytes(PA_GetPictureVariable(x));
            else { std::vector<Var> a; a.push_back(Var(x)); c.text = run4D(10, a).toText(); a[0].release(); }          // String
        }
    }
    return c;
}
bool mayDrop(PA_PluginParameters p, View& v) {
    const PA_Event* e = rawEvent(p);              // PA_GetDragPositions knows eAE_Drag only, and gives 0, 0 for the others
    v.rect = rectOf(p);
    v.at = {e->fWhereH - v.rect.x, e->fWhereV - v.rect.y};
    return allows(v, areaProp::allowDrop) && v.editor->dropAt(v.at);
}
void dropped(PA_PluginParameters p, const ViewPtr& v) {
    if (!mayDrop(p, *v)) { v->editor->endDrop(); return; }
    std::uint32_t m = modifiersOf(rawEvent(p));
    std::vector<std::string> files;
    Host clipboard;
    Host::Clipboard c = dragged(p, files);
    if (files.empty()) { clipboard.writeClipboard(c); drop(*v, clipboard, m); return; }
    auto at = v->editor->dropPosition();
    StoryRef story = v->editor->dropStory();
    v->editor->endDrop();
    if (!at) return;
    { std::lock_guard g(v->area->mutex); v->area->selectStory(story); v->area->select(*at, *at); }
    fire(host(), v->area, event::filesDropped, std::int32_t(files.size()), flags(m), eventInfo("filesDropped", "text", *at, flags(m)));
    for (const std::string& f : files) {
        auto b = host().readFile(f);
        Err e = !b ? b.error : insertBytes(host(), v->area, b.value, Format::unknown, Origin::user);
        if (e == Err::fileType && b) e = insertPictureBytes(v->area, b.value);
        if (e != Err::ok) reportError(host(), v->area, e);
    }
}

}  // namespace

void areaEvent(PA_PluginParameters p) {
    PA_AreaEvent event = PA_GetAreaEvent(p);
    if (tracing() && event != eAE_Idle && event != eAE_Cursor && event != eAE_EndExecutionCycle && event != eAE_UpdateEditCommands) std::fprintf(stderr, "WR sdk %d\n", int(event));
    switch (event) {
        case eAE_InitArea: case eAE_InitAdvancedProperties:                      // forms send the second, windows the first
            if (!viewFor(p)) openArea(p, event == eAE_InitArea);
            return;
        case eAE_DesignUpdate: designPicture(p); return;
        case eAE_IsFocusable: PA_SetAreaFocusable(p, 1); return;
        default: break;
    }
    ViewPtr v = viewFor(p);
    if (!v) { PA_DontTakeEvent(p); return; }
    if (v->printing && printEvent(p, v, event)) return;
    if (!v->window && !v->fullWindow) v->window = std::int32_t(run4D(kCurrentFormWindow).toNumber());
    auto mouse = [&](ui::Input::Type type) {
        ui::Input e{type};
        short x = 0, y = 0;
        PA_GetClick(p, &x, &y);
        v->rect = rectOf(p);
        e.at = v->at = {x - v->rect.x, y - v->rect.y};
        e.modifiers = v->modifiers = modifiersOf(rawEvent(p));
        return e;
    };
    using T = ui::Input::Type;
    auto released = [&](ui::Input e) {
        v->buttonDown = false;
        e.right = std::exchange(v->right, false);
        auto to = v->over.lock();
        bool copy = v->editor->dragCopies(), across = v->editor->dragging() && to;
        if (across) { ui::Input stop{T::key}; stop.key = ui::Key::escape; v->send(stop); }                 // nothing moves in this area
        else v->send(e);
        if (across) dropFrom(*v, *to, copy, e.modifiers);
        leaveNeighbour(*v);
    };
    bool redraw = false;
    switch (event) {
        case eAE_Deinit: closeArea(p, v); return;
        case eAE_Update: update(p, *v); return;                                  // methods run on the next event, not while drawing
        case eAE_Scroll: case eAE_ShowHide: case eAE_PageChange: v->rect = rectOf(p); redraw = true; break;
        case eAE_MouseDown: {
            ui::Input e = mouse(T::mouseDown);
            // On macOS a click makes 4D's own view the first responder, and the input view detaches. The area
            // still has the focus for 4D, which sends no eAE_Select, so it is taken back here.
            if (v->selected && !v->focused) {
                v->focused = true;
                v->send(ui::Input{T::focusIn});
                v->editor->run(host());           // a composition that was open is committed where it was, before the click moves the caret
                if (!open(*v)) return;
            }
            auto now = Clock::now();
            bool near = std::fabs(e.at.x - v->clickedAt.x) < 4 && std::fabs(e.at.y - v->clickedAt.y) < 4 && now - v->clicked < std::chrono::milliseconds(450);
            v->clicks = near ? v->clicks + 1 : 1;
            v->clicked = now;
            v->clickedAt = e.at;
            e.clicks = v->clicks;
            e.right = v->right = rightButtonDown() || (e.modifiers & ui::control
#if defined(_WIN32)
                && false
#endif
            );
            v->buttonDown = true;
            bool composing = v->editor->composing();
            v->send(e);
            if (composing) v->input->discard();
            redraw = true;
            break;
        }
        case eAE_MouseUp: if (v->buttonDown) released(mouse(T::mouseUp)); redraw = true; break;
        case eAE_Cursor:
            v->send(mouse(T::mouseMove));
            followDrag(*v);
            if (v->rect.contains({v->rect.x + v->at.x, v->rect.y + v->at.y}) || v->buttonDown) setCursor(v->editor->cursor());
            break;
        case eAE_MouseWheel: { ui::Input e = mouse(T::wheel); (e.modifiers & ui::shift ? e.dx : e.dy) = PA_GetMouseWheelIncrement(p) * 30.0; v->send(e); redraw = true; break; }
        case eAE_KeyDown: case eAE_AutoKey: keyDown(p, *v); redraw = true; break;
        case eAE_Select: v->selected = true; if (!v->focused) { v->focused = true; v->send(ui::Input{T::focusIn}); } redraw = true; break;
        case eAE_Deselect:
            if (v->input->ownsFocus()) break;                                    // our own input view took the focus
            v->selected = false;
            if (v->focused) { v->focused = false; v->send(ui::Input{T::focusOut}); }
            redraw = true;
            break;
        case eAE_UndoCommand: case eAE_RedoCommand: case eAE_CutCommand: case eAE_CopyCommand: case eAE_PasteCommand:
        case eAE_ClearCommand: case eAE_SelectAllCommand: editCommand(*v, event); redraw = true; break;
        case eAE_UpdateEditCommands: {
            bool panel = v->editor->inPanel();
            std::lock_guard g(v->area->mutex);
            auto on = [&](std::int32_t c) { return char(panel || commandState(host(), *v->area, c).enabled); };
            PA_UpdateEditMenu(on(1), on(2), on(3), on(4), on(5), on(6), on(7));
            break;
        }
        case eAE_AllowDrop: PA_AllowDrop(p, mayDrop(p, *v)); redraw = true; break;
        case eAE_Drag: mayDrop(p, *v); redraw = true; break;
        case eAE_Drop: dropped(p, v); redraw = true; break;
        case eAE_LoadRecord: if (!v->fullWindow) loadRecord(*v); redraw = true; break;
        case eAE_SaveRecord: if (!v->fullWindow) saveRecord(*v); break;
        case eAE_Idle:                                                           // 4D does not say when the pointer leaves
            if (!v->buttonDown && !v->editor->tooltip().empty()) {
                std::vector<Var> where;
                for (int i = 0; i < 3; ++i) where.push_back(Var::real(0));
                run4D(kGetMouse, where);
                Point at{where[0].toNumber() - v->rect.x, where[1].toNumber() - v->rect.y};
                if (at.x < 0 || at.y < 0 || at.x >= v->rect.width || at.y >= v->rect.height) { ui::Input away{T::mouseMove}; away.at = {-1, -1}; v->send(away); }
            }
            break;
        case eAE_EndExecutionCycle: break;
        default: PA_DontTakeEvent(p); return;
    }
    if (v->buttonDown && event != eAE_MouseDown && !mouseButtonDown() && !rightButtonDown()) {      // 4D does not always send the mouse up
        ui::Input up{T::mouseUp};
        up.at = v->at;
        up.modifiers = v->modifiers;
        released(up);
        redraw = true;
    }
    if (!open(*v)) return;
    v->editor->run(host());
    if (!open(*v)) return;                                                       // closed by a method
    syncTextInput(*v);
    if (v->external) nameWindow(*v);
    if (!redraw && !v->editor->wantsFrame()) return;
    PA_RequestRedraw(p);
    // 4D takes that only at the end of an execution cycle, and none follows these events: a caret that blinks, a button under
    // the pointer and a tooltip would stay as they are. A hidden area gets no frame: it must not ask all the time.
    if ((event == eAE_Idle || event == eAE_Cursor) && !(v->asked && Clock::now() - *v->asked < std::chrono::milliseconds(500))) {
        v->asked = Clock::now();
        PA_RedrawArea(p, 0, nullptr);
    }
}

Err SdkHost::fullWindow(const AreaPtr& area) {
    if (!area || !interactive()) return Err::unavailable;
    if (gFull.dialog) {                                                           // the command also returns to the form
        if (gFull.area != area->id || gFull.process != process()) return Err::unavailable;
        PA_Dial4DCancelValidate(gFull.dialog, 0);
        return Err::ok;
    }
    { std::lock_guard g(gViews); if (!views.count(area->id)) return Err::unavailable; }                  // offscreen
    std::u16string form = u"write_window", title;
    { std::lock_guard g(area->mutex); title = toUtf16(!area->options.windowTitle.empty() ? area->options.windowTitle : area->name.empty() ? "4D Write" : area->name); }
    gFull = {area, nullptr, area->id, process()};
    PA_Dial4D d = PA_OpenDialog(PA_NewDialog(), unichars(form), unichars(title), 1);
    gFull.opening.reset();
    if (tracing()) std::fprintf(stderr, "WR full window %p error %d\n", static_cast<void*>(d), int(PA_GetLastError()));
    if (!d) { gFull = {}; return Err::unavailable; }
    gFull.dialog = d;
    PA_Unichar variable[256] = {};
    while (PA_ModalDialog(d, variable) == 0) {}
    PA_CloseDialog(d);
    gFull = {};
    return Err::ok;
}
void SdkHost::redraw(const Area&) {}              // the editor sees the counter of the area on its next event
void SdkHost::saveInField(const AreaPtr& area) {  // autosave: the field in memory; accepting the record stores it (REC-6)
    ViewPtr v;
    { std::lock_guard g(gViews); auto i = views.find(area->id); if (i != views.end()) v = i->second; }
    if (v && v->field && !v->legacy) if (Err e = writeField(*v); e != Err::ok) reportError(*this, area, e);
}

void stop() {
    { std::lock_guard g(gViews); views.clear(); }
    for (const AreaPtr& a : Registry::shared().all()) Registry::shared().remove(a->id);
}

}  // namespace wr::plugin
