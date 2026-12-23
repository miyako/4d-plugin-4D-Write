#include "Regex.h"
#include "core/Edit.h"
#include "core/Model.h"
#include "typography/Typography.h"
#include <algorithm>
#include <utility>

namespace wr {

namespace {
constexpr std::size_t kMaxProgram = 20000;
constexpr int kMaxDepth = 200, kMaxRepeat = 1000;
struct Set {
    std::vector<std::pair<char32_t, char32_t>> ranges;
    std::u16string classes;                       // d D w W s S
    bool negated = false;
};
struct Node {
    enum Kind { empty, literal, any, set, begin, end, word, notWord, cat, alt, group, repeat } kind = empty;
    char32_t c = 0;
    int index = 0, low = 0, high = 0;             // group: number, or 0. repeat: high -1 is without end
    bool lazy = false;
    std::vector<Node> of;
};
bool lineEnd(char32_t c) { return c == '\r' || c == '\n' || c == kPageBreak || c == kColumnBreak || c == 0x2028 || c == 0x2029; }
bool inWord(char32_t c) { return c != '\'' && c != kObject && wordCharacter(c); }
bool inClass(char16_t k, char32_t c) {
    switch (k) {
        case 'd': return (c >= '0' && c <= '9') || (c >= 0xFF10 && c <= 0xFF19);
        case 'w': return inWord(c);
        case 's': return c == ' ' || (c >= 9 && c <= 14) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
        default: return !inClass(char16_t(k + 32), c) && c != kObject;
    }
}
struct Parser {
    std::u16string_view s;
    std::vector<Set> sets{};
    std::size_t i = 0;
    int groups = 0, depth = 0;
    bool bad = false;

    bool more() const { return i < s.size(); }
    bool take(char16_t c) { if (more() && s[i] == c) { ++i; return true; } return false; }
    char32_t point() {
        char32_t c = s[i++];
        if (c >= 0xD800 && c < 0xDC00 && more() && s[i] >= 0xDC00 && s[i] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[i++] - 0xDC00u);
        return c;
    }
    char32_t hex(int digits) {                    // digits 0: in braces
        char32_t v = 0;
        int n = 0;
        for (; more() && (digits ? n < digits : s[i] != '}'); ++n) {
            char16_t c = s[i++];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0 || v > 0x10FFFF) { bad = true; return 0; }
            v = v * 16 + char32_t(d);
        }
        if ((digits && n != digits) || (!digits && (n == 0 || !take(u'}'))) || v > 0x10FFFF) bad = true;
        return v;
    }
    char32_t escaped(char16_t c) {                // a character; classes and \b are for the caller
        switch (c) {
            case 't': return '\t';
            case 'n': case 'r': return '\r';      // the end of a paragraph; see literal()
            case 'f': return '\f';
            case 'x': return take(u'{') ? hex(0) : hex(2);
            case 'u': return take(u'{') ? hex(0) : hex(4);
            default: if (c < 0x80 && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) bad = true; return c;
        }
    }
    static bool isClass(char16_t c) { return c == 'd' || c == 'D' || c == 'w' || c == 'W' || c == 's' || c == 'S'; }
    Node addSet(Set x) { Node n; n.kind = Node::set; n.index = int(sets.size()); sets.push_back(std::move(x)); return n; }
    Node bracket() {
        Set x;
        x.negated = take(u'^');
        bool first = true;
        for (;; first = false) {
            if (!more()) { bad = true; return {}; }
            if (s[i] == ']' && !first) { ++i; break; }
            auto one = [&](bool& cls) -> char32_t {
                cls = false;
                if (s[i] != '\\') return point();
                ++i;
                if (!more()) { bad = true; return 0; }
                char16_t c = s[i++];
                if (isClass(c)) { cls = true; x.classes += c; return 0; }
                if (c == 'n' || c == 'r') { x.ranges.push_back({'\n', '\n'}); return '\r'; }
                if (c == 'b') return 8;
                return escaped(c);
            };
            bool cls;
            char32_t a = one(cls), b = a;
            if (bad) return {};
            if (cls) continue;
            if (i + 1 < s.size() && s[i] == '-' && s[i + 1] != ']') { ++i; b = one(cls); if (cls || b < a) bad = true; }
            if (bad) return {};
            x.ranges.push_back({a, b});
        }
        return addSet(std::move(x));
    }
    Node atom() {
        Node n;
        char32_t c = point();
        switch (c) {
            case '.': n.kind = Node::any; return n;
            case '^': n.kind = Node::begin; return n;
            case '$': n.kind = Node::end; return n;
            case '[': return bracket();
            case '(': {
                if (++depth > kMaxDepth) { bad = true; return n; }
                n.kind = Node::group;
                if (take(u'?')) { if (!take(u':')) bad = true; } else n.index = ++groups;
                n.of.push_back(choice());
                if (!take(u')')) bad = true;
                --depth;
                return n;
            }
            case '*': case '+': case '?': case ')': bad = true; return n;
            case '\\': {
                if (!more()) { bad = true; return n; }
                char16_t e = s[i++];
                if (isClass(e)) { Set x; x.classes = e; return addSet(std::move(x)); }
                if (e == 'n' || e == 'r') { Set x; x.ranges = {{'\n', '\n'}, {'\r', '\r'}}; return addSet(std::move(x)); }
                if (e == 'b' || e == 'B') { n.kind = e == 'b' ? Node::word : Node::notWord; return n; }
                n.kind = Node::literal;
                n.c = escaped(e);
                return n;
            }
            default: n.kind = Node::literal; n.c = c; return n;
        }
    }
    bool braces(int& low, int& high) {            // {n}, {n,} or {n,m}; anything else is text
        std::size_t k = i;
        auto number = [&](int& v) { std::size_t from = k; for (v = 0; k < s.size() && s[k] >= '0' && s[k] <= '9'; ++k) v = std::min(v * 10 + (s[k] - '0'), kMaxRepeat + 1); return k > from; };
        if (!number(low)) return false;
        high = low;
        if (k < s.size() && s[k] == ',') { ++k; if (!number(high)) high = -1; }
        if (k >= s.size() || s[k] != '}') return false;
        i = k + 1;
        if (low > kMaxRepeat || high > kMaxRepeat || (high >= 0 && high < low)) bad = true;
        return true;
    }
    Node piece() {
        Node n = atom();
        while (more() && !bad) {
            int low = 0, high = -1;
            if (take(u'*')) {}
            else if (take(u'+')) low = 1;
            else if (take(u'?')) high = 1;
            else if (s[i] == '{') { ++i; if (!braces(low, high)) { --i; break; } }
            else break;
            if (n.kind == Node::repeat) { bad = true; break; }                         // a**
            Node r;
            r.kind = Node::repeat; r.low = low; r.high = high; r.lazy = take(u'?');
            r.of.push_back(std::move(n));
            n = std::move(r);
        }
        return n;
    }
    Node sequence() { Node n; n.kind = Node::cat; while (more() && !bad && s[i] != '|' && s[i] != ')') n.of.push_back(piece()); return n; }
    Node choice() {
        Node n = sequence();
        if (!more() || s[i] != '|') return n;
        Node a;
        a.kind = Node::alt;
        a.of.push_back(std::move(n));
        while (!bad && take(u'|')) a.of.push_back(sequence());
        return a;
    }
};
struct Step { enum Kind : std::uint8_t { literal, any, set, split, jump, save, begin, end, word, notWord, match } kind; char32_t c = 0; std::int32_t x = 0, y = 0; };
}  // namespace

