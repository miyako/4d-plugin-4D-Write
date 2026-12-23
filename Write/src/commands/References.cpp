// Computing references, freezing, mail merge, checking, links (section 15 of DESIGN.md).
#include "Internal.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace wr {
using K = Object::Kind;

namespace detail {
void eachStory(Document& d, const std::function<void(const StoryRef&)>& fn) {
    // Headers, the body, footnotes, footers (REF-4).
    for (std::size_t i = 0; i < d.sections.size(); ++i) for (std::int32_t f : {frameRightHeader, frameLeftHeader, frameFirstHeader}) fn({f, std::int32_t(i), {}});
    fn({});
    std::vector<StoryRef> notes;
    eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { if (o->kind == K::footnote) { StoryRef r; r.note = o->id; notes.push_back(r); } });
    for (const StoryRef& r : notes) fn(r);
    for (std::size_t i = 0; i < d.sections.size(); ++i) for (std::int32_t f : {frameRightFooter, frameLeftFooter, frameFirstFooter}) fn({f, std::int32_t(i), {}});
}
void mapObjects(Document& d, const std::function<ObjectPtr(const ObjectPtr&, const StoryRef&)>& fn) {
    // Only paragraphs that change are replaced, so that layout keeps the others.
    std::vector<std::pair<StoryRef, std::int32_t>> at;
    std::vector<ObjectPtr> with;
    eachStory(d, [&](const StoryRef& r) {
        Flat f(d, r);
        for (const Entry& e : f.entries()) for (std::size_t i = 0, k = 0; i < e.paragraph->text.size() && k < e.paragraph->objects.size(); ++i) if (e.paragraph->text[i] == kObject) if (ObjectPtr o = fn(e.paragraph->objects[k++], r)) { at.push_back({r, e.start + std::int32_t(i)}); with.push_back(o); }
    });
    // Changes in one paragraph go in together.
    for (std::size_t i = 0; i < at.size();) {
        Flat f(d, at[i].first);
        std::size_t j = i;
        const Entry& e = f.entries()[f.indexAt(at[i].second)];
        std::int32_t end = e.start + e.paragraph->length();
        Paragraph p = *e.paragraph;
        for (; j < at.size() && at[j].first == at[i].first && at[j].second <= end; ++j) p.objects[std::size_t(std::count(p.text.begin(), p.text.begin() + (at[j].second - e.start), kObject))] = with[j];
        updateParagraph(d, at[i].first, e.path, std::make_shared<const Paragraph>(std::move(p)));
        i = j;
    }
}
}  // namespace detail
using namespace detail;

bool mayRun(const Area& a) {
    std::int32_t t = a.options.get(areaProp::trust);
    return t == 1 || (t == 2 && (a.origin != Origin::user || a.allowed));
}

