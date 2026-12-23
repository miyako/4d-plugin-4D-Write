// Files, blobs, the clipboard, document information and printing options.
#include "Internal.h"
#include "formats/Zip.h"
#include <algorithm>
#include <cmath>
#include <ctime>

namespace wr {

static double localNow() {
    std::time_t t = std::time(nullptr);
    std::tm l{};
#ifdef _WIN32
    localtime_s(&l, &t);
    return double(_mkgmtime(&l));
#else
    localtime_r(&t, &l);
    return double(timegm(&l));
#endif
}

namespace detail {
// View settings that travel with the document.
static const std::pair<const char*, int> kViews[] = {{"viewMode", docProp::viewMode}, {"rulers", docProp::rulers}, {"frames", docProp::frames}, {"headers", docProp::headers}, {"footers", docProp::footers}, {"pictures", docProp::pictures},
    {"horizontalScrollbar", docProp::hScroll}, {"verticalScrollbar", docProp::vScroll}, {"statusBar", docProp::statusBar}, {"menuBar", docProp::menuBar}, {"standardBar", docProp::standardBar}, {"formatBar", docProp::formatBar}, {"styleBar", docProp::styleBar},
    {"bordersBar", docProp::bordersBar}, {"invisibles", docProp::invisibles}, {"references", docProp::references}, {"horizontalSplitter", docProp::hSplitter}, {"verticalSplitter", docProp::vSplitter}, {"areaFrame", docProp::areaFrame},
    {"firstHeader", docProp::firstHeaderView}, {"firstFooter", docProp::firstFooterView}, {"draft", docProp::draft}};

static json::Value printJson(const PrintSettings& s) {
    json::Value v = json::Value::object();
    v.set("paper", s.paper); v.set("printer", s.printer); v.set("scale", s.scale); v.set("copies", s.copies); v.set("collate", s.collate); v.set("source", s.source); v.set("first", s.first); v.set("last", s.last); v.set("color", s.color); v.set("duplex", s.duplex); v.set("binding", s.binding);
    return v;
}
static PrintSettings printOf(const json::Value& v) {
    PrintSettings s;
    s.paper = v["paper"].string(); s.printer = v["printer"].string();
    s.scale = std::clamp(v["scale"].number(100), 10.0, 1000.0);
    s.copies = std::clamp(v["copies"].integer(1), 1, 9999); s.collate = v["collate"].boolean(true);
    s.source = std::max(0, v["source"].integer(0)); s.first = std::max(1, v["first"].integer(1)); s.last = std::max(-1, v["last"].integer(-1));
    s.color = std::clamp(v["color"].integer(2), 1, 2); s.duplex = std::clamp(v["duplex"].integer(0), 0, 1); s.binding = std::clamp(v["binding"].integer(0), 0, 1);
    return s;
}
static json::Value settingsOf(const Area& a) {
    json::Value v = json::Value::object(), w = json::Value::object();
    for (auto [name, p] : kViews) if (!(a.readOnly && (p == docProp::menuBar || p == docProp::rulers || p == docProp::statusBar))) w.set(name, a.view[std::size_t(p)]);
    v.set("view", std::move(w)); v.set("zoom", a.options.get(areaProp::zoom)); v.set("fit", a.fit); v.set("print", printJson(a.print));
    return v;
}
static void takeSettings(Area& a, const json::Value& v) {
    if (!v.isObject()) return;
    for (auto [name, p] : kViews) if (const json::Value* x = v["view"].find(name); x && x->isNumber()) {
        if (a.readOnly && (p == docProp::menuBar || p == docProp::rulers || p == docProp::statusBar)) continue;
        a.view[std::size_t(p)] = std::clamp(x->integer(), 0, p == docProp::viewMode ? 2 : 1);
    }
    bool last = a.options.get(areaProp::savedZoom) == 1;
    a.options.set(areaProp::zoom, last ? std::clamp(v["zoom"].integer(100), 25, 800) : 100);
    a.fit = last ? std::clamp(v["fit"].integer(0), 0, 2) : 0;
    if (v["print"].isObject()) a.print = printOf(v["print"]);
}

Bytes previewPng(Area& a) {
    LayoutPtr l = a.layout();
    PageLook look;
    look.references = l->references();
    const Page& p = l->page(0);
    auto r = pagePng(*l, 0, std::min(1.0, 800 / std::max(p.width, p.height)), look);
    return r ? std::move(r.value) : Bytes{};
}
// Raw HTML and RTF go into files as they are. Not from a document that nobody has allowed to run code (15.4).
void withoutCode(const Area& a, Document& d, Report& r) {
    if (mayRun(a)) return;
    int n = 0;
    mapObjects(d, [&](const ObjectPtr& o, const StoryRef&) -> ObjectPtr {
        if ((o->kind != Object::Kind::html && o->kind != Object::Kind::rtf) || o->source.empty()) return nullptr;
        ++n;
        Object x = *o;
        x.source.clear();
        return std::make_shared<const Object>(std::move(x));
    });
    if (n) r.add(Report::stripped, "untrustedCode", n);
}
WriteOptions writeOptions(Area& a, bool references) {
    WriteOptions o;
    o.references = references;
    LayoutPtr l = a.layout();
    o.pageCount = l->pages();
    // Marks of footnotes in reading order.
    auto marks = std::make_shared<std::map<std::string, int>>();
    eachObject(a.document, [&](const ObjectPtr& x, const StoryRef&, std::int32_t) { if (x->kind == Object::Kind::footnote) marks->emplace(x->id, int(marks->size()) + 1); });
    o.value = [l, marks](const Object& x) -> std::string {
        switch (x.kind) {
            case Object::Kind::pageCount: return std::to_string(l->pages());
            case Object::Kind::footnote: { auto i = marks->find(x.id); return i == marks->end() ? "1" : std::to_string(i->second); }
            default: return x.cached;
        }
    };
    return o;
}
}  // namespace detail
using namespace detail;

Bytes areaBytes(Area& a, bool preview) { return writeNative(a.document, settingsOf(a), preview ? previewPng(a) : Bytes{}, false); }

static ReadOptions readOptions(Host& host, Area& a) {
    ReadOptions o;
    o.language = a.document.settings.language;
    if (a.options.get(areaProp::fetch) == 1) o.fetch = [&host](const std::string& url) { return host.fetch(url); };
    return o;
}
static bool isFragment(const Bytes& b) { ZipReader z; return z.open(b) == ZipReader::Status::ok && z.has("fragment.json"); }
Err openBytes(Host& host, const AreaPtr& area, const Bytes& b, Format forced, Origin origin, std::string* text) {
    if (b.empty()) return Err::blob;
    if (forced == Format::unknown && isFragment(b)) { if (text) *text = "WR INSERT STYLED TEXT"; return Err::blob; }
    ReadOptions o;
    { std::lock_guard g(area->mutex); o = readOptions(host, *area); }
    Report report;
    Loaded l = readAny(b, forced, o, report);
    if (l.error != Err::ok && l.error != Err::repaired) { if (text) *text = l.text; return l.error; }
    {
        std::lock_guard g(area->mutex);
        Area& a = *area;
        a.replaceDocument(std::move(l.document));
        takeSettings(a, l.settings);
        a.origin = origin;
        a.allowed = false;
        a.report = report.toJson();
        a.options.set(areaProp::modified, 0);
        ++a.scrolls;
    }
    // Fields and expressions are current when a document appears (15.2). What cannot be computed is in the report.
    if (host.cooperative()) computeReferences(host, area);
    std::lock_guard g(area->mutex);
    area->options.set(areaProp::modified, 0);
    return Err::ok;
}
Err openFile(Host& host, const AreaPtr& area, const std::string& path, Format forced, Origin origin) {
    auto b = host.readFile(path);
    if (!b) return b.error;
    std::string text;
    Format f = forced == Format::unknown ? sniff(b.value) : forced;
    if (Err e = openBytes(host, area, b.value, forced, origin, &text); e != Err::ok) return e;
    std::lock_guard g(area->mutex);
    area->path = path;
    area->format = f == Format::unknown ? Format::text8 : f;
    if (f == Format::nativeTemplate || formatOfExtension(path) == Format::nativeTemplate) { area->path.clear(); area->format = Format::native; }            // a copy of the template
    return Err::ok;
}
Result<Bytes> exportBytes(Host&, const AreaPtr& area, Format f, bool references) {
    Document d;
    WriteOptions o;
    LayoutPtr l;
    json::Value settings;
    Bytes preview;
    Report report;
    {
        std::lock_guard g(area->mutex);
        Area& a = *area;
        d = a.document;
        if (f == Format::html || f == Format::rtf) withoutCode(a, d, report);
        if (f == Format::native || f == Format::nativeTemplate) { settings = settingsOf(a); if (a.options.get(areaProp::savePreview)) preview = previewPng(a); }
        else { o = writeOptions(a, references); l = bool(a.view[docProp::references]) == references ? a.layout() : nullptr; }
    }
    report.source = trim(codeOf(f));
    Bytes b;
    switch (f) {
        case Format::native: case Format::nativeTemplate: b = writeNative(d, settings, preview, f == Format::nativeTemplate); break;
        case Format::docx: b = writeDocx(d, o, report); break;
        case Format::rtf: b = writeRtf(d, o, report); break;
        case Format::html: b = writeHtml(d, o, report); break;
        case Format::pdf: { auto r = writePdf({l ? l : Layout::of(d, references)}); if (!r) return r; b = std::move(r.value); break; }
        case Format::text16: case Format::text8: case Format::text1252: case Format::textMac: b = writeText(d, f, o, report); break;
        case Format::doc: return {{}, Err::noConverter};
        case Format::legacy: return {{}, Err::legacy};
        default: return {{}, Err::fileType};
    }
    std::lock_guard g(area->mutex);
    area->report = report.toJson();
    return {std::move(b), Err::ok};
}
Err saveFile(Host& host, const AreaPtr& area, std::string& path, Format f) {
    bool references;
    double before;
    {
        std::lock_guard g(area->mutex);
        references = area->view[docProp::references] == 1;
        before = area->document.info.modified;
        area->document.info.modified = localNow();                                       // the dates are those of the file
        if (area->document.info.created <= 0) area->document.info.created = area->document.info.modified;
    }
    auto undo = [&](Err e) { std::lock_guard g(area->mutex); area->document.info.modified = before; return e; };
    // The extension follows the format; .4w7 and other extensions of the same format stay (11.2).
    if (formatOfExtension(path) != f && !(formatOfExtension(path) == Format::text8 && lower(extensionOf(f)) == ".txt")) {
        if (formatOfExtension(path) != Format::unknown) path.resize(path.find_last_of('.'));
        path += extensionOf(f);
    }
    bool server = false;                          // a template by its bare name, with wr save template on server
    if (f == Format::nativeTemplate && path.find_first_of("/\\:") == std::string::npos) { std::lock_guard g(area->mutex); server = area->options.get(areaProp::saveTemplates) != 0; }
    if (!server && host.fileExists(path)) { auto old = host.readFile(path); if (old && sniff(old.value) == Format::legacy) return undo(Err::fileType); }      // OLD-2
    auto b = exportBytes(host, area, f, references);
    if (!b) return undo(b.error);
    if (Err e = server ? host.writeTemplate(path, b.value, true) : host.writeFile(path, b.value); e != Err::ok) return undo(e);
    if (f == Format::pdf || f == Format::nativeTemplate) return Err::ok;                 // a copy: the document is still not saved
    std::lock_guard g(area->mutex);
    area->path = path;
    area->format = f;
    area->options.set(areaProp::modified, 0);
    return Err::ok;
}
bool saveChanges(Host& host, const AreaPtr& area) {
    std::string path, name;
    Format f;
    {
        std::lock_guard g(area->mutex);
        if (!area->options.get(areaProp::modified) || !area->options.get(areaProp::confirm) || area->offscreen) return true;
        path = area->path; f = area->format; name = area->name;
    }
    if (!host.interactive()) return true;
    std::string l = host.language();
    if (!host.confirm(tr(l, "save.ask"), tr(l, "save"), tr(l, "dont.save"))) return true;
    if (path.empty()) {
        auto p = host.chooseFile(true, name, f);
        if (!p) return false;
        path = p.value;
    }
    Err e = saveFile(host, area, path, f);
    if (e != Err::ok) reportError(host, area, e);
    return e == Err::ok;
}

// ---- clipboard and pieces ------------------------------------------------------------------------------------------------------------------

Err copySelection(Host& host, const AreaPtr& area, bool cut) {
    Host::Clipboard c;
    {
        std::lock_guard g(area->mutex);
        Area& a = *area;
        if (std::int32_t n = a.selectedPicture()) {
            auto x = a.document.assets.find(a.pagePicture(n)->asset);
            if (x != a.document.assets.end()) c.picture = x->second->bytes;
        } else {
            if (a.selection.empty()) return Err::unavailable;
            Blocks f = copyRange(a.document, a.selection.story, a.range());
            c.fragment = writeFragment(a.document, f);
            Document d = a.document;              // the same document with only this text, for the other formats
            Section s = *d.sections[std::size_t(a.caretSection())];
            for (Blocks& b : s.stories) b = {};
            s.stories[frameText] = f;
            d.sections = {std::make_shared<const Section>(std::move(s))};
            d.pictures.clear();
            d.info = {};
            finish(d);
            WriteOptions o;
            o.references = a.view[docProp::references] == 1;
            Report r;
            withoutCode(a, d, r);
            Bytes rtf = writeRtf(d, o, r), html = writeHtml(d, o, r);
            c.rtf.assign(rtf.begin(), rtf.end());
            c.html.assign(html.begin(), html.end());
            Bytes t = writeText(d, Format::text8, o, r);
            c.text = decodeText(t, Format::text8);
            if (ObjectPtr p = a.selectedObject(); p && p->kind == Object::Kind::picture) if (auto x = a.document.assets.find(p->asset); x != a.document.assets.end()) c.picture = x->second->bytes;
        }
    }
    host.writeClipboard(c);
    if (!cut) return Err::ok;
    std::lock_guard g(area->mutex);
    Area& a = *area;
    a.change("undo.cut", [&] {
        if (std::int32_t n = a.selectedPicture()) { a.document.pictures.erase(a.document.pictures.begin() + (n - 1)); a.selection.picture.clear(); }
        else a.removeSelection();
    });
    return Err::ok;
}
// The body of a document as one piece: its styles are copied into the text, as direct formatting already has them.
static void insertDocument(Area& a, Document&& d) {
    for (auto& [hash, x] : d.assets) a.document.assets.emplace(hash, x);
    Blocks all;
    for (const SectionPtr& s : d.sections) for (const Block& b : s->stories[frameText].items) all.items.push_back(b);
    Bytes piece = writeFragment(d, all);
    auto f = readFragment(piece, a.document);
    if (!f) return;
    renewIds(f.value);
    a.insertPieces(std::move(f.value));
}
Err insertBytes(Host& host, const AreaPtr& area, const Bytes& b, Format f, Origin origin) {
    if (b.empty()) return Err::blob;
    ReadOptions o;
    { std::lock_guard g(area->mutex); o = readOptions(host, *area); }
    Report report;
    Loaded l = readAny(b, f, o, report);
    if (l.error != Err::ok) return l.error;
    std::lock_guard g(area->mutex);
    area->change("undo.insert", [&] { insertDocument(*area, std::move(l.document)); });
    area->report = report.toJson();
    if (origin == Origin::user && area->origin != Origin::user) { bool code = false; eachObject(area->document, [&](const ObjectPtr& x, const StoryRef&, std::int32_t) { code = code || x->kind == Object::Kind::expression; }); if (code) { area->origin = Origin::user; area->allowed = false; } }
    return Err::ok;
}
Err insertPictureBytes(const AreaPtr& area, const Bytes& b, bool page) {
    AssetPtr x = makeAsset(b);
    if (!x) return Err::pictureFormat;
    std::lock_guard g(area->mutex);
    Area& a = *area;
    a.change("undo.insert", [&] {
        std::string hash = a.document.addAsset(x);
        if (page) { PagePicture p; p.id = newId('g'); p.asset = hash; p.width = x->width; p.height = x->height; p.page = std::max(1, placeOf(a, a.selection.caret).page); p.x = a.section().page.left; p.y = a.section().page.top; std::string id = p.id; a.document.pictures.push_back(std::move(p)); a.selection.picture = id; return; }
        Object o; o.kind = Object::Kind::picture; o.id = newId('o'); o.asset = hash;
        insertedWidth(a, o);
        a.insert(std::move(o));
    });
    return Err::ok;
}
Err paste(Host& host, const AreaPtr& area, int kind) {
    Host::Clipboard c = host.readClipboard();
    auto bytes = [](const std::string& s) { return Bytes(s.begin(), s.end()); };
    if ((kind == 0 || kind == 5) && !c.fragment.empty()) {
        std::lock_guard g(area->mutex);
        Area& a = *area;
        Err bad = Err::ok;
        a.change("undo.paste", [&] { auto f = readFragment(c.fragment, a.document); if (!f) { bad = f.error; return; } renewIds(f.value); a.insertPieces(std::move(f.value)); });
        if (bad == Err::ok) return bad;
    }
    if ((kind == 0 || kind == 3) && !c.rtf.empty()) if (Err e = insertBytes(host, area, bytes(c.rtf), Format::rtf, Origin::user); e == Err::ok || kind == 3) return e;
    if ((kind == 0 || kind == 2) && !c.html.empty()) if (Err e = insertBytes(host, area, bytes(c.html), Format::html, Origin::user); e == Err::ok || kind == 2) return e;
    if ((kind == 0 || kind == 4) && !c.picture.empty() && (kind == 4 || c.text.empty())) return insertPictureBytes(area, c.picture);
    if ((kind == 0 || kind == 1) && !c.text.empty()) { std::lock_guard g(area->mutex); area->change("undo.paste", [&] { area->insertText(toUtf16(c.text)); }); return Err::ok; }
    return Err::unavailable;
}

namespace detail {
namespace {

Format typeOf(Ctx& c, std::size_t k) {            // "" leaves it to the file
    std::string t = trim(c.s(k));
    if (t.empty()) return Format::unknown;
    bool known = false;
    Format f = formatOf(t, &known);
    require(known, Err::fileType);
    return f;
}
// What a command gives back: the caller's own path if the file is there, else the full one, in the form the caller used.
std::string realPath(Host& host, const std::string& given, const std::string& path) {
    if (given.find_first_of("/\\:") != std::string::npos && host.fullPath(given) == path) return given;
    return !given.empty() && given[0] == '/' ? path : host.systemPath(path);
}
void openDocument(Ctx& c) {
    c.setsOk = true;
    Area& a = c.open();
    bool offscreen = a.offscreen;
    AreaPtr p = c.area;
    Format f = typeOf(c, 2);
    // The type tells which reader only for text; content decides otherwise (11.2).
    bool asText = f == Format::text8 || f == Format::text16 || f == Format::text1252 || f == Format::textMac;
    if (f == Format::legacy) fail(Err::legacy);
    std::string path = c.s(1);
    const std::string given = path;
    Err e = c.unlocked([&] {
        if (path.empty()) {
            if (offscreen || !c.host.interactive()) return Err::path;
            Format chosen = f;
            auto r = c.host.chooseFile(false, "", chosen);
            if (!r) return r.error;
            path = r.value;
        }
        path = c.host.fullPath(path);
        return openFile(c.host, p, path, asText ? f : Format::unknown, Origin::code);
    });
    check(e);
    c.out(1, realPath(c.host, given, path));
    c.out(2, codeOf(p->format));
}
void saveDocument(Ctx& c) {
    c.setsOk = true;
    Area& a = c.look();
    AreaPtr p = c.area;
    Format f = typeOf(c, 2);
    require(f != Format::legacy, Err::legacy);
    std::string path = c.s(1);
    const std::string given = path;
    static const Format defaults[] = {Format::docx, Format::native, Format::rtf, Format::html};
    if (f == Format::unknown) f = formatOfExtension(path);
    if (f == Format::unknown) f = defaults[std::clamp(a.options.get(areaProp::saveFormat), 0, 3)];
    bool offscreen = a.offscreen;
    std::string name = a.name;
    Err e = c.unlocked([&] {
        if (path.empty()) {
            if (offscreen || !c.host.interactive()) return Err::path;
            auto r = c.host.chooseFile(true, name, f);
            if (!r) return r.error;
            path = r.value;
        }
        path = c.host.fullPath(path);
        return saveFile(c.host, p, path, f);
    });
    check(e);
    c.out(1, realPath(c.host, given, path));
    c.out(2, codeOf(f));
}
void split(double t, Date& d, std::int32_t& seconds) {
    if (t <= 0) { seconds = 0; return; }
    std::int64_t s = std::int64_t(t), days = s / 86400;
    seconds = std::int32_t(s % 86400);
    // Civil date from days since 1970 (H. Hinnant).
    days += 719468;
    std::int64_t era = days / 146097;
    std::int64_t doe = days - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    d.day = std::int32_t(doy - (153 * mp + 2) / 5 + 1);
    d.month = std::int32_t(mp < 10 ? mp + 3 : mp - 9);
    d.year = std::int32_t(yoe + era * 400 + (d.month <= 2));
}
void documentInfo(Ctx& c) {
    const Info& i = c.look().document.info;
    c.out(1, i.title); c.out(2, i.subject); c.out(3, i.author); c.out(4, i.company); c.out(5, i.notes);
    Date d; std::int32_t t;
    split(i.created, d, t); c.out(6, Arg{d}); c.out(7, t);
    d = {}; split(i.modified, d, t); c.out(8, Arg{d}); c.out(9, t);
    c.out(10, std::int32_t(c.area->document.settings.locked));
}
void setDocumentInfo(Ctx& c) {
    Area& a = c.open();
    a.change("undo.document", [&] { Info& i = a.document.info; i.title = c.s(1); i.subject = c.s(2); i.author = c.s(3); i.company = c.s(4); i.notes = c.s(5); });
}
void lockDocument(Ctx& c) { Area& a = c.open(); std::int32_t v = c.i(1); require(v == 0 || v == 1, Err::parameter2); if (a.document.settings.locked == (v == 1)) return; a.document.settings.locked = v == 1; ++a.version; a.options.set(areaProp::modified, 1); }
void dragSource(Ctx& c) { Area& a = c.look(); require(!a.dragSource.empty() || a.dropInfo, Err::noEvent); c.out(1, Arg{Pointer{a.dragSource}}); }
void dropTarget(Ctx& c) { Area& a = c.look(); require(!a.dropTarget.empty() || a.dropInfo, Err::noEvent); c.out(1, Arg{Pointer{a.dropTarget}}); }
void dropInfoCommand(Ctx& c) { Area& a = c.look(); require(a.dropInfo.has_value(), Err::noEvent); c.out(1, a.dropInfo->first); c.out(2, a.dropInfo->second); }

// ---- printing ------------------------------------------------------------------------------------------------------------------------------

void print(Ctx& c) {
    c.look();
    std::int32_t mode = c.i(1), copies = c.i(2);
    require(mode == 0 || mode == 1, Err::parameter2);
    AreaPtr p = c.area;
    check(c.unlocked([&] { return printArea(c.host, p, mode == 1, copies, false); }));
}
void merge(Ctx& c) {
    Area& a = c.look();
    AreaPtr p = c.area;
    if (c.i(1) == 0) { require(!a.offscreen, Err::needsForm); requestPanel(a, 109); return; }
    bool dialog = c.i(2) == 1 && !a.offscreen;
    check(c.unlocked([&] { return printMerge(c.host, p, c.i(1), dialog); }));
}
const Host::Paper* paperNamed(const std::vector<Host::Paper>& all, const std::string& name) { for (const auto& p : all) if (sameName(p.name, name)) return &p; return nullptr; }
void resizePaper(Area& a, double w, double h, const std::array<double, 4>& dead) {
    a.change("undo.document", [&] { for (std::size_t i = 0; i < a.document.sections.size(); ++i) { PageSetup& p = mutableSection(a.document, std::int32_t(i)).page; bool wide = p.width > p.height; p.width = wide ? std::max(w, h) : w; p.height = wide ? std::min(w, h) : h; p.dead = dead; } });
}
bool roomy(const Area& a, double w, double h) { for (const SectionPtr& s : a.document.sections) if (w - s->page.left - s->page.right < 10 || h - s->page.top - s->page.bottom < 10) return false; return true; }
void setPrintOption(Ctx& c) {
    Area& a = c.open();
    PrintSettings& s = a.print;
    double v = c.d(2), v2 = c.d(3);
    std::string t = c.s(4);
    c.setsOk = true;
    auto value = [](bool ok) { require(ok, Err::optionValue); };
    switch (c.i(1)) {
        case 1: {
            auto all = c.unlocked([&] { return c.host.papers(); });
            if (v == 0 && v2 == 0) {
                const auto* p = paperNamed(all, t);
                value(p && roomy(a, p->width, p->height));
                resizePaper(a, p->width, p->height, p->dead);
                s.paper = p->name;
            } else { value(v >= 20 && v2 >= 20 && v <= 14400 && v2 <= 14400 && roomy(a, v2, v)); resizePaper(a, v2, v, {}); s.paper.clear(); for (const auto& p : all) if (std::fabs(p.width - v2) < 1.5 && std::fabs(p.height - v) < 1.5) s.paper = p.name; }
            return;
        }
        case 2: {
            value(v == 1 || v == 2);
            const PageSetup& p = a.document.sections[0]->page;
            if ((p.width > p.height) == (v == 2)) return;
            value(roomy(a, p.height, p.width));
            a.change("undo.document", [&] { for (std::size_t i = 0; i < a.document.sections.size(); ++i) { PageSetup& q = mutableSection(a.document, std::int32_t(i)).page; if ((q.width > q.height) != (v == 2)) { std::swap(q.width, q.height); std::rotate(q.dead.begin(), q.dead.begin() + 1, q.dead.end()); } } });
            return;
        }
        case 3: value(v >= 10 && v <= 1000); s.scale = v; return;
        case 4: value(v >= 1 && v <= 9999); s.copies = std::int32_t(v); return;
        case 5:
#ifdef _WIN32
            value(v >= 0 && v <= 1000); s.source = std::int32_t(v); return;
#else
            fail(Err::optionValue);
#endif
        case 6: value(v >= 1); s.first = std::int32_t(std::min(v, 1e6)); return;
        case 7: value(v == -1 || v >= 1); s.last = std::int32_t(std::min(v, 1e6)); return;
        case 8: value(v == 1 || v == 2); s.color = std::int32_t(v); return;
        case 9: value(v >= 1 && v <= 3 && v == std::floor(v)); s.destination = std::int32_t(v); s.path = v == 1 ? "" : t; return;
        case 11: value((v == 0 || v == 1) && (v2 == 0 || v2 == 1)); s.duplex = std::int32_t(v); s.binding = std::int32_t(v2); return;
        case 12: setJobName(t); return;
        default: fail(Err::option);
    }
}
void getPrintOption(Ctx& c) {
    const Area& a = c.look();
    const PrintSettings& s = a.print;
    const PageSetup& p = a.document.sections[0]->page;
    double v = 0, w = 0;
    std::string t;
    switch (c.i(1)) {
        case 1: v = p.height; w = p.width; if (p.width > p.height) std::swap(v, w); t = s.paper; break;
        case 2: v = p.width > p.height ? 2 : 1; break;
        case 3: v = s.scale; break;
        case 4: v = s.copies; break;
        case 5: v = s.source; break;
        case 6: v = s.first; break;
        case 7: v = s.last; break;
        case 8: v = s.color; break;
        case 9: v = s.destination; t = s.path; break;
        case 11: v = s.duplex; w = s.binding; break;
        case 12: t = jobName(); break;
        default: fail(Err::option);
    }
    c.out(2, v); c.out(3, w); c.out(4, t);
}
constexpr const char* kPrintType = "application/vnd.4d.write.print+json";
void printToBlob(Ctx& c) {
    c.setsOk = true;
    Area& a = c.look();
    auto known = c.unlocked([&] { return c.host.printer(); });
    json::Value v = json::Value::object();
    v.set("type", kPrintType); v.set("version", 1);
    PrintSettings s = a.print;
    if (s.printer.empty()) s.printer = known;
    v.set("print", printJson(s));
    const PageSetup& p = a.document.sections[0]->page;
    json::Value q = json::Value::object();
    q.set("width", p.width); q.set("height", p.height); q.set("top", p.top); q.set("bottom", p.bottom); q.set("left", p.left); q.set("right", p.right);
    v.set("page", std::move(q));
    std::string t = v.dump();
    c.result(Arg{Bytes(t.begin(), t.end())});
}
void blobToPrint(Ctx& c) {
    c.setsOk = true;
    Area& a = c.open();
    std::int32_t kind = c.i(2);
    require(kind == 0 || kind == 1, Err::parameter3);
    const Bytes& b = c.blob(1);
    json::Value v;
    require(!b.empty() && json::parse(std::string_view(reinterpret_cast<const char*>(b.data()), b.size()), v) && v["type"].string() == kPrintType && v["print"].isObject(), Err::blob);
    require(v["version"].integer() == 1, Err::newer);
    PrintSettings s = printOf(v["print"]);
    s.destination = a.print.destination; s.path = a.print.path;
    if (kind == 0) {
        const json::Value& q = v["page"];
        Section probe = *a.document.sections[0];
        PageSetup p = probe.page;
        p.width = q["width"].number(p.width); p.height = q["height"].number(p.height); p.top = q["top"].number(p.top); p.bottom = q["bottom"].number(p.bottom); p.left = q["left"].number(p.left); p.right = q["right"].number(p.right);
        require(p.width >= 20 && p.width <= 14400 && p.height >= 20 && p.height <= 14400 && p.left >= 0 && p.right >= 0 && p.top >= 0 && p.bottom >= 0 && p.width - p.left - p.right >= 10 && p.height - p.top - p.bottom >= 10, Err::blob);
        a.change("undo.document", [&] { for (std::size_t i = 0; i < a.document.sections.size(); ++i) { PageSetup& x = mutableSection(a.document, std::int32_t(i)).page; x.width = p.width; x.height = p.height; x.top = p.top; x.bottom = p.bottom; x.left = p.left; x.right = p.right; } });
    }
    a.print = s;
}

const Command kCommands[] = {
    {"WR OPEN DOCUMENT", openDocument}, {"WR SAVE DOCUMENT", saveDocument}, {"WR GET DOCUMENT INFO", documentInfo}, {"WR SET DOCUMENT INFO", setDocumentInfo}, {"WR LOCK DOCUMENT", lockDocument}, {"WR GET DRAG SOURCE", dragSource},
    {"WR GET DROP TARGET", dropTarget}, {"WR GET DROP INFO", dropInfoCommand}, {"WR PRINT", print}, {"WR PRINT MERGE", merge}, {"WR SET PRINT OPTION", setPrintOption}, {"WR GET PRINT OPTION", getPrintOption},
    {"WR Print settings to BLOB", printToBlob}, {"WR BLOB TO PRINT SETTINGS", blobToPrint}};
}  // namespace
std::span<const Command> documentHandlers() { return kCommands; }
}  // namespace detail
}  // namespace wr