struct Regex::Program {
    std::vector<Step> steps;
    std::vector<Set> sets;
    int groups = 0;
    bool matchCase = true, tooLong = false;

    std::int32_t here() const { return std::int32_t(steps.size()); }
    std::int32_t put(Step::Kind k, char32_t c = 0, std::int32_t x = 0, std::int32_t y = 0) { if (steps.size() >= kMaxProgram) tooLong = true; else steps.push_back({k, c, x, y}); return here() - 1; }
    void write(const Node& n) {
        if (tooLong) return;
        switch (n.kind) {
            case Node::empty: return;
            case Node::literal: put(Step::literal, n.c); return;
            case Node::any: put(Step::any); return;
            case Node::set: put(Step::set, 0, n.index); return;
            case Node::begin: put(Step::begin); return;
            case Node::end: put(Step::end); return;
            case Node::word: put(Step::word); return;
            case Node::notWord: put(Step::notWord); return;
            case Node::cat: for (const Node& x : n.of) write(x); return;
            case Node::group: if (n.index) put(Step::save, 0, n.index * 2); write(n.of[0]); if (n.index) put(Step::save, 0, n.index * 2 + 1); return;
            case Node::alt: {
                std::vector<std::int32_t> out;
                for (std::size_t i = 0; i < n.of.size() && !tooLong; ++i) {
                    if (i + 1 == n.of.size()) { write(n.of[i]); break; }
                    std::int32_t s = put(Step::split);
                    steps[std::size_t(s)].x = here();
                    write(n.of[i]);
                    out.push_back(put(Step::jump));
                    steps[std::size_t(s)].y = here();
                }
                for (std::int32_t j : out) steps[std::size_t(j)].x = here();
                return;
            }
            case Node::repeat: {
                auto fork = [&](std::int32_t s, std::int32_t in, std::int32_t out) { steps[std::size_t(s)].x = n.lazy ? out : in; steps[std::size_t(s)].y = n.lazy ? in : out; };
                for (int i = 0; i < n.low && !tooLong; ++i) write(n.of[0]);
                if (n.high < 0) {
                    std::int32_t s = put(Step::split);
                    write(n.of[0]);
                    put(Step::jump, 0, s);
                    fork(s, s + 1, here());
                } else {
                    std::vector<std::int32_t> all;
                    for (int i = n.low; i < n.high && !tooLong; ++i) { all.push_back(put(Step::split)); write(n.of[0]); }
                    for (std::int32_t s : all) fork(s, s + 1, here());
                }
                return;
            }
        }
    }
    bool inSet(const Set& s, char32_t c, char32_t lower, char32_t upper) const {
        auto has = [&](char32_t x) { for (auto [a, b] : s.ranges) if (x >= a && x <= b) return true; for (char16_t k : s.classes) if (inClass(k, x)) return true; return false; };
        bool in = has(c) || (!matchCase && (has(lower) || has(upper)));
        return s.negated ? !in && c != kObject : in;
    }
};

