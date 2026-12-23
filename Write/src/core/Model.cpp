#include "Model.h"
#include "Text.h"
#include <algorithm>
#include <atomic>
#include <random>

namespace wr {

std::string newId(char kind) {                    // unique across the documents of other sessions too
    static std::atomic<std::uint64_t> n{1};
    static const std::string session = [] { std::random_device r; std::string s; for (int i = 0; i < 6; ++i) s += "0123456789abcdefghijklmnopqrstuvwxyz"[r() % 36]; return s; }();
    return kind + session + "-" + std::to_string(n++);
}

const Run& Paragraph::runAt(std::int32_t at) const {
    std::int32_t end = 0;
    for (const Run& r : runs) { end += r.length; if (at <= end) return r; }
    return runs.back();
}
ObjectPtr Paragraph::objectAt(std::int32_t at) const {
    if (at < 0 || at >= length() || text[std::size_t(at)] != kObject) return nullptr;
    auto k = std::size_t(std::count(text.begin(), text.begin() + at, kObject));
    return k < objects.size() ? objects[k] : nullptr;
}
void normalize(Paragraph& p) {
    std::vector<Run> out;
    for (Run& r : p.runs) {
        if (r.length <= 0) continue;
        if (!out.empty() && out.back().sameLook(r)) out.back().length += r.length; else out.push_back(std::move(r));
    }
    if (out.empty()) { Run r = p.runs.empty() ? Run{} : p.runs.front(); r.length = 0; r.link = nullptr; r.ruby = nullptr; out.push_back(std::move(r)); }
    p.runs = std::move(out);
}
Paragraph slice(const Paragraph& p, std::int32_t from, std::int32_t to) {
    from = std::clamp(from, 0, p.length());
    to = std::clamp(to, from, p.length());
    Paragraph q;
    q.id = p.id;
    q.props = p.props;
    q.text = p.text.substr(std::size_t(from), std::size_t(to - from));
    std::int32_t at = 0;
    for (const Run& r : p.runs) {
        std::int32_t a = std::max(from, at), b = std::min(to, at + r.length);
        if (b > a) { q.runs.push_back(r); q.runs.back().length = b - a; }
        at += r.length;
    }
    if (q.runs.empty()) { q.runs.push_back(p.runAt(from)); q.runs.back().length = 0; }
    auto first = std::count(p.text.begin(), p.text.begin() + from, kObject), n = std::count(q.text.begin(), q.text.end(), kObject);
    for (auto k = first; k < first + n && std::size_t(k) < p.objects.size(); ++k) q.objects.push_back(p.objects[std::size_t(k)]);
    for (const Bookmark& b : p.bookmarks) if (b.first >= from && b.last <= to && (b.first < to || to == p.length())) q.bookmarks.push_back({b.id, b.name, b.first - from, b.last - from});
    normalize(q);
    return q;
}
void append(Paragraph& a, const Paragraph& b) {
    std::int32_t n = a.length();
    if (!b.text.empty()) {
        if (a.text.empty()) a.runs.clear();
        a.runs.insert(a.runs.end(), b.runs.begin(), b.runs.end());
    }
    a.text += b.text;
    a.objects.insert(a.objects.end(), b.objects.begin(), b.objects.end());
    for (Bookmark k : b.bookmarks) { k.first += n; k.last += n; a.bookmarks.push_back(std::move(k)); }
    normalize(a);
}
Paragraph spliced(const Paragraph& p, std::int32_t from, std::int32_t to, const Paragraph& in) {
    Paragraph q = slice(p, 0, from), tail = slice(p, to, p.length());
    append(q, in);
    append(q, tail);
    q.bookmarks.clear();                          // one that spans the place keeps both ends
    std::int32_t grow = in.length() - (to - from);
    for (Bookmark b : p.bookmarks) {
        auto move = [&](std::int32_t x) { return x <= from ? x : x >= to ? x + grow : from; };
        b.first = move(b.first); b.last = move(b.last);
        q.bookmarks.push_back(std::move(b));
    }
    for (Bookmark b : in.bookmarks) { b.first += from; b.last += from; q.bookmarks.push_back(std::move(b)); }
    return q;
}
ParagraphPtr makeParagraph(std::u16string text, PropsPtr characters, PropsPtr paragraph) {
    auto p = std::make_shared<Paragraph>();
    p->id = newId('p');
    p->runs.push_back({std::int32_t(text.size()), characters ? characters : share({}), nullptr, nullptr});
    p->text = std::move(text);
    if (paragraph) p->props = std::move(paragraph);
    return p;
}
Blocks emptyBlocks(PropsPtr paragraph, PropsPtr characters) { return {{makeParagraph(u"", std::move(characters), std::move(paragraph))}}; }

// ---- document --------------------------------------------------------------------------------------------------------

Document Document::blank() {
    Document d;
    d.settings.defaults.set(prop::font, std::string("Arial")).set(prop::size, 12.0);
    d.fonts = {"Arial"};
    auto add = [&](const char* name, bool paragraph) { Style s; s.id = paragraph ? "Normal" : "DefaultText"; s.name = name; s.paragraph = paragraph; s.reserved = true; d.styles.push_back(std::move(s)); };
    add("Normal", true);
    add("Default Text", false);
    auto s = std::make_shared<Section>();
    s->id = newId('s');
    for (Blocks& b : s->stories) b = emptyBlocks();
    d.sections.push_back(std::move(s));
    return d;
}
std::int32_t Document::fontNumber(const std::string& name) {
    for (std::size_t i = 0; i < fonts.size(); ++i) if (sameName(fonts[i], name)) return std::int32_t(i) + 1;
    fonts.push_back(name);
    return std::int32_t(fonts.size());
}
std::string Document::addAsset(AssetPtr a) { std::string h = sha256(a->bytes); assets.emplace(h, std::move(a)); return h; }
const Style* Document::style(const std::string& id) const { for (const Style& s : styles) if (s.id == id) return &s; return nullptr; }
const List* Document::list(const std::string& id) const { for (const List& l : lists) if (l.id == id) return &l; return nullptr; }
bool sameContent(const Document& a, const Document& b) {
    auto sameSettings = [](const Settings& x, const Settings& y) {
        return x.firstPage == y.firstPage && x.unit == y.unit && x.language == y.language && x.defaultTab == y.defaultTab && x.widow == y.widow && x.strictKinsoku == y.strictKinsoku &&
               x.hyphenation == y.hyphenation && x.hanging == y.hanging && x.oppositePages == y.oppositePages && x.rightFirst == y.rightFirst && x.linkColor == y.linkColor && x.visitedColor == y.visitedColor && x.pageOrder == y.pageOrder && x.defaults == y.defaults;
    };
    auto sameInfo = [](const Info& x, const Info& y) { return x.title == y.title && x.subject == y.subject && x.author == y.author && x.company == y.company && x.notes == y.notes; };
    return a.sections == b.sections && sameInfo(a.info, b.info) && a.pictures == b.pictures && a.styles == b.styles && a.lists == b.lists && sameSettings(a.settings, b.settings);
}

// ---- stories ---------------------------------------------------------------------------------------------------------

static const Object* noteObject(const Blocks& b, const std::string& id) {
    for (const Block& k : b.items) {
        if (auto* p = std::get_if<ParagraphPtr>(&k)) { for (const ObjectPtr& o : (*p)->objects) if (o->kind == Object::Kind::footnote && o->id == id) return o.get(); }
        else for (const Row& r : std::get<TablePtr>(k)->rows) for (const Cell& c : r.cells) if (auto* o = noteObject(c.content, id)) return o;
    }
    return nullptr;
}
const Blocks* storyBlocks(const Document& d, const StoryRef& r, std::int32_t section) {
    if (section < 0 || std::size_t(section) >= d.sections.size() || r.frame < 0 || r.frame >= frameCount) return nullptr;
    if (!r.note.empty()) {
        for (const SectionPtr& s : d.sections) if (auto* o = noteObject(s->stories[0], r.note)) return o->note.get();
        return nullptr;
    }
    return &d.sections[std::size_t(section)]->stories[std::size_t(r.frame)];
}
static bool setNote(Blocks& b, const std::string& id, const std::shared_ptr<const Blocks>& note) {
    if (!noteObject(b, id)) return false;
    for (Block& k : b.items) {
        if (auto* p = std::get_if<ParagraphPtr>(&k)) {
            for (std::size_t i = 0; i < (*p)->objects.size(); ++i) if ((*p)->objects[i]->id == id) {
                auto q = std::make_shared<Paragraph>(**p);
                auto o = std::make_shared<Object>(*q->objects[i]);
                o->note = note;
                q->objects[i] = std::move(o);
                k = ParagraphPtr(std::move(q));
                return true;
            }
        } else {
            auto t = std::make_shared<Table>(*std::get<TablePtr>(k));
            for (Row& r : t->rows) for (Cell& c : r.cells) if (setNote(c.content, id, note)) { k = TablePtr(std::move(t)); return true; }
        }
    }
    return false;
}
void setStoryBlocks(Document& d, const StoryRef& r, std::int32_t section, Blocks b) {
    if (!r.note.empty()) {
        auto note = std::make_shared<const Blocks>(std::move(b));
        for (SectionPtr& s : d.sections) { auto q = std::make_shared<Section>(*s); if (setNote(q->stories[0], r.note, note)) { s = std::move(q); return; } }
        return;
    }
    auto s = std::make_shared<Section>(*d.sections[std::size_t(section)]);
    s->stories[std::size_t(r.frame)] = std::move(b);
    d.sections[std::size_t(section)] = std::move(s);
}

Flat::Flat(const Document& d, const StoryRef& r) {
    if (r.frame == frameText && r.note.empty()) { for (std::size_t s = 0; s < d.sections.size(); ++s) add(d.sections[s]->stories[0], {std::int32_t(s), {}}); }
    else if (auto* b = storyBlocks(d, r, r.section)) add(*b, {r.section, {}});
    if (length_) --length_;                       // the last paragraph mark is not a position
}
Flat::Flat(const Blocks& b) { add(b, {}); if (length_) --length_; }
void Flat::add(const Blocks& b, Path at) {
    at.steps.push_back(0);
    for (std::size_t i = 0; i < b.items.size(); ++i) {
        at.steps.back() = std::int32_t(i);
        if (auto* p = std::get_if<ParagraphPtr>(&b.items[i])) { e_.push_back({*p, at, length_}); length_ += (*p)->length() + 1; continue; }
        const Table& t = *std::get<TablePtr>(b.items[i]);
        for (std::size_t r = 0; r < t.rows.size(); ++r) for (std::size_t c = 0; c < t.rows[r].cells.size(); ++c) if (!t.rows[r].cells[c].covered) {
            Path in = at;
            in.steps.push_back(std::int32_t(r));
            in.steps.push_back(std::int32_t(c));
            add(t.rows[r].cells[c].content, std::move(in));
        }
    }
}
std::size_t Flat::indexAt(std::int32_t position) const {
    auto i = std::upper_bound(e_.begin(), e_.end(), position, [](std::int32_t p, const Entry& e) { return p < e.start; });
    return i == e_.begin() ? 0 : std::size_t(i - e_.begin()) - 1;
}
std::u16string Flat::text(Range r, bool raw) const {
    r.first = std::max(0, r.first);
    r.last = std::min(length_, r.last);
    std::u16string out;
    if (r.empty()) return out;
    for (std::size_t i = indexAt(r.first); i < e_.size() && e_[i].start < r.last; ++i) {
        const Entry& e = e_[i];
        std::int32_t a = std::max(0, r.first - e.start), b = std::min(e.paragraph->length(), r.last - e.start);
        if (b > a) out.append(e.paragraph->text, std::size_t(a), std::size_t(b - a));
        if (r.last > e.start + e.paragraph->length()) out += u'\r';
    }
    if (!raw) for (char16_t& c : out) if (c == kPageBreak || c == kColumnBreak) c = kObject;
    return out;
}
void eachObject(const Document& d, const std::function<void(const ObjectPtr&, const StoryRef&, std::int32_t)>& fn) {
    auto story = [&](const StoryRef& r) {
        Flat f(d, r);
        for (const Entry& e : f.entries()) {
            std::size_t k = 0;
            for (std::int32_t i = 0; i < e.paragraph->length() && k < e.paragraph->objects.size(); ++i) if (e.paragraph->text[std::size_t(i)] == kObject) fn(e.paragraph->objects[k++], r, e.start + i);
        }
    };
    static constexpr std::int32_t headers[] = {frameFirstHeader, frameLeftHeader, frameRightHeader}, footers[] = {frameFirstFooter, frameLeftFooter, frameRightFooter};
    auto frames = [&](const std::int32_t (&list)[3]) { for (std::size_t s = 0; s < d.sections.size(); ++s) for (std::int32_t f : list) story({f, std::int32_t(s), {}}); };
    frames(headers);                              // REF-4: headers, body, footnotes, footers
    story({});
    std::vector<std::string> notes;
    for (const Entry& e : Flat(d, {}).entries()) for (const ObjectPtr& o : e.paragraph->objects) if (o->kind == Object::Kind::footnote) notes.push_back(o->id);
    for (const std::string& n : notes) story({frameText, 0, n});
    frames(footers);
}

}  // namespace wr
