// Finding text, counting and selecting objects, words, and places in lines.
#include "Area.h"
#include "Regex.h"
#include <algorithm>

namespace wr {

namespace {
struct Keys { std::u16string text; std::vector<std::int32_t> from, to; };              // for each unit the source it stands for
void add(Keys& k, std::u16string_view cluster, std::int32_t from, std::int32_t to, bool matchCase) {
    for (char16_t c : foldText(cluster, matchCase)) { k.text += c; k.from.push_back(from); k.to.push_back(to); }
}
Keys keysOf(const std::u16string& s, bool matchCase, std::int32_t start = 0) {
    Keys k;
    k.text.reserve(s.size());
    for (std::int32_t i = 0, n = std::int32_t(s.size()); i < n;) {
        std::int32_t e = i + 1;
        if (s[std::size_t(i)] >= 0x300 || (e < n && s[std::size_t(e)] >= 0x300)) e = std::max(e, clusterEnd(s, i + 1));
        if (s[std::size_t(i)] != kSoftHyphen) add(k, std::u16string_view(s).substr(std::size_t(i), std::size_t(e - i)), start + i, start + e, matchCase);
        i = e;
    }
    return k;
}
bool ideograph(char16_t c) { return (c >= 0x2E80 && c < 0xA000) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xD840 && c < 0xD8C0) || (c >= 0xDC00 && c < 0xE000); }
bool letter(char16_t c) { return !ideograph(c) && wordCharacter(c); }
std::optional<Range> search(const Keys& k, const std::u16string& what, bool wholeWord, std::int32_t from) {
    if (what.empty()) return std::nullopt;
    std::size_t i = std::size_t(std::lower_bound(k.from.begin(), k.from.end(), from) - k.from.begin());
    for (;; ++i) {
        i = k.text.find(what, i);
        if (i == std::u16string::npos) return std::nullopt;
        std::size_t e = i + what.size();
        // Both ends lie between characters as people see them, unless the text is that of a reference.
        bool startOk = i == 0 || k.from[i - 1] != k.from[i], endOk = e == k.text.size() || k.from[e - 1] != k.from[e];
        if (!startOk || !endOk) continue;
        if (wholeWord && ((i > 0 && letter(k.text[i - 1]) && letter(k.text[i])) || (e < k.text.size() && letter(k.text[e]) && letter(k.text[e - 1])))) continue;
        return Range{k.from[i], k.to[e - 1]};
    }
}
}  // namespace

std::optional<Range> findText(const std::u16string& in, const std::u16string& what, bool wholeWord, bool matchCase, std::int32_t from) {
    return search(keysOf(in, matchCase), foldText(what, matchCase), wholeWord, from);
}

struct Finder::Kept { std::u16string source, what; std::optional<Regex> regex; std::unique_ptr<Regex::Subject> subject; std::optional<Keys> keys; };
Finder::Finder(const Search& s) : s_(s), kept_(std::make_shared<Kept>()) {
    if (s_.regex) { kept_->regex = Regex::compile(s_.text, s_.matchCase, s_.wholeWord); valid_ = kept_->regex.has_value(); }
    else kept_->what = foldText(s_.text, s_.matchCase);
}
void Finder::prepare(const std::u16string& in) {
    if ((kept_->subject || kept_->keys) && kept_->source == in) return;
    kept_->source = in;
    if (s_.regex) kept_->subject = std::make_unique<Regex::Subject>(in, s_.matchCase); else kept_->keys = keysOf(in, s_.matchCase);
}
std::optional<Finder::Hit> Finder::next(std::int32_t from, bool allowEmpty) {
    if (!s_.regex) { auto r = search(*kept_->keys, kept_->what, s_.wholeWord, from); return r ? std::optional(Hit{*r, s_.with}) : std::nullopt; }
    auto m = kept_->regex->find(*kept_->subject, from, allowEmpty);
    return m ? std::optional(Hit{m->groups[0], Regex::expand(s_.with, kept_->source, *m)}) : std::nullopt;
}
std::optional<Finder::Hit> Finder::find(const std::u16string& in, std::int32_t from, bool allowEmpty) {
    if (!valid_) return std::nullopt;
    prepare(in);
    return next(from, allowEmpty);
}
std::vector<Finder::Hit> Finder::all(const std::u16string& in, std::int32_t from) {
    std::vector<Hit> v;
    if (!valid_) return v;
    prepare(in);
    for (std::int32_t at = from; at <= std::int32_t(in.size());) {
        auto h = next(at, true);
        if (!h || (!s_.regex && h->range.empty())) break;
        const Range r = h->range;
        at = r.empty() ? r.last + 1 : r.last;
        // Nothing where the last match ended: x* on "xa" is replaced twice, not three times.
        if (r.empty() && !v.empty() && !v.back().range.empty() && v.back().range.last == r.last) continue;
        v.push_back(std::move(*h));
    }
    return v;
}

