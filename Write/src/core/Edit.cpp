#include "Edit.h"
#include <algorithm>

namespace wr {

// ---- characters and words ------------------------------------------------------------------------------------------------

static bool in(char32_t c, std::initializer_list<std::pair<char32_t, char32_t>> r) { for (auto& x : r) if (c >= x.first && c <= x.second) return true; return false; }
static bool extends(char32_t c) {
    return in(c, {{0x300, 0x36F}, {0x483, 0x489}, {0x591, 0x5C7}, {0x610, 0x61A}, {0x64B, 0x65F}, {0x6D6, 0x6ED}, {0x93A, 0x94F}, {0xE31, 0xE31}, {0xE34, 0xE3A}, {0xE47, 0xE4E}, {0x1AB0, 0x1AFF},
                  {0x1DC0, 0x1DFF}, {0x200D, 0x200D}, {0x20D0, 0x20FF}, {0x3099, 0x309A}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F}, {0x1F3FB, 0x1F3FF}, {0xE0020, 0xE007F}, {0xE0100, 0xE01EF}});
}
static char32_t codeAt(const std::u16string& s, std::size_t i, int& n) {
    char16_t c = s[i];
    n = 1;
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) { n = 2; return 0x10000 + ((char32_t(c) - 0xD800) << 10) + (s[i + 1] - 0xDC00); }
    return c;
}
bool wordCharacter(char32_t c) {
    if (c < 0x80) return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '\'';
    return !in(c, {{0x80, 0xBF}, {0xD7, 0xD7}, {0xF7, 0xF7}, {0x2000, 0x2BFF}, {0x3000, 0x3004}, {0x3008, 0x3020}, {0x30FB, 0x30FB}, {0xFE10, 0xFE1F}, {0xFE30, 0xFE6F}, {0xFF00, 0xFF0F}, {0xFF1A, 0xFF20}, {0xFF3B, 0xFF40}, {0xFF5B, 0xFF65}, {0xFFE0, 0xFFFF}});
}
std::vector<std::int32_t> TextBreaks::graphemes(const std::u16string& s) {
    std::vector<std::int32_t> v{0};
    char32_t last = 0;
    int flags = 0;
    for (std::size_t i = 0; i < s.size();) {
        int n;
        char32_t c = codeAt(s, i, n);
        bool flag = c >= 0x1F1E6 && c <= 0x1F1FF;
        bool joined = extends(c) || last == 0x200D || (flag && flags % 2 == 1);
        if (i && !joined) v.push_back(std::int32_t(i));
        flags = flag ? flags + 1 : 0;
        last = c;
        i += std::size_t(n);
    }
    if (!s.empty()) v.push_back(std::int32_t(s.size()));
    return v;
}
std::vector<std::int32_t> TextBreaks::words(const std::u16string& s, const std::string&) {
    std::vector<std::int32_t> v{0};
    int before = -1;
    for (std::size_t i = 0; i < s.size();) {
        int n;
        char32_t c = codeAt(s, i, n);
        int kind = wordCharacter(c) || extends(c) ? 1 : c == ' ' ? 2 : 3;
        if (i && (kind != before || kind == 3)) v.push_back(std::int32_t(i));
        before = kind;
        i += std::size_t(n);
    }
    if (!s.empty()) v.push_back(std::int32_t(s.size()));
    return v;
}
static TextBreaks*& breaks() { static TextBreaks plain; static TextBreaks* now = &plain; return now; }
void setTextBreaks(TextBreaks* b) { breaks() = b; }
TextBreaks& textBreaks() { return *breaks(); }
static bool plainAt(const std::u16string& s, std::int32_t i) { return i <= 0 || std::size_t(i) >= s.size() || (s[std::size_t(i)] < 0x300 && s[std::size_t(i) - 1] < 0x300); }
std::int32_t clusterStart(const std::u16string& s, std::int32_t i) {
    if (plainAt(s, i)) return std::clamp(i, 0, std::int32_t(s.size()));
    auto g = textBreaks().graphemes(s);
    auto k = std::upper_bound(g.begin(), g.end(), i);
    return k == g.begin() ? 0 : *(k - 1);
}
std::int32_t clusterEnd(const std::u16string& s, std::int32_t i) {
    if (plainAt(s, i)) return std::clamp(i, 0, std::int32_t(s.size()));
    auto g = textBreaks().graphemes(s);
    auto k = std::lower_bound(g.begin(), g.end(), i);
    return k == g.end() ? std::int32_t(s.size()) : *k;
}
Range snapped(const Flat& f, Range r) {
    if (f.entries().empty()) return {};
    r.first = std::clamp(r.first, 0, f.length());
    r.last = std::clamp(r.last, r.first, f.length());
    bool caret = r.first == r.last;
    const Entry &a = f.entries()[f.indexAt(r.first)], &b = f.entries()[f.indexAt(r.last)];
    r.first = a.start + clusterStart(a.paragraph->text, r.first - a.start);
    r.last = caret ? r.first : b.start + clusterEnd(b.paragraph->text, r.last - b.start);
    return r;
}
std::int32_t nextCluster(const Flat& f, std::int32_t at, bool back) {
    if (back ? at <= 0 : at >= f.length()) return std::clamp(at, 0, f.length());
    const Entry& e = f.entries()[f.indexAt(at)];
    std::int32_t k = at - e.start;
    if (back) return k == 0 ? at - 1 : e.start + clusterStart(e.paragraph->text, k - 1);
    return k >= e.paragraph->length() ? at + 1 : e.start + clusterEnd(e.paragraph->text, k + 1);
}