// Computes the references of a document that no one else changes. problems: collects what could not be computed.
Err computeDocument(Host& host, const AreaPtr& area, Document& d, bool expressions, const std::string& onlyId, json::Value* problems) {
    if (!host.cooperative()) return Err::cooperative;
    struct Job { ObjectPtr object; std::int32_t part; };
    std::vector<Job> jobs;
    eachStory(d, [&](const StoryRef& r) {
        std::int32_t part = r.frame == frameText ? 0 : r.frame % 2 ? 1 : 2;
        for (const Entry& e : Flat(d, r).entries()) for (const ObjectPtr& o : e.paragraph->objects) if ((o->reference() || o->kind == K::dateTime) && (onlyId.empty() || o->id == onlyId)) jobs.push_back({o, part});
    });
    std::unordered_map<std::string, ObjectPtr> done;
    std::map<std::string, Result<Shown>> known;   // the same expression with the same format is computed once
    Err first = Err::ok;
    std::int32_t part = -1;
    bool skip = false;
    for (const Job& j : jobs) {
        if (j.part != part) { part = j.part; skip = fire(host, area, event::compute, part, 0, eventInfo("compute")); }
        if (skip) continue;
        Err e = Err::ok;
        Object o = *j.object;
        if (o.kind == K::expression && !expressions) e = Err::untrusted;
        else {
            if (o.kind == K::field && (!o.tableName.empty() || !o.fieldName.empty())) {          // REF-1
                auto f = host.fieldInfo(o.table, o.field);
                bool byNumber;
                { std::lock_guard g(area->mutex); byNumber = area->options.get(areaProp::convertByToken) == 1; }
                if (!f || (!byNumber && !(sameName(f.value.table, o.tableName) && sameName(f.value.field, o.fieldName)))) {
                    auto [t, n] = host.findField(o.tableName, o.fieldName);
                    if (t) { o.table = t; o.field = n; } else if (!f) e = Err::field;
                }
            }
            if (e == Err::ok) {
                std::string key = std::to_string(int(o.kind)) + "|" + std::to_string(o.table) + "|" + std::to_string(o.field) + "|" + o.source + "|" + o.format + "|" + std::to_string(o.dateFormat) + "|" + std::to_string(o.timeFormat);
                auto [i, isNew] = known.try_emplace(key);
                if (isNew) i->second = host.compute(o);
                if (!(e = i->second.error, e == Err::ok)) {}
                else if (!i->second.value.picture.empty()) {
                    AssetPtr x = makeAsset(i->second.value.picture);
                    if (x) { o.width = x->width; o.height = x->height; o.asset = d.addAsset(x); o.cached.clear(); double limit = textWidth(*d.sections[0]); if (o.width > limit) { o.height *= limit / o.width; o.width = limit; } }
                } else { o.asset.clear(); o.cached = i->second.value.text; }
            }
        }
        if (e != Err::ok) {
            if (first == Err::ok) first = e;
            if (problems) { json::Value v = json::Value::object(); v.set("kind", o.kind == K::field ? "field" : "expression"); v.set("text", o.kind == K::field ? "[" + o.tableName + "]" + o.fieldName : o.source); v.set("error", std::int32_t(e)); problems->push(std::move(v)); }
            continue;                             // it keeps its last value (REF-3)
        }
        if (!(o == *j.object)) done[j.object->id] = std::make_shared<const Object>(std::move(o));       // not o.id: o is moved first
    }
    if (!done.empty()) mapObjects(d, [&](const ObjectPtr& o, const StoryRef&) -> ObjectPtr { auto i = done.find(o->id); return i == done.end() ? nullptr : i->second; });
    return first;
}
Err computeReferences(Host& host, const AreaPtr& area, const std::string& onlyId) {
    Document d;
    bool run;
    std::uint64_t version;
    { std::lock_guard g(area->mutex); d = area->document; run = mayRun(*area); version = area->version; }
    json::Value problems = json::Value::array();
    Err e = computeDocument(host, area, d, run, onlyId, &problems);
    std::lock_guard g(area->mutex);
    if (area->version == version) { area->document = std::move(d); ++area->version; }
    else {                                        // a method has changed the document meanwhile: take over the values only
        std::unordered_map<std::string, ObjectPtr> now;
        eachObject(d, [&](const ObjectPtr& o, const StoryRef&, std::int32_t) { now[o->id] = o; });
        for (auto& [h, a] : d.assets) area->document.assets.emplace(h, a);
        mapObjects(area->document, [&](const ObjectPtr& o, const StoryRef&) -> ObjectPtr { auto i = now.find(o->id); return i == now.end() || *i->second == *o || i->second->source != o->source ? nullptr : i->second; });
        ++area->version;
    }
    if (problems.size()) { if (!area->report.isObject()) area->report = Report{}.toJson(); area->report.set("unresolvedFields", std::move(problems)); }
    return e;
}
Err freezeReferences(const AreaPtr& area, bool all) {
    std::lock_guard g(area->mutex);
    Area& a = *area;
    Selection keep = a.selection;
    Range r = a.range();
    a.change("undo.freeze", [&] {
        eachStory(a.document, [&](const StoryRef& s) {
            if (!all && !(s == a.selection.story)) return;
            Flat f(a.document, s);
            std::vector<std::pair<std::int32_t, ObjectPtr>> found;
            for (const Entry& e : f.entries()) for (std::size_t i = 0, k = 0; i < e.paragraph->text.size() && k < e.paragraph->objects.size(); ++i) if (e.paragraph->text[i] == kObject) {
                const ObjectPtr& o = e.paragraph->objects[k++];
                std::int32_t at = e.start + std::int32_t(i);
                if ((o->reference() || o->kind == K::dateTime) && (all || (at >= r.first && at < r.last))) found.push_back({at, o});
            }
            for (std::size_t i = found.size(); i-- > 0;) {
                auto [at, o] = found[i];
                if (!o->asset.empty()) { Object p; p.kind = K::picture; p.id = newId('o'); p.asset = o->asset; p.width = o->width; p.height = o->height; replaceObject(a.document, s, at, std::make_shared<const Object>(p)); continue; }
                Flat g2(a.document, s);
                const Entry& e = g2.entries()[g2.indexAt(at)];
                Run look = e.paragraph->runAt(at - e.start + 1);
                PropsPtr props = e.paragraph->props;
                replaceObject(a.document, s, at, nullptr);
                if (!o->cached.empty()) insertFragment(a.document, s, at, fragmentOfText(toUtf16(o->cached), look, props));
            }
        });
        a.selection = keep;
        ++a.version;
        a.selection.anchor = std::min(a.selection.anchor, a.length());
        a.selection.caret = std::min(a.selection.caret, a.length());
    });
    return Err::ok;
}