Range wordsOf(Area& a, bool& space) {
    const Flat& f = a.flat();
    Range r = a.range();
    auto language = [&](const Entry& e, std::int32_t at) { std::string t = e.paragraph->runAt(at).props->text(prop::languageTag); return t.empty() ? languageTagOf(a.document.settings.language) : t; };
    const Entry& e = f.entries()[f.indexAt(r.first)];
    const Entry& l = f.entries()[f.indexAt(r.last)];
    auto w = textBreaks().words(e.paragraph->text, language(e, r.first - e.start));
    std::int32_t at = r.first - e.start, first = 0;
    for (std::int32_t b : w) if (b <= at && (b < e.paragraph->length() || at == 0)) first = b;
    auto spaces = [](const std::u16string& s, std::int32_t from, std::int32_t to) { for (; from < to; ++from) if (s[std::size_t(from)] != u' ' && s[std::size_t(from)] != 0x3000) return false; return true; };
    // The caret in or after spaces belongs to the word before them.
    if (r.empty()) while (first > 0) {
        std::int32_t end = e.paragraph->length();
        for (std::int32_t b : w) if (b > first) { end = b; break; }
        if (end > first && !spaces(e.paragraph->text, first, end)) break;
        if (at == first && end > first && !spaces(e.paragraph->text, first, end)) break;
        std::int32_t p = 0;
        for (std::int32_t b : w) if (b < first) p = b;
        first = p;
    }
    auto v = &l == &e ? w : textBreaks().words(l.paragraph->text, language(l, r.last - l.start));
    std::int32_t end = l.paragraph->length(), to = std::max(r.last - l.start, &l == &e ? first + 1 : 0);
    if (r.empty()) to = std::max(first + 1, 0);
    for (std::int32_t b : v) if (b >= to) { end = b; break; }
    end = std::min(end, l.paragraph->length());
    space = false;
    const std::u16string& t = l.paragraph->text;
    if (end < std::int32_t(t.size()) && t[std::size_t(end)] == u' ') { ++end; space = true; }
    else if (end > 0 && t[std::size_t(end - 1)] == u' ') space = true;
    return {e.start + first, l.start + end};
}