// ---- containers -------------------------------------------------------------------------------------------------------------

static std::int32_t sizeOf(const Block& b) {
    if (auto* p = std::get_if<ParagraphPtr>(&b)) return (*p)->length() + 1;
    std::int32_t n = 0;
    for (const Row& r : std::get<TablePtr>(b)->rows) for (const Cell& c : r.cells) if (!c.covered) for (const Block& k : c.content.items) n += sizeOf(k);
    return n;
}
static std::int32_t sizeOf(const Blocks& b) { std::int32_t n = 0; for (const Block& k : b.items) n += sizeOf(k); return n; }
static const Paragraph& paragraphOf(const Block& b) { return *std::get<ParagraphPtr>(b); }
static bool isParagraph(const Block& b) { return b.index() == 0; }
static void close(Blocks& b) { if (b.items.empty() || !isParagraph(b.items.back())) b.items.push_back(makeParagraph(u"")); }      // a table never ends a story
static Paragraph joined(const Paragraph& a, const Paragraph& b) {
    Paragraph q = a;
    if (a.text.empty()) { q = b; q.id = a.id; } else append(q, b);
    return q;
}
// Calls fn with the container that a path's last step is in; copies everything above it.
static void inContainer(Blocks& b, const std::vector<std::int32_t>& steps, std::size_t at, const std::function<void(Blocks&, std::int32_t)>& fn) {
    if (at + 1 == steps.size()) { fn(b, steps[at]); return; }
    Block& k = b.items[std::size_t(steps[at])];
    auto t = std::make_shared<Table>(*std::get<TablePtr>(k));
    inContainer(t->rows[std::size_t(steps[at + 1])].cells[std::size_t(steps[at + 2])].content, steps, at + 3, fn);
    k = TablePtr(std::move(t));
}
static void inStory(Document& d, const StoryRef& r, const Path& p, const std::function<void(Blocks&, std::int32_t)>& fn) {
    Blocks b = *storyBlocks(d, r, p.section);
    inContainer(b, p.steps, 0, fn);
    setStoryBlocks(d, r, p.section, std::move(b));
}