std::optional<Regex> Regex::compile(std::u16string_view pattern, bool matchCase, bool wholeWord) {
    if (pattern.empty() || pattern.size() > 10000) return std::nullopt;
    Parser p{pattern};
    Node n = p.choice();
    if (p.bad || p.more() || p.groups > 99) return std::nullopt;
    auto g = std::make_shared<Program>();
    g->sets = std::move(p.sets);
    g->groups = p.groups + 1;
    g->matchCase = matchCase;
    if (wholeWord) g->put(Step::word);
    g->write(n);
    if (wholeWord) g->put(Step::word);
    g->put(Step::match);
    if (g->tooLong) return std::nullopt;
    if (!matchCase) for (Step& s : g->steps) if (s.kind == Step::literal && s.c < 0x10000) s.c = withCase(std::u16string(1, char16_t(s.c)), Case::lower)[0];
    Regex r;
    r.p_ = std::move(g);
    return r;
}
Regex::Subject::Subject(const std::u16string& s, bool matchCase) {
    text.reserve(s.size());
    at.reserve(s.size() + 1);
    for (std::size_t i = 0; i < s.size(); ++i) if (s[i] != kSoftHyphen) { text += s[i]; at.push_back(std::int32_t(i)); }
    at.push_back(std::int32_t(s.size()));
    if (!matchCase) { lower = withCase(text, Case::lower); upper = withCase(text, Case::upper); }
}