// Calls fn(first position, length) for the occurrences of a kind of object in the selected story, in order. False stops.
static void eachOf(Area& a, std::int32_t object, const std::function<bool(std::int32_t, std::int32_t)>& fn) {
    using K = Object::Kind;
    auto kindOk = [&](const Object& o) {
        switch (object) {
            case 3: return o.kind == K::picture;
            case 4: return o.reference();
            case 8: return o.kind == K::dateTime;
            case 9: return o.kind == K::pageNumber || o.kind == K::pageCount;
            case 15: return o.kind == K::rtf;
            case 16: return o.kind == K::html;
            case 102: return o.kind == K::footnote;
            default: return false;
        }
    };
    char16_t mark = object == 5 ? kSoftHyphen : object == 6 ? kPageBreak : object == 7 ? kColumnBreak : u'\0';
    for (const Entry& e : a.flat().entries()) {
        const Paragraph& p = *e.paragraph;
        if (object == 14) {
            std::int32_t at = 0;
            for (std::size_t i = 0; i < p.runs.size();) {
                std::int32_t n = p.runs[i].length;
                auto l = p.runs[i].link;
                std::size_t k = i + 1;
                while (l && k < p.runs.size() && p.runs[k].link == l) n += p.runs[k++].length;
                if (l && n && !fn(e.start + at, n)) return;
                at += n;
                i = k;
            }
            continue;
        }
        if (object == 103) { for (const Bookmark& b : p.bookmarks) if (!fn(e.start + b.first, b.last - b.first)) return; continue; }
        if (mark) { for (std::size_t i = p.text.find(mark); i != std::u16string::npos; i = p.text.find(mark, i + 1)) if (!fn(e.start + std::int32_t(i), 1)) return; continue; }
        std::size_t k = 0;
        for (std::size_t i = p.text.find(kObject); i != std::u16string::npos && k < p.objects.size(); i = p.text.find(kObject, i + 1), ++k) if (kindOk(*p.objects[k]) && !fn(e.start + std::int32_t(i), 1)) return;
    }
}
std::int32_t countOf(Area& a, std::int32_t object) {
    const Flat& f = a.flat();
    std::int32_t n = 0;
    switch (object) {
        case 0: for (const Entry& e : f.entries()) n += e.paragraph->length() - std::int32_t(e.paragraph->objects.size()); return n + std::int32_t(f.entries().size()) - 1;
        case 1:
            for (const Entry& e : f.entries()) {
                const std::u16string& t = e.paragraph->text;
                auto w = textBreaks().words(t, languageTagOf(a.document.settings.language));
                for (std::size_t i = 1; i < w.size(); ++i) { for (std::int32_t c = w[i - 1]; c < w[i]; ++c) if (wordCharacter(t[std::size_t(c)]) || (t[std::size_t(c)] >= 0xD800 && t[std::size_t(c)] < 0xE000)) { ++n; break; } }
            }
            return n;
        case 2: return std::int32_t(f.entries().size());
        case 10: return a.layout()->lineCount();
        case 11: return a.layout()->pages();
        case 12: return std::int32_t(a.document.styles.size());
        case 13: return std::int32_t(a.document.pictures.size());
        case 100: { std::set<std::vector<std::int32_t>> seen; for (const Entry& e : f.entries()) for (std::size_t k = 4; k <= e.path.steps.size(); k += 3) { std::vector<std::int32_t> t{e.path.section}; t.insert(t.end(), e.path.steps.begin(), e.path.steps.begin() + std::ptrdiff_t(k - 3)); seen.insert(t); } return std::int32_t(seen.size()); }
        case 101: return std::int32_t(a.document.sections.size());
        case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 14: case 15: case 16: case 102: case 103: eachOf(a, object, [&](std::int32_t, std::int32_t) { ++n; return true; }); return n;
        default: return -1;
    }
}
bool selectKind(Area& a, std::int32_t type, std::int32_t begin, std::int32_t end, Err& error) {
    error = Err::ok;
    static const int objects[] = {-1, 4, -1, -1, 3, -1, -1, 6, 7, 5, 9, 8, 14, 16, 15};
    if (type < 0 || type > 14) { error = Err::parameter2; return false; }
    if (type == 0) { if (begin < 0 || end < begin) { error = Err::selectPosition; return false; } a.select(begin, end); return true; }
    if (type == 6) { bool space; Range r = wordsOf(a, space); if (space && r.last > r.first) --r.last; a.select(r.first, r.last); return true; }
    const Flat& f = a.flat();
    const auto& e = f.entries();
    std::int32_t at = -1, to = -1, n = 0;
    if (type == 2) {
        if (end < begin) end = begin;
        if (begin < 1 || std::size_t(begin) > e.size()) { error = Err::selectPosition; return false; }
        const Entry& l = e[std::min<std::size_t>(std::size_t(end), e.size()) - 1];
        at = e[std::size_t(begin - 1)].start;
        to = std::min(l.start + l.paragraph->length() + 1, f.length());
    } else if (type == 3) {                       // paragraphs next to each other with the same ruler
        for (std::size_t i = 0; i < e.size(); ++i) {
            if (i == 0 || !(*e[i].paragraph->props == *e[i - 1].paragraph->props)) ++n;
            if (n == begin) { if (at < 0) at = e[i].start; to = std::min(e[i].start + e[i].paragraph->length() + 1, f.length()); }
        }
    } else if (type == 5) {
        const Props* last = nullptr;
        for (const Entry& x : e) {
            std::int32_t c = x.start;
            for (const Run& r : x.paragraph->runs) { if (r.length) { if (!last || !(*r.props == *last)) ++n; last = r.props.get(); if (n == begin) { if (at < 0) at = c; to = c + r.length; } } c += r.length; }
        }
    } else eachOf(a, objects[type], [&](std::int32_t p, std::int32_t length) { if (++n == begin) { at = p; to = p + length; return false; } return true; });
    if (at < 0) { error = Err::selectPosition; return false; }
    a.select(at, to);
    return true;
}

}  // namespace wr
