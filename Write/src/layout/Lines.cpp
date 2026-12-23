#include "Lines.h"
#include <algorithm>
#include <cmath>

namespace wr {

double borderWidth(std::int32_t style) {
    static const double w[] = {1, 2, 3, 1, 1, 1, 3, 4, 5, 5, 0.5, 0.25};
    return style >= 0 && style < 12 ? w[style] : 1;
}
bool Para::boxed() const {
    if (props.get(prop::borderBack) >= 0) return true;
    for (int i : {prop::borderLeft, prop::borderRight, prop::borderInTop, prop::borderInBottom, prop::borderTop, prop::borderBottom}) if (on(i)) return true;
    return false;
}

// JIS X 4051: only full stops and commas hang.
static bool hangs(char16_t c) { return c == 0x3001 || c == 0x3002 || c == 0xFF0C || c == 0xFF0E || c == 0xFF61 || c == 0xFF64; }

Broken breakLine(const Para& a, std::int32_t c0, double room, double fromMargin) {
    const auto& c = a.shaped->clusters;
    const std::int32_t n = std::int32_t(c.size());
    const auto& stops = a.props.tabs();
    Broken b;
    double x = 0, solid = 0;                      // solid: without trailing spaces
    std::int32_t good = -1;
    Broken at;                                    // what the line is if it ends at the last opportunity
    constexpr double slack = 0.01;
    for (std::int32_t i = c0; i < n; ++i) {
        const Cluster& k = c[std::size_t(i)];
        double w = k.advance;
        if (k.kind == Cluster::tab) {
            double from = x + fromMargin, stop = -1;
            std::int32_t align = 1;
            for (const Tab& t : stops) if (t.align != 5 && t.at > from + slack) { stop = t.at; align = t.align; break; }
            if (stop < 0) stop = (std::floor((from + slack) / a.defaultTab) + 1) * a.defaultTab;
            if (align > 1) {                      // what follows, up to the next tab, sits around the stop
                double before = 0, all = 0;
                bool found = false;
                for (std::int32_t j = i + 1; j < n && c[std::size_t(j)].kind != Cluster::tab && c[std::size_t(j)].kind != Cluster::lineBreak && c[std::size_t(j)].kind != Cluster::pageBreak && c[std::size_t(j)].kind != Cluster::columnBreak; ++j) {
                    if (c[std::size_t(j)].decimal && align == 4) { found = true; before = all; }
                    all += c[std::size_t(j)].advance;
                }
                stop = std::max(from, stop - (align == 2 ? all / 2 : align == 3 ? all : found ? before : all));
            }
            w = stop - from;
            if (x + w > room + slack && x > 0 && stop - fromMargin > room + slack) {                    // no stop left: the text goes on below
                b.c1 = i + 1; b.width = solid; b.tabs.push_back(0); b.wrapped = true;
                return b;
            }
            b.tabs.push_back(float(w));
        }
        if (k.kind == Cluster::lineBreak || k.kind == Cluster::pageBreak || k.kind == Cluster::columnBreak) { b.c1 = i + 1; b.width = solid; b.end = k.kind; b.done = i + 1 == n && k.kind != Cluster::lineBreak; return b; }
        if (k.kind == Cluster::softHyphen) {
            double h = hyphenWidth(*a.shaped, k.look);
            if (x + h <= room + slack) { good = i + 1; at = b; at.width = x + h; at.hyphen = true; }
            continue;
        }
        bool blank = k.kind == Cluster::space;
        if (!blank && x + w > room + slack && i > c0) {
            if (a.hang && k.kind == Cluster::text && k.object < 0 && std::size_t(k.from) < a.p->text.size() && hangs(a.p->text[std::size_t(k.from)])) {
                std::int32_t e = i + 1;           // with the spaces after it
                while (e < n && c[std::size_t(e)].kind == Cluster::space) ++e;
                if (e == n || c[std::size_t(e) - 1].breakAfter) { b.c1 = e; b.width = solid; b.hang = true; b.wrapped = e < n; b.done = e == n; return b; }
            }
            // A word is divided when that leaves less than a quarter of an inch empty that would be more without.
            if (a.hyphenate && k.kind == Cluster::text && (good <= c0 || room - at.width > 18)) {
                double u = x;
                for (std::int32_t j = i - 1; j >= std::max(good, c0); --j) {
                    const Cluster& q = c[std::size_t(j)];
                    if (q.hyphenAfter && u + hyphenWidth(*a.shaped, q.look) <= room + slack) { b.c1 = j + 1; b.width = u + hyphenWidth(*a.shaped, q.look); b.hyphen = b.wrapped = true; return b; }
                    u -= q.advance;
                }
            }
            if (good > c0) { at.c1 = good; at.wrapped = true; return at; }
            b.c1 = i; b.width = solid; b.wrapped = true;                              // a word wider than the line
            if (k.kind == Cluster::tab) b.tabs.pop_back();
            return b;
        }
        x += w;
        if (!blank) solid = x;
        if (k.breakAfter) { good = i + 1; at = b; at.width = solid; at.hyphen = false; }
    }
    b.c1 = n; b.width = solid; b.done = true;
    return b;
}

void measure(const Para& a, LineBox& l, double above) {
    const Shaped& s = *a.shaped;
    double up = 0, down = 0, extra = 0;
    std::int32_t seen = -1;
    bool any = false, vertical = a.writing != Writing::horizontal;
    for (std::int32_t i = l.c0; i < l.c1; ++i) {
        const Cluster& c = s.clusters[std::size_t(i)];
        const Look& k = s.looks[c.look];
        if (k.emphasis && c.kind == Cluster::text) extra = std::max(extra, k.drawnSize() * 0.5);
        if (c.kind == Cluster::picture && c.object >= 0) {
            const Object& o = *l.paragraph->objects[std::size_t(c.object)];
            double z = vertical ? o.width : o.height;
            if (vertical) { up = std::max(up, z / 2); down = std::max(down, z / 2); } else up = std::max(up, z);
            any = true;
            continue;
        }
        if (c.tate) { up = std::max(up, k.drawnSize() / 2); down = std::max(down, k.drawnSize() / 2); any = true; continue; }
        if (c.run < 0 || c.run == seen) continue;
        seen = c.run;
        const GlyphRun& r = s.runs[std::size_t(c.run)];
        if (vertical) { double h = (r.ascent + r.descent) / 2; up = std::max(up, h); down = std::max(down, h); }
        else { up = std::max(up, r.ascent + k.raise()); down = std::max(down, r.descent - k.raise()); }
        any = true;
    }
    if (!any) { up = s.ascent; down = s.descent; if (vertical) up = down = (up + down) / 2; }
    for (const RubyGroup& g : s.ruby) if (g.first < l.c1 && g.last > l.c0) extra = std::max(extra, g.text->ascent + g.text->descent);
    l.ascent = up;
    l.descent = down;
    double natural = up + down, height = natural, spacing = a.props.get(prop::lineSpacing);
    std::int32_t rule = std::int32_t(a.props.get(prop::spacingRule));
    double lead = 0;
    if (rule == 0) height = natural * spacing;
    else if (rule == 1) { height = std::max(natural, spacing); lead = height - natural; }
    else { height = spacing; lead = (height - natural) / 2; }
    if (rule == 0 && a.grid <= 0) l.below = std::max(0.0, height - natural);
    if (a.writing != Writing::verticalLr) extra = std::max(0.0, extra - above - lead);      // only what would collide widens the line
    if (extra > 0 && rule != 2) {                 // readings and marks sit outside the text
        if (a.writing == Writing::verticalLr) height = std::max(height, natural + extra);
        else { lead += extra; height += extra; }
    }
    if (a.grid > 0 && rule != 2) { double h = std::ceil(height / a.grid - 0.01) * a.grid; lead += (h - height) / 2; height = h; }
    l.height = height;
    l.baseline = lead + up;
}

LineBox nextLine(const Para& a, std::int32_t c0, double u0, double u1, bool first, Broken& b, double above) {
    LineBox l;
    l.paragraph = a.p; l.shaped = a.shaped; l.start = a.start; l.story = a.story; l.writing = a.writing;
    l.box0 = u0; l.box1 = u1;
    bool rtl = a.shaped->rtl;
    double ind = first ? a.indent : 0;
    double e0 = u0 + a.left + (rtl ? 0 : ind), e1 = u1 - a.right - (rtl ? ind : 0);
    double push = 0;
    if (first && a.label) {
        double w = a.label->width(), gap = 4;
        push = std::max(-a.indent, w + gap);
        l.label = a.label;
        l.labelU = rtl ? e1 - w : e0;
        if (rtl) e1 -= push; else e0 += push;
    }
    double room = std::max(1.0, e1 - e0);
    b = breakLine(a, c0, room, rtl ? 0 : e0 - u0);
    l.c0 = c0; l.c1 = b.c1;
    const auto& c = a.shaped->clusters;
    l.from = c0 < std::int32_t(c.size()) ? c[std::size_t(c0)].from : a.p->length();
    l.to = b.c1 < std::int32_t(c.size()) ? c[std::size_t(b.c1)].from : a.p->length();
    l.first = first; l.last = b.done; l.hyphen = b.hyphen; l.hang = b.hang; l.wrapped = b.wrapped; l.tabs = std::move(b.tabs); l.width = b.width;
    std::int32_t align = std::int32_t(a.props.get(prop::align));
    double rest = std::max(0.0, room - b.width);
    l.u = e0 + (align == 1 ? rest / 2 : align == 2 || (align == 3 && rtl && !b.wrapped) ? rest : 0);
    if (align == 3 && b.wrapped && rest > 0) {
        std::int32_t from = l.c0, to = l.c1, spaces = 0, gaps = 0;
        while (to > from && (c[std::size_t(to) - 1].kind == Cluster::space || c[std::size_t(to) - 1].kind == Cluster::hidden)) --to;
        if (l.hang) --to;                         // the text before it reaches the edge
        for (std::int32_t i = from; i < to; ++i) if (c[std::size_t(i)].kind == Cluster::tab) from = i + 1;
        for (std::int32_t i = from; i + 1 < to; ++i) { const Cluster& k = c[std::size_t(i)]; if (k.kind == Cluster::space) ++spaces; else if (k.ideograph || c[std::size_t(i) + 1].ideograph) ++gaps; }
        if (gaps && spaces) { l.space = float(std::min(rest / (spaces + gaps) * 2, rest / spaces)); l.ideograph = float((rest - double(l.space) * spaces) / gaps); }
        else if (gaps) l.ideograph = float(rest / gaps);
        else if (spaces) l.space = float(rest / spaces);
    }
    measure(a, l, above);
    return l;
}

// ---- where the clusters of a line are -----------------------------------------------------------------------------------

std::vector<Piece> Layout::arrange(const LineBox& l) {
    const auto& c = l.shaped->clusters;
    std::vector<std::int32_t> order;
    std::vector<std::uint8_t> level;
    order.reserve(std::size_t(l.c1 - l.c0));
    std::uint8_t base = l.shaped->rtl ? 1 : 0, high = 0, lowOdd = 255;
    for (std::int32_t i = l.c0; i < l.c1; ++i) { order.push_back(i); level.push_back(c[std::size_t(i)].level); }
    std::int32_t tail = std::int32_t(order.size());                                  // UAX #9 L1
    while (tail > 0 && (c[std::size_t(l.c0 + tail) - 1].kind != Cluster::text && c[std::size_t(l.c0 + tail) - 1].kind != Cluster::picture)) level[std::size_t(--tail)] = base;
    const std::int32_t solid = l.c0 + tail, inside = solid - (l.hang ? 1 : 0);
    for (std::size_t i = 0; i < level.size(); ++i) if (c[std::size_t(l.c0) + i].kind == Cluster::tab) level[i] = base;
    for (std::uint8_t v : level) { high = std::max(high, v); if (v & 1) lowOdd = std::min(lowOdd, v); }
    for (int v = high; v >= lowOdd && v > 0; --v) for (std::size_t i = 0; i < level.size();) {
        if (level[i] < v) { ++i; continue; }
        std::size_t j = i;
        while (j < level.size() && level[j] >= v) ++j;
        std::reverse(order.begin() + std::ptrdiff_t(i), order.begin() + std::ptrdiff_t(j));
        std::reverse(level.begin() + std::ptrdiff_t(i), level.begin() + std::ptrdiff_t(j));
        i = j;
    }
    std::vector<float> tabs(l.tabs);
    std::vector<std::int32_t> tabAt;
    for (std::int32_t i = l.c0; i < l.c1; ++i) if (c[std::size_t(i)].kind == Cluster::tab) tabAt.push_back(i);
    std::int32_t stretch = l.c0;
    if (!tabAt.empty()) stretch = tabAt.back() + 1;
    std::vector<Piece> out;
    out.reserve(order.size());
    float u = 0;
    auto advance = [&](std::int32_t i) {
        const Cluster& k = c[std::size_t(i)];
        float w = k.advance;
        if (k.kind == Cluster::tab) for (std::size_t t = 0; t < tabAt.size() && t < tabs.size(); ++t) if (tabAt[t] == i) w = tabs[t];
        if (i >= stretch && i + 1 < inside) { if (k.kind == Cluster::space) w += l.space; else if (k.kind != Cluster::tab && (k.ideograph || c[std::size_t(i) + 1].ideograph)) w += l.ideograph; }
        return w;
    };
    if (l.shaped->rtl) for (std::int32_t i = solid; i < l.c1; ++i) u -= advance(i);   // trailing spaces hang out on the left
    for (std::int32_t i : order) { float w = advance(i); out.push_back({i, u, w}); u += w; }
    return out;
}
std::vector<float> Layout::stops(const LineBox& l) {
    const auto& c = l.shaped->clusters;
    std::vector<float> s(std::size_t(l.to - l.from) + 1, -1e9f);
    auto pieces = arrange(l);
    float end = 0;
    bool any = false;
    for (const Piece& p : pieces) {
        const Cluster& k = c[std::size_t(p.cluster)];
        bool back = k.level & 1 && k.kind != Cluster::tab;
        std::int32_t i = k.from - l.from;
        bool firstOf = p.cluster == l.c0 || c[std::size_t(p.cluster) - 1].from != k.from;
        if (firstOf) for (std::int32_t j = 0; j < k.length && i + j < std::int32_t(s.size()); ++j) { float f = float(j) / float(k.length) * p.advance; s[std::size_t(i + j)] = back ? p.u + p.advance - f : p.u + f; }
        if (p.cluster == l.c1 - 1) { end = back ? p.u : p.u + p.advance; any = true; }
    }
    if (!any && l.shaped->rtl) end = 0;
    s.back() = end;
    for (std::size_t i = s.size(); i-- > 0;) if (s[i] < -1e8f) s[i] = i + 1 < s.size() ? s[i + 1] : end;
    return s;
}

}  // namespace wr