std::optional<Regex::Match> Regex::find(const Subject& s, std::int32_t from, bool allowEmpty) const {
    const Program& p = *p_;
    const std::size_t slots = std::size_t(p.groups) * 2, n = p.steps.size();
    const std::int32_t length = std::int32_t(s.text.size());
    struct List { std::vector<std::int32_t> step, saved; std::vector<std::int32_t> seen; std::int32_t round = 0; std::size_t count = 0; };    // seen: the round in which a step was reached
    List now, next;
    for (List* l : {&now, &next}) { l->step.resize(n); l->seen.assign(n, -1); l->saved.resize(n * slots); }
    auto pointAt = [&](const std::u16string& t, std::int32_t i, std::int32_t& size) {
        char32_t c = t[std::size_t(i)];
        size = 1;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < length && t[std::size_t(i) + 1] >= 0xDC00 && t[std::size_t(i) + 1] < 0xE000) { size = 2; c = 0x10000 + ((c - 0xD800) << 10) + (t[std::size_t(i) + 1] - 0xDC00u); }
        return c;
    };
    auto before = [&](std::int32_t i) -> char32_t { if (i <= 0) return '\r'; char32_t c = s.text[std::size_t(i) - 1]; std::int32_t z; if (c >= 0xDC00 && c < 0xE000 && i > 1) c = pointAt(s.text, i - 2, z); return c; };
    struct Todo { std::int32_t step, slot, old; };                                      // slot >= 0: put the old value back
    std::vector<Todo> stack;
    std::vector<std::int32_t> work(slots, -1);
    auto add = [&](List& l, std::int32_t first, std::int32_t at) {                      // follows what takes no character, the preferred way first
        stack.push_back({first, -1, 0});
        while (!stack.empty()) {
            Todo t = stack.back();
            stack.pop_back();
            if (t.slot >= 0) { work[std::size_t(t.slot)] = t.old; continue; }
            if (std::exchange(l.seen[std::size_t(t.step)], l.round) == l.round) continue;
            const Step& q = p.steps[std::size_t(t.step)];
            std::int32_t z;
            auto boundary = [&] { return inWord(before(at)) != (at < length && inWord(pointAt(s.text, at, z))); };
            switch (q.kind) {
                case Step::jump: stack.push_back({q.x, -1, 0}); break;
                case Step::split: stack.push_back({q.y, -1, 0}); stack.push_back({q.x, -1, 0}); break;
                case Step::save: stack.push_back({0, q.x, work[std::size_t(q.x)]}); work[std::size_t(q.x)] = at; stack.push_back({t.step + 1, -1, 0}); break;
                case Step::begin: if (lineEnd(before(at))) stack.push_back({t.step + 1, -1, 0}); break;
                case Step::end: if (at >= length || lineEnd(s.text[std::size_t(at)])) stack.push_back({t.step + 1, -1, 0}); break;
                case Step::word: if (boundary()) stack.push_back({t.step + 1, -1, 0}); break;
                case Step::notWord: if (!boundary()) stack.push_back({t.step + 1, -1, 0}); break;
                default:
                    std::copy(work.begin(), work.end(), l.saved.begin() + std::ptrdiff_t(l.count * slots));
                    l.step[l.count++] = t.step;
            }
        }
    };
    auto clear = [&](List& l) { l.count = 0; ++l.round; };
    std::vector<std::int32_t> best;
    std::int32_t i = std::int32_t(std::lower_bound(s.at.begin(), s.at.end(), from) - s.at.begin());
    if (i > 0 && i < length && s.text[std::size_t(i)] >= 0xDC00 && s.text[std::size_t(i)] < 0xE000) ++i;
    for (;;) {
        if (best.empty() && i <= length) { std::fill(work.begin(), work.end(), -1); work[0] = i; add(now, 0, i); }
        if (!now.count && (!best.empty() || i >= length)) break;
        std::int32_t size = 1;
        const bool more = i < length;
        char32_t c = more ? pointAt(s.text, i, size) : 0, lower = c, upper = c;
        if (more && !p.matchCase) { std::int32_t z; lower = pointAt(s.lower, i, z); upper = pointAt(s.upper, i, z); }
        for (std::size_t k = 0; k < now.count; ++k) {
            const Step& q = p.steps[std::size_t(now.step[k])];
            auto saved = now.saved.begin() + std::ptrdiff_t(k * slots);
            if (q.kind == Step::match) {
                if (!allowEmpty && saved[0] == i) continue;
                best.assign(saved, saved + std::ptrdiff_t(slots));
                best[1] = i;
                break;                            // the ways after it are not preferred
            }
            bool ok = more && (q.kind == Step::literal ? (p.matchCase ? c : lower) == q.c : q.kind == Step::any ? !lineEnd(c) && c != kObject : p.inSet(p.sets[std::size_t(q.x)], c, lower, upper));
            if (ok) { std::copy(saved, saved + std::ptrdiff_t(slots), work.begin()); add(next, now.step[k] + 1, i + size); }
        }
        std::swap(now, next);
        clear(next);
        if (!more) break;
        i += size;
    }
    if (best.empty()) return std::nullopt;
    Match m;
    for (std::size_t g = 0; g < slots; g += 2) {
        if (best[g] < 0 || best[g + 1] < 0) { m.groups.push_back({-1, -1}); continue; }
        std::int32_t a = s.at[std::size_t(best[g])], b = best[g + 1] > best[g] ? s.at[std::size_t(best[g + 1]) - 1] + 1 : a;
        m.groups.push_back({a, b});
    }
    return m;
}
std::u16string Regex::expand(std::u16string_view w, const std::u16string& source, const Match& m) {
    std::u16string out;
    auto group = [&](std::size_t g) { if (g < m.groups.size() && m.groups[g].first >= 0) for (char16_t c : std::u16string_view(source).substr(std::size_t(m.groups[g].first), std::size_t(m.groups[g].length()))) if (c != kObject) out += c; };
    auto digit = [&](std::size_t i) { return i < w.size() && w[i] >= '0' && w[i] <= '9'; };
    for (std::size_t i = 0; i < w.size(); ++i) {
        char16_t c = w[i], d = i + 1 < w.size() ? w[i + 1] : u'\0';
        if (c == '$' && d == '$') { out += u'$'; ++i; }
        else if (c == '$' && d == '&') { group(0); ++i; }
        else if (c == '$' && digit(i + 1)) {
            std::size_t g = std::size_t(d - '0'), used = 1;
            if (digit(i + 2)) if (std::size_t two = g * 10 + std::size_t(w[i + 2] - '0'); two > 0 && two < m.groups.size()) { g = two; used = 2; }
            if (g < m.groups.size()) { group(g); i += used; } else out += c;            // no such group: as written
        }
        else if (c == '\\' && (d == 'n' || d == 'r')) { out += u'\r'; ++i; }
        else if (c == '\\' && d == 't') { out += u'\t'; ++i; }
        else if (c == '\\' && d == '\\') { out += u'\\'; ++i; }
        else out += c;
    }
    return out;
}

}  // namespace wr