// Removes [a, e) of a container, paragraph marks counted. True: its last mark was in the range.
static bool eraseIn(Blocks& b, std::int32_t a, std::int32_t e) {
    std::vector<Block> out;
    std::int32_t s = 0;
    int pending = -1;                             // a paragraph that lost its mark
    for (const Block& k : b.items) {
        std::int32_t z = sizeOf(k), lo = std::max(a, s) - s, hi = std::min(e, s + z) - s;
        s += z;
        if (isParagraph(k)) {
            const Paragraph& p = paragraphOf(k);
            bool cut = hi > lo, lost = cut && hi > p.length();
            Block now = k;
            if (cut) { Paragraph q = spliced(p, lo, std::min(hi, p.length()), slice(p, 0, 0)); now = std::make_shared<const Paragraph>(std::move(q)); }
            if (pending >= 0) out[std::size_t(pending)] = std::make_shared<const Paragraph>(joined(paragraphOf(out[std::size_t(pending)]), paragraphOf(now)));
            else out.push_back(std::move(now));
            pending = lost ? int(out.size()) - 1 : -1;
            continue;
        }
        if (hi <= lo) { out.push_back(k); pending = -1; continue; }
        if (lo == 0 && hi == z && (a < s - z || e > s)) continue;                   // the table and something beside it
        auto t = std::make_shared<Table>(*std::get<TablePtr>(k));
        std::int32_t at = 0;
        for (Row& r : t->rows) for (Cell& c : r.cells) if (!c.covered) {
            std::int32_t n = sizeOf(c.content);
            std::int32_t x = std::max(lo - at, 0), y = std::min(hi - at, n);
            if (y > x) eraseIn(c.content, x, y);
            at += n;
        }
        out.push_back(TablePtr(std::move(t)));
        pending = -1;
    }
    b.items = std::move(out);
    close(b);
    return pending >= 0;
}
void eraseRange(Document& d, const StoryRef& r, Range x) {
    if (x.empty()) return;
    if (r.frame != frameText || !r.note.empty()) {
        Blocks b = *storyBlocks(d, r, r.section);
        eraseIn(b, x.first, x.last);
        setStoryBlocks(d, r, r.section, std::move(b));
        return;
    }
    std::vector<SectionPtr> out;
    std::int32_t at = 0;
    bool join = false;
    for (const SectionPtr& s : d.sections) {
        std::int32_t n = sizeOf(s->stories[0]), a = std::max(0, x.first - at), e = std::min(n, x.last - at);
        at += n;
        if (e <= a && !join) { out.push_back(s); continue; }
        auto q = std::make_shared<Section>(*s);
        bool lost = e > a && eraseIn(q->stories[0], a, e);
        if (join) {                               // the section before goes on
            auto p = std::make_shared<Section>(*out.back());
            auto &u = p->stories[0].items, &v = q->stories[0].items;
            std::size_t from = 0;
            if (isParagraph(v[0])) { u.back() = std::make_shared<const Paragraph>(joined(paragraphOf(u.back()), paragraphOf(v[0]))); from = 1; }
            u.insert(u.end(), v.begin() + std::ptrdiff_t(from), v.end());
            out.back() = std::move(p);
        } else out.push_back(std::move(q));
        join = lost && at < x.last + 1 && &s != &d.sections.back();
    }
    d.sections = std::move(out);
}

// ---- fragments ----------------------------------------------------------------------------------------------------------------