json::Value validateReferences(Host& host, const AreaPtr& area) {
    Document d;
    bool run;
    { std::lock_guard g(area->mutex); d = area->document; run = mayRun(*area); }
    json::Value list = json::Value::array();
    auto add = [&](const char* kind, const std::string& text, const StoryRef& s, std::int32_t at, const char* why) {
        static const char* frames[] = {"body", "header", "footer", "leftHeader", "leftFooter", "firstHeader", "firstFooter"};
        json::Value v = json::Value::object();
        v.set("kind", kind); v.set("text", text); v.set("story", s.note.empty() ? frames[s.frame] : "footnote"); v.set("position", at); v.set("reason", why);
        list.push(std::move(v));
    };
    eachStory(d, [&](const StoryRef& s) {
        for (const Entry& e : Flat(d, s).entries()) {
            std::int32_t at = e.start;
            const Link* last = nullptr;
            for (const Run& r : e.paragraph->runs) { if (r.link && r.link.get() != last && r.link->type == 0) { if (!run) add("method", r.link->target, s, at, "untrusted"); else if (!host.validExpression(r.link->target)) add("method", r.link->target, s, at, "unknown"); } last = r.link.get(); at += r.length; }
            for (std::size_t i = 0, k = 0; i < e.paragraph->text.size() && k < e.paragraph->objects.size(); ++i) if (e.paragraph->text[i] == kObject) {
                const Object& o = *e.paragraph->objects[k++];
                std::int32_t p = e.start + std::int32_t(i);
                if (o.kind == K::field) { auto f = host.fieldInfo(o.table, o.field); if (!f && !host.findField(o.tableName, o.fieldName).first) add("field", "[" + o.tableName + "]" + o.fieldName, s, p, "missing"); }
                if (o.kind == K::expression) { if (!run) add("expression", o.source, s, p, "untrusted"); else if (!host.validExpression(o.source)) add("expression", o.source, s, p, "invalid"); }
            }
        }
    });
    json::Value v = json::Value::object();
    v.set("ok", list.size() == 0);
    v.set("problems", std::move(list));
    return v;
}

Err followLink(Host& host, const AreaPtr& area, const Link& link, const std::string& label) {
    bool run, offscreen;
    { std::lock_guard g(area->mutex); run = mayRun(*area); offscreen = area->offscreen; }
    auto visited = [&] {
        std::lock_guard g(area->mutex);
        for (std::int32_t s = 0; s < 1; ++s) formatCharacters(area->document, area->selection.story, {0, 1 << 30}, [&](Run& r) { if (r.link && *r.link == link && !r.link->visited) { Link l = *r.link; l.visited = true; r.link = std::make_shared<const Link>(std::move(l)); } });
        ++area->version;
    };
    switch (link.type) {
        case 0:
            if (!run) return Err::untrusted;
            if (!host.cooperative()) return Err::cooperative;
            host.callMethod(link.target, {Arg{area->id}, Arg{label}, Arg{link.value}});
            return Err::ok;
        case 1: {
            std::string l = lower(trim(link.target));
            bool plain = l.rfind("http://", 0) == 0 || l.rfind("https://", 0) == 0 || l.rfind("mailto:", 0) == 0;
            if (!plain && l.find(':') == std::string::npos && !l.empty()) { visited(); host.openUrl("https://" + trim(link.target)); return Err::ok; }
            if (!plain) {                         // SEC-4
                if (l.rfind("javascript:", 0) == 0 || offscreen || !host.interactive()) return Err::untrusted;
                std::string lang = host.language();
                if (!host.confirm(std::string(tr(lang, "link.ask")) + "\n" + link.target, tr(lang, "ok"), tr(lang, "cancel"))) return Err::cancelled;
            }
            visited();
            host.openUrl(link.target);
            return Err::ok;
        }
        case 2: {
            std::string path = host.fullPath(link.target);
            if (!host.fileExists(path)) return Err::ok;                                 // a missing target does nothing
            if (!saveChanges(host, area)) return Err::cancelled;
            return openFile(host, area, path, Format::unknown, Origin::user);
        }
        default: {
            std::lock_guard g(area->mutex);
            area->selectStory({});
            for (const Entry& e : area->flat().entries()) for (const Bookmark& b : e.paragraph->bookmarks) if (sameName(b.name, link.target)) { area->select(e.start + b.first, e.start + b.first); ++area->scrolls; return Err::ok; }
            return Err::ok;
        }
    }
}

// ---- printing ------------------------------------------------------------------------------------------------------------------------------

