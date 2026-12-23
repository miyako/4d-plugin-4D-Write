#include "Area.h"
#include "core/Text.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

namespace wr {

namespace event {
bool original(int e) { return e >= key && e <= timer && e != 6; }
bool known(int e) { return original(e) || (e >= selectionChange && e <= composition); }
}
bool AreaOptions::valid(int p, std::int32_t v) {
    switch (p) {
        case areaProp::minWidth: case areaProp::minHeight: return v >= 0 && v <= 32767;
        case areaProp::zoom: return v >= 25 && v <= 800;
        case areaProp::timer: return v >= 1;
        case areaProp::language: return v >= 0 && v <= 5;
        case areaProp::appearance: case areaProp::trust: return v >= 0 && v <= 2;
        case areaProp::saveFormat: case areaProp::previewFormat: return v >= 0 && v <= 3;
        case areaProp::autosave: return v >= 0;
        default: return v == 0 || v == 1;
    }
}
std::array<std::int32_t, docProp::count> Area::defaultView() {
    std::array<std::int32_t, docProp::count> v{};
    for (int p : {docProp::rulers, docProp::frames, docProp::headers, docProp::footers, docProp::pictures, docProp::hScroll, docProp::vScroll, docProp::statusBar, docProp::menuBar, docProp::standardBar, docProp::formatBar, docProp::styleBar, docProp::areaFrame, docProp::firstHeaderView, docProp::firstFooterView}) v[std::size_t(p)] = 1;
    return v;
}
static double now() {                             // local time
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
void Area::reset() {
    Document d = Document::blank();
    d.info.created = d.info.modified = now();
    replaceDocument(std::move(d));
    path.clear();
    format = Format::native;
    origin = Origin::code;
}
void Area::replaceDocument(Document d) {
    document = std::move(d);
    ++version;
    selection = {};
    carets_.clear();
    typing.reset();
    forgetSteps();
    nesting_ = 0;
    open_.reset();
    clearLayout();
    allowed = false;
    options.set(areaProp::modified, 0);
    ++scrolls;
}

// ---- undo -------------------------------------------------------------------------------------------------------------------------

// What a step keeps alive that the document no longer uses. Paragraphs are shared, so most of it is nothing.
static std::size_t costOf(const Document& old, const Document& now) {
    std::size_t n = 1024;
    auto blocks = [&](const Blocks& a, const Blocks& b) {
        std::size_t i = 0, j = a.items.size(), k = b.items.size();
        while (i < j && i < k && a.items[i] == b.items[i]) ++i;
        while (j > i && k > i && a.items[j - 1] == b.items[k - 1]) { --j; --k; }
        for (std::size_t x = i; x < j; ++x) {
            if (auto* p = std::get_if<ParagraphPtr>(&a.items[x])) n += 256 + (*p)->text.size() * 2 + (*p)->runs.size() * 64;
            else for (const Row& r : std::get<TablePtr>(a.items[x])->rows) n += r.cells.size() * 512;
        }
    };
    static const Blocks none;
    for (std::size_t s = 0; s < old.sections.size(); ++s) {
        if (s < now.sections.size() && old.sections[s] == now.sections[s]) continue;
        for (std::size_t f = 0; f < std::size_t(frameCount); ++f) { const Blocks& a = old.sections[s]->stories[f]; n += a.items.size() * sizeof(Block); blocks(a, s < now.sections.size() ? now.sections[s]->stories[f] : none); }
    }
    for (const auto& [h, a] : old.assets) if (!now.assets.count(h)) n += a->bytes.size();
    return n;
}
void Area::push(Step s) {
    redo_.clear();
    if (!options.get(areaProp::allowUndo)) { undo_.clear(); undoBytes_ = 0; group_ = 0; return; }
    if (s.group && s.group == group_ && !undo_.empty()) return;                          // joins the step before it
    group_ = s.group;
    s.cost = costOf(s.document, document);
    undoBytes_ += s.cost;
    undo_.push_back(std::move(s));
    while (undo_.size() > 100 && (undo_.size() > 1000 || undoBytes_ > (std::size_t(256) << 20))) { undoBytes_ -= undo_.front().cost; undo_.erase(undo_.begin()); }
}
bool Area::change(const char* label, const std::function<void()>& fn, std::int32_t group) {
    Step before = snapshot(label, group);
    try { fn(); }
    catch (...) { document = std::move(before.document); selection = before.selection; ++version; throw; }
    if (sameContent(before.document, document)) { document = std::move(before.document); return false; }
    ++version;
    options.set(areaProp::modified, 1);
    if (!nesting_) push(std::move(before));
    return true;
}
void Area::endGroup(const char* label) {
    if (!nesting_ || --nesting_) return;
    Step s = std::move(*open_);
    open_.reset();
    if (sameContent(s.document, document)) return;
    s.label = label;
    push(std::move(s));
}
void Area::cancelGroup() {
    if (!nesting_ || --nesting_) return;
    if (!sameContent(open_->document, document)) { document = std::move(open_->document); selection = open_->selection; ++version; }
    open_.reset();
}
void Area::go(std::vector<Step>& from, std::vector<Step>& to) {
    Step s = std::move(from.back());
    from.pop_back();
    Step other = snapshot(s.label.c_str(), 0);
    other.cost = s.cost;
    Info keep = document.info;                    // information about the document is not undone
    document = std::move(s.document);
    document.info = std::move(keep);
    document.settings.locked = other.document.settings.locked;
    selection = s.selection;
    typing.reset();
    group_ = 0;
    ++version;
    options.set(areaProp::modified, 1);
    to.push_back(std::move(other));
    undoBytes_ = 0;
    for (const Step& u : undo_) undoBytes_ += u.cost;
}
bool Area::undo() { if (undo_.empty()) return false; go(undo_, redo_); return true; }
bool Area::redo() { if (redo_.empty()) return false; go(redo_, undo_); return true; }

// ---- text and selection -------------------------------------------------------------------------------------------------------

const Flat& Area::flat() {
    if (flatVersion_ != version || !(flatStory_ == selection.story)) { flat_ = Flat(document, selection.story); flatVersion_ = version; flatStory_ = selection.story; }
    return flat_;
}
void Area::select(std::int32_t a, std::int32_t c, bool lineEnd) {
    std::int32_t n = length();
    a = std::clamp(a, 0, n);
    c = std::clamp(c, 0, n);
    Range r = snapped(flat(), {std::min(a, c), std::max(a, c)});
    if (a == c) r.last = r.first;
    Selection s{selection.story, a <= c ? r.first : r.last, a <= c ? r.last : r.first, lineEnd, {}};
    if (s == selection) return;
    selection = std::move(s);
    typing.reset();
    endTyping();
}
void Area::selectStory(const StoryRef& s) {
    if (s == selection.story) return;
    carets_[selection.story.frame] = selection;
    auto i = carets_.find(s.frame);
    Selection to;
    if (i != carets_.end() && i->second.story == s) to = i->second;
    to.story = s;
    to.picture.clear();
    selection = to;
    std::int32_t n = length();
    selection.anchor = std::min(selection.anchor, n);
    selection.caret = std::min(selection.caret, n);
    typing.reset();
    endTyping();
}
void Area::afterEdit(std::int32_t caret) {
    ++version;                                    // what is cached is old
    selection.anchor = selection.caret = std::clamp(caret, 0, length());
    selection.lineEnd = false;
    selection.picture.clear();
}
Run Area::look() {
    if (typing) return *typing;
    const Flat& f = flat();
    std::int32_t at = selection.range().first;
    const Entry& e = f.entries()[f.indexAt(at)];
    Run r = e.paragraph->runAt(at - e.start);
    if (!selection.empty() && at - e.start < e.paragraph->length()) r = e.paragraph->runAt(at - e.start + 1);         // what replaces text looks like it
    // Typing at either end of a link or a reading is outside it.
    std::int32_t in = at - e.start, k = 0;
    if (r.link || r.ruby) {
        bool inside = false;
        for (const Run& x : e.paragraph->runs) { if (in > k && in < k + x.length && x.link == r.link && x.ruby == r.ruby) inside = true; k += x.length; }
        if (!inside) { r.link = nullptr; r.ruby = nullptr; }
    }
    return r;
}
ObjectPtr Area::selectedObject() {
    Range r = range();
    if (r.length() != 1) return nullptr;
    const Entry& e = flat().entries()[flat().indexAt(r.first)];
    return r.first - e.start < e.paragraph->length() ? e.paragraph->objectAt(r.first - e.start) : nullptr;
}

void Area::removeSelection() {
    if (selection.empty()) return;
    Range r = range();
    eraseRange(document, selection.story, r);
    afterEdit(r.first);
}
void Area::insertText(const std::u16string& t) {
    Run l = look();
    removeSelection();
    const Entry& e = flat().entries()[flat().indexAt(selection.caret)];
    afterEdit(insertFragment(document, selection.story, selection.caret, fragmentOfText(t, l, e.paragraph->props)));
    typing.reset();
}
void Area::insertPieces(Fragment f) {
    removeSelection();
    afterEdit(insertFragment(document, selection.story, selection.caret, std::move(f)));
}
void Area::insert(Object o) {
    Run l = look();
    removeSelection();
    afterEdit(insertObject(document, selection.story, selection.caret, std::move(o), &l));
}
void Area::backspace(bool forward) { eraseTo(nextCluster(flat(), selection.caret, !forward)); }
void Area::eraseTo(std::int32_t to) {
    if (!selection.empty()) return removeSelection();
    std::int32_t at = selection.caret;
    if (to == at) return;
    eraseRange(document, selection.story, {std::min(at, to), std::max(at, to)});
    afterEdit(std::min(at, to));
}
std::int32_t Area::wordStop(std::int32_t at, bool forward, bool ends) {
    const Flat& f = flat();
    const Entry& e = f.entries()[f.indexAt(at)];
    std::int32_t n = e.paragraph->length(), in = at - e.start;
    if (!forward && in == 0) return std::max(0, at - 1);
    if (forward && in == n) return std::min(f.length(), at + 1);
    auto letter = [&](std::int32_t i) { return i >= 0 && i < n && wordCharacter(e.paragraph->text[std::size_t(i)]); };
    std::int32_t to = forward ? n : 0;
    for (std::int32_t b : textBreaks().words(e.paragraph->text, languageTagOf(document.settings.language))) {
        if (!forward) { if (b < in && letter(b)) to = b; }
        else if (b > in && (ends ? letter(b - 1) : letter(b))) return e.start + b;
    }
    return e.start + to;
}
void Area::setCharacters(const std::function<void(Props&)>& fn) {
    auto apply = [&](Run& r) { Props p = *r.props; fn(p); r.props = share(std::move(p)); };
    const Entry& e = flat().entries()[flat().indexAt(selection.caret)];
    if (selection.empty() && !e.paragraph->text.empty()) { Run r = look(); apply(r); typing = r; return; }
    formatCharacters(document, selection.story, range(), apply);
    ++version;
}
void Area::setParagraphs(const std::function<void(Props&)>& fn) {
    formatParagraphs(document, selection.story, range(), [&](Paragraph& p) { Props q = *p.props; fn(q); p.props = share(std::move(q)); });
    ++version;
}
PagePicture* Area::pagePicture(std::int32_t n) { return n >= 1 && std::size_t(n) <= document.pictures.size() ? &document.pictures[std::size_t(n - 1)] : nullptr; }
std::int32_t Area::selectedPicture() const {
    if (!selection.picture.empty()) for (std::size_t i = 0; i < document.pictures.size(); ++i) if (document.pictures[i].id == selection.picture) return std::int32_t(i) + 1;
    return 0;
}

double Area::unit() const { static const double u[] = {72 / 2.54, 72, 1, 72 / 25.4, 1}; return u[std::clamp(document.settings.unit, 0, 4)]; }
LayoutPtr Area::layout() {
    bool references = view[docProp::references] != 0;
    if (layout_ && laid_ == version && laidReferences_ == references) return layout_;
    layout_ = Layout::of(document, references, laidReferences_ == references ? layout_ : nullptr);
    laid_ = version;
    laidReferences_ = references;
    return layout_;
}

// ---- registry -------------------------------------------------------------------------------------------------------------------

Registry& Registry::shared() { static Registry* r = new Registry; return *r; }              // lives until 4D quits, whatever is destroyed first
AreaPtr Registry::create(bool offscreen) {
    std::lock_guard g(mutex_);
    auto a = std::make_shared<Area>(next_++, offscreen);
    a->options = defaults_;
    a->options.onEvent.clear();                   // these are looked up when needed: area 0 may change them later
    a->options.onCommand.clear();
    a->view[docProp::menuBar] = defaults_.pack[0]; a->view[docProp::rulers] = defaults_.pack[1]; a->view[docProp::areaFrame] = defaults_.pack[2]; a->view[docProp::viewMode] = 1 - defaults_.pack[3];
    a->reset();
    areas_[a->id] = a;
    return a;
}
AreaPtr Registry::get(AreaId id) { std::lock_guard g(mutex_); auto i = areas_.find(id); return i == areas_.end() ? nullptr : i->second; }
bool Registry::remove(AreaId id) {
    AreaPtr a;
    { std::lock_guard g(mutex_); auto i = areas_.find(id); if (i == areas_.end()) return false; a = std::move(i->second); areas_.erase(i); }
    std::lock_guard g(a->mutex);
    a->closed = true;
    return true;
}
std::vector<AreaPtr> Registry::all() { std::lock_guard g(mutex_); std::vector<AreaPtr> v; for (auto& [i, a] : areas_) v.push_back(a); return v; }
AreaOptions Registry::defaults() { std::lock_guard g(mutex_); return defaults_; }
void Registry::setDefaults(const std::function<void(AreaOptions&)>& fn) { std::lock_guard g(mutex_); fn(defaults_); }

}  // namespace wr