Fragment fragmentOfText(std::u16string_view t, const Run& look, PropsPtr paragraph) {
    Fragment f;
    std::u16string line;
    auto end = [&] { f.items.push_back(makeParagraph(std::exchange(line, {}), look.props, paragraph)); };
    for (std::size_t i = 0; i < t.size(); ++i) {
        char16_t c = t[i];
        if (c == u'\r') { if (i + 1 < t.size() && t[i + 1] == u'\n') ++i; end(); }
        else if (c == 0x2029) end();
        else if (c == 0x2028 || c == 0x0B) line += kLineBreak;
        else if (c == kObject || (c < 0x20 && c != u'\t' && c != kLineBreak && c != kPageBreak && c != kColumnBreak)) continue;
        else line += c;
    }
    end();
    if (f.items.size() == 1 && (look.link || look.ruby) && !paragraphOf(f.items[0]).text.empty()) {
        Paragraph p = paragraphOf(f.items[0]);
        p.runs[0].link = look.link;
        f.items[0] = std::make_shared<const Paragraph>(std::move(p));
    }
    return f;
}
void renewIds(Blocks& b) {
    for (Block& k : b.items) {
        if (isParagraph(k)) {
            Paragraph p = paragraphOf(k);
            p.id = newId('p');
            for (Bookmark& m : p.bookmarks) m.id = newId('b');
            for (ObjectPtr& o : p.objects) { Object q = *o; q.id = newId('o'); if (q.note) { Blocks n = *q.note; renewIds(n); q.note = std::make_shared<const Blocks>(std::move(n)); } o = std::make_shared<const Object>(std::move(q)); }
            k = std::make_shared<const Paragraph>(std::move(p));
        } else {
            Table t = *std::get<TablePtr>(k);
            t.id = newId('t');
            for (Row& r : t.rows) { r.id = newId('r'); for (Cell& c : r.cells) { c.id = newId('c'); renewIds(c.content); } }
            k = std::make_shared<const Table>(std::move(t));
        }
    }
}
// The part [a, e) of a container. A range inside one cell gives that cell's content.
static void copyIn(const Blocks& b, std::int32_t a, std::int32_t e, Fragment& out, bool& open) {
    std::int32_t s = 0;
    for (const Block& k : b.items) {
        std::int32_t z = sizeOf(k), lo = std::max(a, s) - s, hi = std::min(e, s + z) - s;
        bool before = a < s, after = e > s + z;
        s += z;
        if (hi < lo || (hi == lo && !(open && hi == 0 && e == s - z))) continue;
        if (isParagraph(k)) { out.items.push_back(std::make_shared<const Paragraph>(slice(paragraphOf(k), lo, std::min(hi, paragraphOf(k).length())))); open = hi > paragraphOf(k).length(); continue; }
        const Table& t = *std::get<TablePtr>(k);
        std::int32_t at = 0;
        if (!before && !after) for (const Row& r : t.rows) for (const Cell& c : r.cells) if (!c.covered) {
            std::int32_t n = sizeOf(c.content);
            if (lo >= at && hi <= at + n) { copyIn(c.content, lo - at, std::min(hi, at + n - 1) - at, out, open); return; }
            at += n;
        }
        Table q = t;                              // the rows that the range touches
        q.rows.clear();
        at = 0;
        for (const Row& r : t.rows) { std::int32_t n = 0; for (const Cell& c : r.cells) if (!c.covered) n += sizeOf(c.content); if (hi > at && lo < at + n) q.rows.push_back(r); at += n; }
        tidy(q);
        out.items.push_back(std::make_shared<const Table>(std::move(q)));
        open = true;
    }
}
Fragment copyRange(const Document& d, const StoryRef& r, Range x) {
    Fragment f;
    bool open = false;
    if (r.frame == frameText && r.note.empty()) {
        std::int32_t at = 0;
        for (const SectionPtr& s : d.sections) { std::int32_t n = sizeOf(s->stories[0]); if (x.last >= at && x.first < at + n) copyIn(s->stories[0], x.first - at, x.last - at, f, open); at += n; }
    } else if (auto* b = storyBlocks(d, r, r.section)) copyIn(*b, x.first, x.last, f, open);
    if (open || f.items.empty() || !isParagraph(f.items.back())) f.items.push_back(makeParagraph(u""));
    return f;
}
std::int32_t insertFragment(Document& d, const StoryRef& r, std::int32_t at, Fragment f) {
    if (f.items.empty()) return at;
    Flat flat(d, r);
    const Entry e = flat.entries()[flat.indexAt(at)];
    std::int32_t k = std::min(at - e.start, e.paragraph->length()), grown = sizeOf(f) - 1;
    renewIds(f);
    if (f.items.size() == 1) {
        Paragraph q = spliced(*e.paragraph, k, k, paragraphOf(f.items[0]));
        if (e.paragraph->text.empty() && paragraphOf(f.items[0]).text.empty()) q.runs = paragraphOf(f.items[0]).runs;
        updateParagraph(d, r, e.path, std::make_shared<const Paragraph>(std::move(q)));
        return at + grown;
    }
    inStory(d, r, e.path, [&](Blocks& b, std::int32_t i) {
        const Paragraph p = paragraphOf(b.items[std::size_t(i)]);
        Paragraph head = slice(p, 0, k), tail = slice(p, k, p.length());
        tail.id = newId('p');
        std::vector<Block> v;
        std::size_t from = 0, to = f.items.size();
        if (isParagraph(f.items[0])) {
            Paragraph q = paragraphOf(f.items[0]);
            if (!head.text.empty()) { append(head, q); q = std::move(head); }
            q.id = p.id;
            v.push_back(std::make_shared<const Paragraph>(std::move(q)));
            from = 1;
        } else if (!head.text.empty()) { v.push_back(std::make_shared<const Paragraph>(std::move(head))); ++grown; }
        Paragraph last = paragraphOf(f.items.back());
        --to;
        for (std::size_t n = from; n < to; ++n) v.push_back(std::move(f.items[n]));
        last.props = p.props;
        last.id = tail.id;
        append(last, tail);
        v.push_back(std::make_shared<const Paragraph>(std::move(last)));
        b.items.erase(b.items.begin() + i);
        b.items.insert(b.items.begin() + i, v.begin(), v.end());
    });
    return at + grown;
}
std::int32_t insertObject(Document& d, const StoryRef& r, std::int32_t at, Object o, const Run* look) {
    Flat f(d, r);
    const Entry& e = f.entries()[f.indexAt(at)];
    Run run = look ? *look : e.paragraph->runAt(at - e.start);
    run.length = 1;
    run.link = nullptr;
    run.ruby = nullptr;
    if (o.id.empty()) o.id = newId('o');
    Paragraph p;
    p.text = std::u16string(1, kObject);
    p.runs = {run};
    p.objects = {std::make_shared<const Object>(std::move(o))};
    updateParagraph(d, r, e.path, std::make_shared<const Paragraph>(spliced(*e.paragraph, at - e.start, at - e.start, p)));
    return at + 1;
}
void replaceObject(Document& d, const StoryRef& r, std::int32_t at, ObjectPtr o) {
    Flat f(d, r);
    const Entry& e = f.entries()[f.indexAt(at)];
    if (!e.paragraph->objectAt(at - e.start)) return;
    if (!o) { eraseRange(d, r, {at, at + 1}); return; }
    Paragraph p = *e.paragraph;
    p.objects[std::size_t(std::count(p.text.begin(), p.text.begin() + (at - e.start), kObject))] = std::move(o);
    updateParagraph(d, r, e.path, std::make_shared<const Paragraph>(std::move(p)));
}