namespace {
// Writes PDF to a file, for the destinations that are files.
class FilePrinter final : public Printer {
public:
    FilePrinter(std::function<bool(const std::uint8_t*, std::size_t)> f, const PrintSettings& s) : file_(std::move(f)), settings_(s) {}
    Err add(const LayoutPtr& l) override {
        if (!pdf_) pdf_ = std::make_unique<PdfStream>(l->document(), file_);
        PdfOptions o;
        o.first = std::max(0, settings_.first - 1);
        o.last = settings_.last < 0 ? 1 << 30 : settings_.last - 1;
        o.gray = settings_.color == 1;
        o.scale = settings_.scale / 100;
        return pdf_->add(*l, o) ? Err::ok : Err::print;
    }
    Err finish() override { return pdf_ && pdf_->finish() ? Err::ok : Err::print; }
private:
    std::function<bool(const std::uint8_t*, std::size_t)> file_;
    PrintSettings settings_;
    std::unique_ptr<PdfStream> pdf_;
};
Result<std::unique_ptr<Printer>> printerFor(Host& host, const AreaPtr& area, PrintSettings& s, const Document& d, bool dialog) {
    std::string title = jobName();
    if (title.empty()) { std::lock_guard g(area->mutex); title = !d.info.title.empty() ? d.info.title : !area->name.empty() ? area->name : "4D Write"; }
    if (s.destination != 1 && !dialog) {
        std::string path = s.path;
        if (path.empty()) {
            Format f = Format::pdf;
            if (area->offscreen || !host.interactive()) return {nullptr, Err::path};
            auto chosen = host.chooseFile(true, title + ".pdf", f);
            if (!chosen) return {nullptr, chosen.error};
            path = chosen.value;
        }
        auto file = host.openFile(host.fullPath(path));
        if (!file) return {nullptr, Err::notSaved};
        return {std::make_unique<FilePrinter>(std::move(file), s), Err::ok};
    }
    return host.openPrinter(s, d.sections[0]->page.width, d.sections[0]->page.height, title, dialog);
}
struct Printing {                                 // one job at a time for an area
    AreaPtr area;
    bool mine;
    explicit Printing(const AreaPtr& a) : area(a) { std::lock_guard g(a->mutex); mine = !a->printing; if (mine) a->printing = true; }
    ~Printing() { if (mine) { std::lock_guard g(area->mutex); area->printing = false; } }
};
}  // namespace
std::unique_ptr<Printer> filePrinter(std::function<bool(const std::uint8_t*, std::size_t)> file, const PrintSettings& s) { return std::make_unique<FilePrinter>(std::move(file), s); }

Err printArea(Host& host, const AreaPtr& area, bool references, std::int32_t copies, bool dialog) {
    Printing p(area);
    if (!p.mine) return Err::alreadyPrinting;
    if (fire(host, area, event::printing, 0)) return Err::ok;
    LayoutPtr l;
    PrintSettings s;
    Document d;
    { std::lock_guard g(area->mutex); d = area->document; s = area->print; l = area->view[docProp::references] == std::int32_t(references) ? area->layout() : nullptr; }
    if (!l) l = Layout::of(d, references);
    if (copies > 0) s.copies = copies;
    auto printer = printerFor(host, area, s, d, dialog);
    if (!printer) return printer.error;
    if (dialog) { std::lock_guard g(area->mutex); area->print = s; }
    if (Err e = printer.value->add(l); e != Err::ok) return e;
    return printer.value->finish();
}
Err printMerge(Host& host, const AreaPtr& area, std::int32_t table, bool dialog) {
    if (!host.cooperative()) return Err::cooperative;
    if (table < 1 || table > host.tableCount()) return Err::field;
    Printing p(area);
    if (!p.mine) return Err::alreadyPrinting;
    PrintSettings s;
    Document source;
    bool run;
    { std::lock_guard g(area->mutex); source = area->document; s = area->print; run = mayRun(*area); }
    std::unique_ptr<Printer> printer;
    LayoutPtr last;
    Err bad = Err::ok;
    Err e = host.eachRecord(table, [&](std::int32_t, std::int32_t) {
        if (!printer) { auto r = printerFor(host, area, s, source, dialog); if (!r) { bad = r.error; return false; } printer = std::move(r.value); }
        if (fire(host, area, event::printing, table)) return true;                    // this record is left out
        Document d = source;
        if (Err x = computeDocument(host, area, d, run, {}); x != Err::ok) { bad = x; return false; }                  // MRG-6
        last = Layout::of(d, false, last);
        bad = printer->add(last);
        return bad == Err::ok;
    });
    if (bad != Err::ok) return bad;
    if (e != Err::ok) return e;
    if (!printer) return Err::ok;                 // no records
    if (dialog) { std::lock_guard g(area->mutex); area->print = s; }
    return printer->finish();
}

}  // namespace wr