// ---- formatting ---------------------------------------------------------------------------------------------------------------

void updateParagraph(Document& d, const StoryRef& r, const Path& p, ParagraphPtr q) { inStory(d, r, p, [&](Blocks& b, std::int32_t i) { b.items[std::size_t(i)] = std::move(q); }); }

// Many paragraphs at once: one walk, so that Select all and a font take linear time.
static void eachParagraph(Blocks& b, std::int32_t& at, Range x, const std::function<ParagraphPtr(const ParagraphPtr&, std::int32_t start)>& fn) {
    for (Block& k : b.items) {
        std::int32_t z = sizeOf(k);
        if (at > x.last || at + z <= x.first) { at += z; continue; }
        if (isParagraph(k)) { k = fn(std::get<ParagraphPtr>(k), at); at += z; continue; }
        auto t = std::make_shared<Table>(*std::get<TablePtr>(k));
        for (Row& r : t->rows) for (Cell& c : r.cells) if (!c.covered) eachParagraph(c.content, at, x, fn);
        k = TablePtr(std::move(t));
    }
}
static void eachParagraph(Document& d, const StoryRef& r, Range x, const std::function<ParagraphPtr(const ParagraphPtr&, std::int32_t)>& fn) {
    std::int32_t at = 0;
    if (r.frame != frameText || !r.note.empty()) { Blocks b = *storyBlocks(d, r, r.section); eachParagraph(b, at, x, fn); setStoryBlocks(d, r, r.section, std::move(b)); return; }
    for (SectionPtr& s : d.sections) {
        std::int32_t n = sizeOf(s->stories[0]);
        if (at > x.last || at + n <= x.first) { at += n; continue; }
        auto q = std::make_shared<Section>(*s);
        eachParagraph(q->stories[0], at, x, fn);
        s = std::move(q);
    }
}
void formatCharacters(Document& d, const StoryRef& r, Range x, const std::function<void(Run&)>& fn) {
    eachParagraph(d, r, x, [&](const ParagraphPtr& p, std::int32_t start) -> ParagraphPtr {
        std::int32_t a = std::max(0, x.first - start), b = std::min(p->length(), x.last - start);
        if (b < a || (a == b && !p->text.empty())) return p;
        Paragraph q = *p;
        if (p->text.empty()) { fn(q.runs[0]); return std::make_shared<const Paragraph>(std::move(q)); }
        q.runs.clear();
        std::int32_t at = 0;
        for (const Run& run : p->runs) {
            std::int32_t cuts[] = {at, std::clamp(a, at, at + run.length), std::clamp(b, at, at + run.length), at + run.length};
            for (int k = 0; k < 3; ++k) if (cuts[k + 1] > cuts[k]) { Run piece = run; piece.length = cuts[k + 1] - cuts[k]; if (k == 1) fn(piece); q.runs.push_back(std::move(piece)); }
            at += run.length;
        }
        normalize(q);
        return std::make_shared<const Paragraph>(std::move(q));
    });
}
void formatParagraphs(Document& d, const StoryRef& r, Range x, const std::function<void(Paragraph&)>& fn) {
    Range y = x;
    if (y.last > y.first) --y.last;               // a selection that ends after a paragraph mark leaves the next paragraph out
    eachParagraph(d, r, y, [&](const ParagraphPtr& p, std::int32_t) { Paragraph q = *p; fn(q); return std::make_shared<const Paragraph>(std::move(q)); });
}
Props effective(const Document& d, const Paragraph& p, const Run* r) {
    Props out = d.settings.defaults;
    out.merge(*p.props);
    if (r) out.merge(*r->props);
    return out;
}
std::int32_t sectionAt(const Document& d, const StoryRef& r, std::int32_t at) {
    if (r.frame != frameText) return r.section;
    if (!r.note.empty()) return 0;
    for (std::size_t s = 0; s < d.sections.size(); ++s) { at -= sizeOf(d.sections[s]->stories[0]); if (at < 0) return std::int32_t(s); }
    return std::int32_t(d.sections.size()) - 1;
}
Section& mutableSection(Document& d, std::int32_t i) {
    auto s = std::make_shared<Section>(*d.sections[std::size_t(i)]);
    Section& r = *s;
    d.sections[std::size_t(i)] = std::move(s);
    return r;
}
void insertSection(Document& d, std::int32_t at, std::int32_t kind) {
    Flat f(d, {});
    const Entry e = f.entries()[f.indexAt(at)];
    if (e.path.steps.size() != 1) return;         // not inside a table
    auto a = std::make_shared<Section>(*d.sections[std::size_t(e.path.section)]), b = std::make_shared<Section>(*a);
    auto i = std::ptrdiff_t(e.path.steps[0]);
    Paragraph head = slice(*e.paragraph, 0, at - e.start), tail = slice(*e.paragraph, at - e.start, e.paragraph->length());
    tail.id = newId('p');
    a->stories[0].items.erase(a->stories[0].items.begin() + i, a->stories[0].items.end());
    a->stories[0].items.push_back(std::make_shared<const Paragraph>(std::move(head)));
    b->stories[0].items.erase(b->stories[0].items.begin(), b->stories[0].items.begin() + i);
    b->stories[0].items[0] = std::make_shared<const Paragraph>(std::move(tail));
    b->id = newId('s');
    b->start = kind;
    b->firstNumber.reset();
    d.sections[std::size_t(e.path.section)] = std::move(a);
    d.sections.insert(d.sections.begin() + e.path.section + 1, std::move(b));
}

// ---- tables ----------------------------------------------------------------------------------------------------------------------

void tidy(Table& t) {
    std::size_t n = std::max<std::size_t>(1, t.columns.size());
    if (t.columns.empty()) t.columns.push_back(72);
    for (Row& r : t.rows) {
        if (r.id.empty()) r.id = newId('r');
        while (r.cells.size() < n) { Cell c; c.id = newId('c'); c.content = emptyBlocks(); r.cells.push_back(std::move(c)); }
        r.cells.resize(n);
        for (Cell& c : r.cells) { c.covered = false; close(c.content); }
    }
    for (std::size_t y = 0; y < t.rows.size(); ++y) for (std::size_t x = 0; x < n; ++x) {
        Cell& c = t.rows[y].cells[x];
        if (c.covered) { c.colSpan = c.rowSpan = 1; continue; }
        c.colSpan = std::clamp<std::int32_t>(c.colSpan, 1, std::int32_t(n - x));
        c.rowSpan = std::clamp<std::int32_t>(c.rowSpan, 1, std::int32_t(t.rows.size() - y));
        for (std::size_t v = y; v < y + std::size_t(c.rowSpan); ++v) for (std::size_t u = x; u < x + std::size_t(c.colSpan); ++u) if (v != y || u != x) { t.rows[v].cells[u].covered = true; t.rows[v].cells[u].content = emptyBlocks(); }
    }
    t.headerRows = std::clamp<std::int32_t>(t.headerRows, 0, std::int32_t(t.rows.size()));
}
std::optional<CellRef> cellAt(const Document& d, const StoryRef& r, std::int32_t at) {
    Flat f(d, r);
    if (f.entries().empty()) return {};
    const Path& p = f.entries()[f.indexAt(at)].path;
    std::size_t n = p.steps.size();
    if (n < 4) return {};
    CellRef c;
    c.table = {p.section, {p.steps.begin(), p.steps.end() - 3}};
    c.row = p.steps[n - 3];
    c.column = p.steps[n - 2];
    return c;
}
const Table* tableAt(const Document& d, const StoryRef& r, const Path& p) {
    const Blocks* b = storyBlocks(d, r, p.section);
    for (std::size_t i = 0; b && i < p.steps.size(); i += 3) {
        const auto* t = std::get_if<TablePtr>(&b->items[std::size_t(p.steps[i])]);
        if (!t) return nullptr;
        if (i + 1 == p.steps.size()) return t->get();
        b = &(*t)->rows[std::size_t(p.steps[i + 1])].cells[std::size_t(p.steps[i + 2])].content;
    }
    return nullptr;
}
void updateTable(Document& d, const StoryRef& r, const Path& p, const std::function<void(Table&)>& fn) {
    inStory(d, r, p, [&](Blocks& b, std::int32_t i) {
        auto t = std::make_shared<Table>(*std::get<TablePtr>(b.items[std::size_t(i)]));
        fn(*t);
        if (t->rows.empty() || t->columns.empty()) { b.items.erase(b.items.begin() + i); close(b); return; }
        tidy(*t);
        b.items[std::size_t(i)] = TablePtr(std::move(t));
    });
}
void removeTable(Document& d, const StoryRef& r, const Path& p) { inStory(d, r, p, [](Blocks& b, std::int32_t i) { b.items.erase(b.items.begin() + i); close(b); }); }
Table makeTable(std::int32_t rows, std::int32_t columns, double width, PropsPtr characters) {
    Table t;
    t.id = newId('t');
    t.columns.assign(std::size_t(columns), width / columns);
    t.rows.resize(std::size_t(rows));
    for (Row& r : t.rows) for (std::int32_t c = 0; c < columns; ++c) { Cell k; k.id = newId('c'); k.content = emptyBlocks(nullptr, characters); r.cells.push_back(std::move(k)); }
    tidy(t);
    return t;
}
void insertTable(Document& d, const StoryRef& r, std::int32_t at, Table t) { Fragment f; f.items = {std::make_shared<const Table>(std::move(t)), makeParagraph(u"")}; insertFragment(d, r, at, std::move(f)); }
void insertRows(Table& t, std::int32_t before, std::int32_t count) {
    before = std::clamp<std::int32_t>(before, 0, std::int32_t(t.rows.size()));
    Row like = t.rows[std::size_t(std::max(0, before - 1))];
    for (Row& r : t.rows) for (Cell& c : r.cells) { std::int32_t y = std::int32_t(&r - t.rows.data()); if (!c.covered && c.rowSpan > 1 && y < before && y + c.rowSpan > before) c.rowSpan += count; }
    for (Cell& c : like.cells) {
        Run look;
        if (isParagraph(c.content.items[0])) look = paragraphOf(c.content.items[0]).runs[0];
        PropsPtr para = isParagraph(c.content.items[0]) ? paragraphOf(c.content.items[0]).props : nullptr;
        c.content = emptyBlocks(para, look.props);
        c.rowSpan = c.colSpan = 1;
    }
    for (std::int32_t i = 0; i < count; ++i) { Row r = like; r.id = newId('r'); for (Cell& c : r.cells) c.id = newId('c'); t.rows.insert(t.rows.begin() + before, std::move(r)); }
    tidy(t);
}
void deleteRows(Table& t, std::int32_t first, std::int32_t count) {
    std::int32_t end = std::min<std::int32_t>(first + count, std::int32_t(t.rows.size()));
    for (std::int32_t y = 0; y < std::int32_t(t.rows.size()); ++y) for (std::size_t x = 0; x < t.rows[std::size_t(y)].cells.size(); ++x) {
        Cell c = t.rows[std::size_t(y)].cells[x];
        if (c.covered || c.rowSpan < 2) continue;
        std::int32_t gone = std::max(0, std::min(end, y + c.rowSpan) - std::max(first, y));
        if (!gone) continue;
        if (y >= first && y < end && y + c.rowSpan > end) { Cell k = c; k.rowSpan = y + c.rowSpan - end; k.covered = false; t.rows[std::size_t(end)].cells[x] = std::move(k); }        // its content moves down
        else t.rows[std::size_t(y)].cells[x].rowSpan -= gone;
    }
    if (first < t.headerRows) t.headerRows -= std::min(end, t.headerRows) - first;
    t.rows.erase(t.rows.begin() + first, t.rows.begin() + end);
    if (!t.rows.empty()) tidy(t);
}
void insertColumns(Table& t, std::int32_t before, std::int32_t count) {
    before = std::clamp<std::int32_t>(before, 0, std::int32_t(t.columns.size()));
    double w = t.columns[std::size_t(std::max(0, before - 1))];
    double total = 0;
    for (double c : t.columns) total += c;
    for (Row& r : t.rows) {
        for (std::int32_t x = 0; x < before; ++x) { Cell& c = r.cells[std::size_t(x)]; if (!c.covered && c.colSpan > 1 && x + c.colSpan > before) c.colSpan += count; }
        Cell like = r.cells[std::size_t(std::max(0, before - 1))];
        like.content = emptyBlocks();
        like.rowSpan = like.colSpan = 1;
        for (std::int32_t i = 0; i < count; ++i) { like.id = newId('c'); r.cells.insert(r.cells.begin() + before, like); }
    }
    t.columns.insert(t.columns.begin() + before, std::size_t(count), w);
    double f = total / (total + w * count);       // the table keeps its width
    for (double& c : t.columns) c *= f;
    tidy(t);
}
void deleteColumns(Table& t, std::int32_t first, std::int32_t count) {
    std::int32_t end = std::min<std::int32_t>(first + count, std::int32_t(t.columns.size()));
    for (Row& r : t.rows) {
        for (std::int32_t x = 0; x < std::int32_t(r.cells.size()); ++x) {
            Cell c = r.cells[std::size_t(x)];
            if (c.covered || c.colSpan < 2) continue;
            std::int32_t gone = std::max(0, std::min(end, x + c.colSpan) - std::max(first, x));
            if (!gone) continue;
            if (x >= first && x < end && x + c.colSpan > end) { c.colSpan = x + c.colSpan - end; r.cells[std::size_t(end)] = std::move(c); }
            else r.cells[std::size_t(x)].colSpan -= gone;
        }
        r.cells.erase(r.cells.begin() + first, r.cells.begin() + end);
    }
    t.columns.erase(t.columns.begin() + first, t.columns.begin() + end);
    if (!t.columns.empty()) tidy(t);
}
bool mergeCells(Table& t, std::int32_t top, std::int32_t left, std::int32_t bottom, std::int32_t right) {
    for (bool grew = true; grew;) {               // until no merged cell is cut
        grew = false;
        for (std::int32_t y = 0; y < std::int32_t(t.rows.size()); ++y) for (std::int32_t x = 0; x < std::int32_t(t.columns.size()); ++x) {
            const Cell& c = t.rows[std::size_t(y)].cells[std::size_t(x)];
            if (c.covered || y > bottom || y + c.rowSpan <= top || x > right || x + c.colSpan <= left) continue;
            std::int32_t a = std::min(top, y), b = std::min(left, x), e = std::max(bottom, y + c.rowSpan - 1), f = std::max(right, x + c.colSpan - 1);
            if (a != top || b != left || e != bottom || f != right) { top = a; left = b; bottom = e; right = f; grew = true; }
        }
    }
    if (top == bottom && left == right) return false;
    Cell& into = t.rows[std::size_t(top)].cells[std::size_t(left)];
    if (into.rowSpan == bottom - top + 1 && into.colSpan == right - left + 1) return false;
    for (std::int32_t y = top; y <= bottom; ++y) for (std::int32_t x = left; x <= right; ++x) {
        if (y == top && x == left) continue;
        Cell& c = t.rows[std::size_t(y)].cells[std::size_t(x)];
        bool blank = c.covered || (c.content.items.size() == 1 && isParagraph(c.content.items[0]) && paragraphOf(c.content.items[0]).text.empty());
        if (blank) continue;
        bool first = into.content.items.size() == 1 && isParagraph(into.content.items[0]) && paragraphOf(into.content.items[0]).text.empty();
        if (first) into.content = c.content; else into.content.items.insert(into.content.items.end(), c.content.items.begin(), c.content.items.end());
    }
    into.rowSpan = bottom - top + 1;
    into.colSpan = right - left + 1;
    tidy(t);
    return true;
}
bool splitCell(Table& t, std::int32_t y, std::int32_t x) {
    Cell& c = t.rows[std::size_t(y)].cells[std::size_t(x)];
    if (c.rowSpan == 1 && c.colSpan == 1) return false;
    c.rowSpan = c.colSpan = 1;
    tidy(t);
    return true;
}
bool tabbedToTable(Document& d, const StoryRef& r, Range x, double width) {
    Flat f(d, r);
    std::size_t a = f.indexAt(x.first), b = f.indexAt(x.last > x.first ? x.last - 1 : x.last);
    const auto& e = f.entries();
    std::size_t columns = 1;
    for (std::size_t i = a; i <= b; ++i) {
        if (e[i].path.section != e[a].path.section || e[i].path.steps.size() != e[a].path.steps.size()) return false;
        columns = std::max(columns, std::size_t(std::count(e[i].paragraph->text.begin(), e[i].paragraph->text.end(), u'\t')) + 1);
    }
    if (columns < 2 || columns > 1000) return false;
    Table t = makeTable(std::int32_t(b - a + 1), std::int32_t(columns), width, nullptr);
    for (std::size_t i = a; i <= b; ++i) {
        const Paragraph& p = *e[i].paragraph;
        std::int32_t from = 0;
        for (std::size_t c = 0; from <= p.length(); ++c) {
            auto to = p.text.find(u'\t', std::size_t(from));
            std::int32_t end = to == std::u16string::npos ? p.length() : std::int32_t(to);
            Paragraph q = slice(p, from, end);
            q.id = newId('p');
            Props plain = *q.props;               // tabs and indents made the columns
            q.props = share(plain.unset(prop::tabs).unset(prop::left).unset(prop::indent).unset(prop::right));
            t.rows[i - a].cells[c].content.items = {std::make_shared<const Paragraph>(std::move(q))};
            from = end + 1;
        }
    }
    std::int32_t n = std::int32_t(b - a + 1);
    inStory(d, r, e[a].path, [&](Blocks& k, std::int32_t i) {
        k.items.erase(k.items.begin() + i, k.items.begin() + i + n);
        k.items.insert(k.items.begin() + i, std::make_shared<const Table>(std::move(t)));
        close(k);
    });
    return true;
}

}  // namespace wr
