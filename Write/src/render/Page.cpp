// One page on a canvas: the same code for the screen, pictures, print and PDF (PRN-1).
#include "Skia.h"
#include "core/Text.h"
#include "layout/Lines.h"
#include "include/core/SkAnnotation.h"
#include "include/core/SkData.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkTextBlob.h"
#include "include/docs/SkPDFDocument.h"
#include "include/effects/SkDashPathEffect.h"
#include <algorithm>
#include <cmath>

namespace wr {
namespace {

struct Painter {
    SkCanvas& c;
    const Layout& layout;
    const PageLook& look;
    const Tags* tags;
    double width = 0;                             // of the page

    std::uint32_t ink(std::int32_t rgb, std::uint32_t automatic = 0) const { std::uint32_t v = rgb < 0 ? automatic : std::uint32_t(rgb); return look.dark ? adaptColor(v) : v; }
    SkPaint fill(std::uint32_t rgb, double alpha = 1) const { SkPaint p; p.setAntiAlias(true); p.setColor(opaque(rgb)); p.setAlphaf(float(alpha)); return p; }
    Rect at(Writing w, double u, double v, double du, double dv) const { return Layout::physical(w, width, u, v, du, dv); }
    void box(Writing w, double u, double v, double du, double dv, std::uint32_t rgb) const { if (du > 0 && dv > 0) c.drawRect(skRect(at(w, u, v, du, dv)), fill(rgb)); }
    SkPoint point(Writing w, double u, double v) const { return w == Writing::horizontal ? SkPoint::Make(float(u), float(v)) : SkPoint::Make(float(w == Writing::verticalRl ? width - v : v), float(u)); }
    // A straight line with the width in the middle.
    void rule(Writing w, double u0, double v0, double u1, double v1, double thick, std::uint32_t rgb, std::vector<float> dash = {}) const {
        SkPaint p = fill(rgb);
        p.setStyle(SkPaint::kStroke_Style);
        p.setStrokeWidth(float(std::max(thick, look.scale > 0 ? 0.75 / look.scale : 0)));
        if (!dash.empty()) p.setPathEffect(SkDashPathEffect::Make(SkSpan(dash.data(), dash.size()), 0));
        c.drawLine(point(w, u0, v0), point(w, u1, v1), p);
    }
    void border(Writing w, double u0, double v0, double u1, double v1, std::int32_t style, std::uint32_t rgb, double out) const {        // out: which way the second line of a double one goes
        auto line = [&](double shift, double t, std::vector<float> dash = {}) { bool flat = v0 == v1; rule(w, u0 + (flat ? 0 : shift), v0 + (flat ? shift : 0), u1 + (flat ? 0 : shift), v1 + (flat ? shift : 0), t, rgb, std::move(dash)); };
        switch (style) {
            case 1: line(out, 2); break;
            case 2: line(out * 1.5, 3); break;
            case 3: line(out / 2, 1, {1, 1}); break;
            case 4: line(out / 2, 1, {2, 2}); break;
            case 5: line(out / 2, 1, {3, 3}); break;
            case 6: line(out * 0.5, 1); line(out * 2.5, 1); break;
            case 7: line(out, 2); line(out * 3.5, 1); break;
            case 8: line(out * 0.5, 1); line(out * 2.5, 1); line(out * 4.5, 1); break;
            case 9: line(out * 0.5, 1); line(out * 3, 2); break;
            case 10: line(out / 4, 0.5); break;
            case 11: line(out / 8, 0.25); break;
            default: line(out / 2, 1);
        }
    }

    // ---- text -------------------------------------------------------------------------------------------------------------
    struct Glyphs { const GlyphRun* run = nullptr; std::vector<std::uint16_t> id; std::vector<SkPoint> pos; std::string utf8; std::vector<std::uint32_t> cluster; };
    void flush(Glyphs& g, const SkPaint& p) const {
        if (!g.id.empty()) {
            SkTextBlobBuilder b;
            const int n = int(g.id.size());
            if (tags && !g.utf8.empty()) {
                const auto& r = b.allocRunTextPos(g.run->face->font, n, int(g.utf8.size()));
                std::copy(g.id.begin(), g.id.end(), r.glyphs);
                std::copy(g.pos.begin(), g.pos.end(), r.points());
                std::copy(g.utf8.begin(), g.utf8.end(), r.utf8text);
                std::copy(g.cluster.begin(), g.cluster.end(), r.clusters);
            } else {
                const auto& r = b.allocRunPos(g.run->face->font, n);
                std::copy(g.id.begin(), g.id.end(), r.glyphs);
                std::copy(g.pos.begin(), g.pos.end(), r.points());
            }
            c.drawTextBlob(b.make(), 0, 0, p);
        }
        g = {};
    }
    // Clusters of a shaped text. u, v: the start of the line and its baseline (in vertical writing, its middle).
    void text(const Shaped& s, const std::vector<Piece>& pieces, Writing w, double u, double v, std::int32_t color, double dx = 0, double dy = 0, const std::u16string* source = nullptr) const {
        const bool vertical = w != Writing::horizontal;
        SkPoint o = point(w, u, v);
        o.offset(float(dx), float(dy));
        for (int pass = 0; pass < (vertical ? 2 : 1); ++pass) {                       // sideways, then upright
            if (vertical && pass == 0) { c.save(); c.translate(o.x(), o.y()); c.rotate(90); }
            Glyphs g;
            SkPaint paint;
            for (const Piece& p : pieces) {
                const Cluster& k = s.clusters[std::size_t(p.cluster)];
                if (k.tate || k.run < 0) continue;
                const GlyphRun& r = s.runs[std::size_t(k.run)];
                const Look& l = s.looks[k.look];
                if (vertical && r.upright != (pass == 1)) continue;
                if (g.run && (g.run != &r)) flush(g, paint);
                paint = fill(ink(color == -2 ? l.color : color), l.alpha);
                g.run = &r;
                auto value = k.object < 0 ? s.values.end() : s.values.find(p.cluster);
                if (tags && source && (value != s.values.end() || (k.object < 0 && std::size_t(k.from + k.length) <= source->size()))) { for (int i = 0; i < k.glyphs; ++i) g.cluster.push_back(std::uint32_t(g.utf8.size())); g.utf8 += toUtf8(value != s.values.end() ? std::u16string_view(value->second) : std::u16string_view(*source).substr(std::size_t(k.from), k.length)); }
                else if (tags) { for (int i = 0; i < k.glyphs; ++i) g.cluster.push_back(std::uint32_t(g.utf8.size())); if (!g.utf8.empty() || k.glyphs) g.utf8 += ' '; }
                for (std::int32_t i = k.glyph; i < k.glyph + k.glyphs; ++i) {
                    float x = r.x[std::size_t(i)], y = r.y[std::size_t(i)];
                    g.id.push_back(r.glyphs[std::size_t(i)]);
                    if (!vertical) g.pos.push_back({o.x() + p.u + x, o.y() + y - float(l.raise())});
                    else if (pass == 0) g.pos.push_back({p.u + x, y + float((r.ascent - r.descent) / 2 - l.raise())});
                    else {
                        float em = float(l.drawnSize()), wide = em;
                        SkGlyphID id = r.glyphs[std::size_t(i)];
                        r.face->font.getWidths(SkSpan(&id, 1), SkSpan(&wide, 1));
                        g.pos.push_back({o.x() - wide / 2 + x + float(l.raise()), o.y() + p.u + y + em * float(r.ascent / std::max(0.01, r.ascent + r.descent))});
                    }
                }
            }
            flush(g, paint);
            if (vertical && pass == 0) c.restore();
        }
        if (vertical) for (const Piece& p : pieces) {
            const Cluster& k = s.clusters[std::size_t(p.cluster)];
            if (!k.tate) continue;
            const Shaped& in = *s.insides[std::size_t(k.run)];
            const Look& l = s.looks[k.look];
            double wide = in.width(), f = std::min(1.0, l.drawnSize() * 1.1 / std::max(0.1, wide));
            c.save();
            c.translate(o.x(), o.y() + p.u + float(l.drawnSize() / 2));
            c.scale(float(f), 1);
            text(in, plain(in), Writing::horizontal, -wide / 2, (in.ascent - in.descent) / 2, color == -2 ? l.color : color, 0, 0, &in.text);
            c.restore();
        }
    }
    static std::vector<Piece> plain(const Shaped& s) { std::vector<Piece> v; float u = 0; for (std::size_t i = 0; i < s.clusters.size(); ++i) { v.push_back({std::int32_t(i), u, s.clusters[i].advance}); u += s.clusters[i].advance; } return v; }

    void band(const LineBox& l, const std::vector<Piece>& pieces, const std::function<std::int64_t(const Cluster&, const Look&)>& value, const std::function<void(double, double, std::int64_t, const Look&)>& draw) const {
        double u0 = 0, u1 = 0;
        std::int64_t now = -1;
        std::uint16_t k = 0;
        for (std::size_t i = 0; i <= pieces.size(); ++i) {
            std::int64_t v = -1;
            const Cluster* x = i < pieces.size() ? &l.shaped->clusters[std::size_t(pieces[i].cluster)] : nullptr;
            if (x) v = value(*x, l.shaped->looks[x->look]);
            if (v != now || !x) { if (now >= 0 && u1 > u0) draw(u0, u1, now, l.shaped->looks[k]); now = v; if (x) { u0 = pieces[i].u; k = x->look; } }
            if (x) u1 = pieces[i].u + pieces[i].advance;
        }
    }
    void line(const LineBox& l, bool dim) const {
        const Shaped& s = *l.shaped;
        const Writing w = l.writing;
        const bool vertical = w != Writing::horizontal;
        auto pieces = Layout::arrange(l);
        const double base = l.v + l.baseline;
        // Trailing spaces: no underline and no background beyond the text.
        std::int32_t solid = l.c1;
        while (solid > l.c0 && s.clusters[std::size_t(solid) - 1].kind != Cluster::text && s.clusters[std::size_t(solid) - 1].kind != Cluster::picture) --solid;
        std::vector<Piece> shown;
        for (const Piece& p : pieces) if (p.cluster < solid) shown.push_back(p);
        bool backs = false, marks = false;
        for (const Look& k : s.looks) { backs = backs || k.back >= 0 || k.highlight >= 0; marks = marks || k.underline || k.strike || k.shadow || k.emphasis; }
        if (backs) for (int layer = 0; layer < 2; ++layer)
            band(l, shown, [&](const Cluster&, const Look& k) { return std::int64_t(layer ? k.highlight : k.back); },
                 [&](double a, double b, std::int64_t v, const Look&) { box(w, l.u + a, base - l.ascent, b - a, l.ascent + l.descent, ink(std::int32_t(v))); });
        if (look.references && !tags) band(l, shown, [&](const Cluster& k, const Look&) { return std::int64_t(k.object >= 0 && k.kind != Cluster::picture ? k.object : -1); },
                 [&](double a, double b, std::int64_t, const Look&) { box(w, l.u + a, base - l.ascent, b - a, l.ascent + l.descent, look.dark ? 0x3A4250 : 0xE4EAF4); });
        if (marks) for (std::size_t i = 0; i < s.looks.size(); ++i) if (s.looks[i].shadow) {
            std::vector<Piece> some;
            for (const Piece& p : shown) if (s.clusters[std::size_t(p.cluster)].look == i) some.push_back(p);
            double by = std::max(0.6, s.looks[i].drawnSize() / 14);
            if (!some.empty()) text(s, some, w, l.u, base, s.looks[i].shadowColor < 0 ? 0xB0B0B0 : s.looks[i].shadowColor, by, by);
        }
        text(s, shown, w, l.u, base, -2, 0, 0, &l.paragraph->text);
        if (l.hyphen && !shown.empty()) {
            ShapedPtr h;
            hyphenWidth(s, s.clusters[std::size_t(solid) - 1].look, &h);
            text(*h, plain(*h), w, l.u + shown.back().u + shown.back().advance, base, -2);
        }
        if (l.label) text(*l.label, plain(*l.label), w, l.labelU, base, -2, 0, 0, &l.label->text);
        if (marks) {
            band(l, shown, [&](const Cluster& k, const Look& x) -> std::int64_t { return !x.underline || (x.underline == 2 && k.kind != Cluster::text) || k.kind == Cluster::picture ? -1 : std::int64_t(x.underline) << 32 | std::uint32_t(std::max(0, x.underlineColor < 0 ? x.color : x.underlineColor)) ; },
                 [&](double a, double b, std::int64_t v, const Look& x) {
                     double t = std::max(0.4, x.drawnSize() / 18), at = vertical ? base - l.ascent + t : base + std::max(t * 1.5, l.descent * 0.45);
                     std::uint32_t rgb = ink(std::int32_t(v & 0xFFFFFF));
                     std::int32_t style = std::int32_t(v >> 32);
                     if (style == 3) { rule(w, l.u + a, at, l.u + b, at, t * 0.8, rgb); rule(w, l.u + a, at + t * 2, l.u + b, at + t * 2, t * 0.8, rgb); }
                     else rule(w, l.u + a, at, l.u + b, at, t, rgb, style == 4 ? std::vector<float>{float(t * 2), float(t * 1.5)} : std::vector<float>{});
                 });
            band(l, shown, [&](const Cluster& k, const Look& x) -> std::int64_t { return x.strike && k.kind != Cluster::picture ? std::int64_t(x.strikeColor < 0 ? std::max(0, x.color) : x.strikeColor) : -1; },
                 [&](double a, double b, std::int64_t v, const Look& x) { double at = vertical ? base : base - x.drawnSize() * 0.3 - x.raise(); rule(w, l.u + a, at, l.u + b, at, std::max(0.4, x.drawnSize() / 18), ink(std::int32_t(v))); });
            for (const Piece& p : shown) {
                const Cluster& k = s.clusters[std::size_t(p.cluster)];
                const Look& x = s.looks[k.look];
                if (!x.emphasis || k.kind != Cluster::text) continue;
                double z = x.drawnSize(), up = w == Writing::verticalLr ? base + l.descent + z * 0.22 : base - l.ascent - z * 0.2;
                SkPoint m = point(w, l.u + p.u + p.advance / 2, up);
                SkPaint q = fill(ink(x.color));
                if (x.emphasis == 3) { q.setStyle(SkPaint::kStroke_Style); q.setStrokeWidth(float(z / 24)); }
                if (x.emphasis == 1) { c.save(); c.translate(m.x(), m.y()); c.rotate(45); c.drawOval(SkRect::MakeLTRB(float(-z * 0.13), float(-z * 0.065), float(z * 0.13), float(z * 0.065)), q); c.restore(); }
                else c.drawCircle(m, float(z * 0.1), q);
            }
        }
        for (const RubyGroup& g : s.ruby) {
            double a = 1e9, b = -1e9;
            for (const Piece& p : pieces) if (p.cluster >= g.first && p.cluster < g.last) { a = std::min<double>(a, p.u); b = std::max<double>(b, p.u + p.advance); }
            if (b <= a) continue;
            auto r = plain(*g.text);
            double wide = g.text->width(), free = std::max(0.0, b - a - wide), start = a + (g.align == 0 ? free / 2 : g.align == 3 ? free : 0);
            if (g.align == 1 && !r.empty()) { double gap = free / double(r.size()); for (std::size_t i = 0; i < r.size(); ++i) r[i].u += float(gap * (double(i) + 0.5)); }
            double half = (g.text->ascent + g.text->descent) / 2;
            double at = !vertical ? base - l.ascent - g.text->descent * 0.6 : w == Writing::verticalRl ? base - l.ascent - half : base + l.descent + half;
            text(*g.text, r, w, l.u + start, at, s.looks[s.clusters[std::size_t(g.first)].look].color);
        }
        if (look.pictures) for (const Piece& p : pieces) {
            const Cluster& k = s.clusters[std::size_t(p.cluster)];
            if (k.kind != Cluster::picture || k.object < 0) continue;
            const Object& o = *l.paragraph->objects[std::size_t(k.object)];
            Rect r;
            if (!vertical) r = {l.u + p.u, base - o.height, o.width, o.height};
            else { SkPoint m = point(w, l.u + p.u, base); r = {m.x() - o.width / 2, m.y(), o.width, o.height}; }
            auto i = layout.document().assets.find(o.asset);
            if (tags) if (auto t = tags->ids.find(o.id); t != tags->ids.end()) SkPDF::SetNodeId(&c, t->second);
            if (i == layout.document().assets.end() || !paintAsset(c, i->second, r, 3, o.crop, o.rotation)) { SkPaint q = fill(0x999999); q.setStyle(SkPaint::kStroke_Style); q.setStrokeWidth(0.5f); c.drawRect(skRect(r), q); }
            if (tags) if (auto t = tags->ids.find(l.paragraph->id); t != tags->ids.end()) SkPDF::SetNodeId(&c, t->second);
        }
        tabs(l, pieces);
        if (look.invisibles && !dim) invisible(l, pieces);
    }
    void tabs(const LineBox& l, const std::vector<Piece>& pieces) const {
        Props e = layout.document().settings.defaults;
        e.merge(*l.paragraph->props);
        const auto& stops = e.tabs();
        if (stops.empty()) return;
        const double grey = l.box0;
        for (const Tab& t : stops) if (t.align == 5) rule(l.writing, grey + t.at, l.v, grey + t.at, l.v + l.height, 0.5, ink(-1));
        for (const Piece& p : pieces) {
            const Cluster& k = l.shaped->clusters[std::size_t(p.cluster)];
            if (k.kind != Cluster::tab || p.advance < 2) continue;
            double from = l.u + p.u - l.box0;
            const Tab* stop = nullptr;
            for (const Tab& t : stops) if (t.align != 5 && t.at > from + 0.01) { stop = &t; break; }
            if (!stop || stop->leader.empty() || stop->leader == u" ") continue;
            ShapedPtr one = shapeText(stop->leader, l.shaped->looks[k.look], l.writing != Writing::horizontal);
            double w = one->width();
            if (w < 0.5) continue;
            auto cell = plain(*one);
            double base = l.v + l.baseline, end = l.u + p.u + p.advance - 1;            // on a common raster, so that lines agree
            for (double u = std::ceil((l.u + p.u + 1) / w) * w; u + w <= end; u += w) text(*one, cell, l.writing, u, base, -2);
        }
    }
    void invisible(const LineBox& l, const std::vector<Piece>& pieces) const {
        const std::int32_t grey = 0x7A9CC6;
        Look k;
#if defined(__APPLE__)
        k.font = "Helvetica";
#endif
        auto sign = [&](const char16_t* t, double u, double size) { k.size = size; ShapedPtr s = shapeText(t, k); text(*s, plain(*s), l.writing, u, l.v + l.baseline, look.dark ? 0x9DB8DA : grey); return s->width(); };
        const auto& c = l.shaped->clusters;
        for (const Piece& p : pieces) {
            const Cluster& x = c[std::size_t(p.cluster)];
            double z = l.shaped->looks[x.look].size, u = l.u + p.u;
            if (x.kind == Cluster::space) sign(u"\u00B7", u + p.advance / 2 - z * 0.14, z);
            else if (x.kind == Cluster::tab) sign(u"\u2192", u + std::max(0.0, p.advance / 2 - z * 0.4), z * 0.8);
            else if (x.kind == Cluster::lineBreak) sign(u"\u21B5", u, z * 0.8);
            else if (x.kind == Cluster::softHyphen) sign(u"\u00AC", u, z * 0.8);
            else if (x.kind == Cluster::pageBreak || x.kind == Cluster::columnBreak) { double at = l.v + l.baseline - l.ascent / 3; rule(l.writing, u + 3, at, std::max(u + 24, l.box1), at, 0.75, std::uint32_t(grey), x.kind == Cluster::pageBreak ? std::vector<float>{4, 2} : std::vector<float>{1.5f, 1.5f}); }
        }
        if (l.last) sign(u"\u00B6", l.u + Layout::stops(l).back() + 1, l.shaped->looks.empty() ? 12 : l.shaped->looks.back().size * 0.9);
    }

    // ---- boxes -----------------------------------------------------------------------------------------------------------------
    void paragraph(const ParagraphBox& b, bool borders) const {
        Props e = layout.document().settings.defaults;
        e.merge(*b.paragraph->props);
        auto on = [&](int id) { return e.get(id) != 0; };
        if (!borders) { if (std::int32_t v = std::int32_t(e.get(prop::borderBack)); v >= 0) box(b.writing, b.u, b.v, b.width, b.height, ink(v)); return; }
        std::int32_t style = std::int32_t(e.get(prop::borderStyle));
        std::uint32_t rgb = ink(std::int32_t(e.get(prop::borderColor)));
        double u1 = b.u + b.width, v1 = b.v + b.height;
        if (on(prop::borderLeft)) border(b.writing, b.u, b.v, b.u, v1, style, rgb, 1);
        if (on(prop::borderRight)) border(b.writing, u1, b.v, u1, v1, style, rgb, -1);
        if (b.first && (on(prop::borderTop) || on(prop::borderInTop))) border(b.writing, b.u, b.v, u1, b.v, style, rgb, 1);
        if (b.last && (on(prop::borderBottom) || on(prop::borderInBottom))) border(b.writing, b.u, v1, u1, v1, style, rgb, -1);
    }
    void cells(const std::vector<CellBox>& v) const {
        for (const CellBox& b : v) { const Cell& x = b.table->rows[std::size_t(b.row)].cells[std::size_t(b.column)]; if (x.shading >= 0) box(b.writing, b.u, b.v, b.width, b.height, ink(x.shading)); }
        for (const CellBox& b : v) {
            const Cell& x = b.table->rows[std::size_t(b.row)].cells[std::size_t(b.column)];
            if (x.border <= 0) { if (look.invisibles || look.frames) { std::uint32_t g = look.dark ? 0x505860 : 0xC8D0D8; double u1 = b.u + b.width, v1 = b.v + b.height; rule(b.writing, b.u, b.v, u1, b.v, 0, g, {1, 2}); rule(b.writing, b.u, v1, u1, v1, 0, g, {1, 2}); rule(b.writing, b.u, b.v, b.u, v1, 0, g, {1, 2}); rule(b.writing, u1, b.v, u1, v1, 0, g, {1, 2}); } continue; }
            SkPaint p = fill(ink(x.borderColor));
            p.setStyle(SkPaint::kStroke_Style);
            p.setStrokeWidth(float(std::max(x.border, look.scale > 0 ? 0.75 / look.scale : 0)));
            p.setStrokeJoin(SkPaint::kMiter_Join);
            c.drawRect(skRect(at(b.writing, b.u, b.v, b.width, b.height)), p);
        }
    }
    void contents(const Page& p, bool margin, bool dim) const {
        auto node = [&](const std::string& id, int other) { if (tags) { auto i = tags->ids.find(id); SkPDF::SetNodeId(&c, i == tags->ids.end() ? other : i->second); } };
        if (dim) c.saveLayerAlphaf(nullptr, 0.45f);
        node("", SkPDF::NodeID::BackgroundArtifact);
        for (const ParagraphBox& b : p.boxes) paragraph(b, false);
        cells(p.cells);
        for (const ParagraphBox& b : p.boxes) paragraph(b, true);
        for (const Mark& m : p.marks) rule(m.writing, m.u0, m.v0, m.u1, m.v1, 0.5, ink(-1));
        for (const LineBox& l : p.lines) {
            if (margin) { if (tags) SkPDF::SetNodeId(&c, l.story == 1 ? SkPDF::NodeID::PaginationHeaderArtifact : SkPDF::NodeID::PaginationFooterArtifact); }
            else if (l.repeat) { if (tags) SkPDF::SetNodeId(&c, SkPDF::NodeID::PaginationArtifact); }
            else node(l.paragraph->id, SkPDF::NodeID::OtherArtifact);
            line(l, dim);
            if (tags) annotate(l);
        }
        if (dim) c.restore();
    }
    void annotate(const LineBox& l) const {
        const Paragraph& p = *l.paragraph;
        for (const Bookmark& b : p.bookmarks) if (b.first >= l.from && (b.first < l.to || (l.last && b.first == l.to))) {
            SkPoint at = point(l.writing, l.u, l.v);
            SkAnnotateNamedDestination(&c, at, SkData::MakeWithCString(b.name.c_str()).get());
        }
        std::int32_t at = 0;
        std::vector<Piece> pieces;
        for (const Run& r : p.runs) {
            std::int32_t a = std::max(at, l.from), b = std::min(at + r.length, l.to);
            at += r.length;
            if (!r.link || a >= b || r.link->target.empty() || (r.link->type != 1 && r.link->type != 3)) continue;
            if (pieces.empty()) pieces = Layout::arrange(l);
            double u0 = 1e9, u1 = -1e9;
            for (const Piece& q : pieces) { std::int32_t f = l.shaped->clusters[std::size_t(q.cluster)].from; if (f >= a && f < b) { u0 = std::min<double>(u0, q.u); u1 = std::max<double>(u1, q.u + q.advance); } }
            if (u1 <= u0) continue;
            SkRect box = skRect(this->at(l.writing, l.u + u0, l.v, u1 - u0, l.height));
            auto data = SkData::MakeWithCString(r.link->target.c_str());
            if (r.link->type == 1) SkAnnotateRectWithURL(&c, box, data.get()); else SkAnnotateLinkToDestination(&c, box, data.get());
        }
    }
};

}  // namespace

void paintPage(SkCanvas& c, const Layout& l, std::int32_t i, const PageLook& look, const Tags* tags) {
    const Page& p = l.page(i);
    Painter a{c, l, look, tags, p.width};
    if (look.paper >= 0) c.drawRect(SkRect::MakeWH(float(p.width), float(p.height)), a.fill(look.dark ? 0x1E1E1E : std::uint32_t(look.paper)));
    c.save();
    c.clipRect(SkRect::MakeWH(float(p.width), float(p.height)));
    auto pictures = [&](bool behind) {
        if (!look.pictures) return;
        for (const PagePicture& x : l.document().pictures) if (x.behind == behind && showsPicture(l.document(), p, x)) {
            if (tags) { auto t = tags->ids.find(x.id); SkPDF::SetNodeId(&c, t == tags->ids.end() ? SkPDF::NodeID::OtherArtifact : t->second); }
            auto f = l.document().assets.find(x.asset);
            if (f != l.document().assets.end()) paintAsset(c, f->second, {x.x, x.y, x.width, x.height}, x.mode, x.crop, x.rotation);
        }
    };
    pictures(true);
    if (look.frames) {
        SkPaint q = a.fill(look.dark ? 0x4A5564 : 0xB8C4D4);
        q.setStyle(SkPaint::kStroke_Style);
        q.setStrokeWidth(float(0.75 / look.scale));
        c.drawRect(skRect(p.text), q);
        const PageSetup& g = l.document().sections[std::size_t(p.section)]->page;
        if (!p.blank) { c.drawRect(SkRect::MakeLTRB(float(p.text.x), float(g.headerTop), float(p.text.right()), float(g.headerBottom)), q); c.drawRect(SkRect::MakeLTRB(float(p.text.x), float(p.height - g.footerTop), float(p.text.right()), float(p.height - g.footerBottom)), q); }
    }
    a.contents(*l.margins(i), true, look.dimMargins);
    a.contents(p, false, false);
    pictures(false);
    if (tags) SkPDF::SetNodeId(&c, 0);
    c.restore();
}
void paintComposition(SkCanvas& c, const Layout& l, const Page& p, const PageLook& look, const Shaped& s, const LineBox& in, double u, double v, Range clause) {
    Painter a{c, l, look, nullptr, p.width};
    const bool vertical = in.writing != Writing::horizontal;
    double top = in.v + v + in.baseline - in.ascent, high = in.ascent + in.descent, w = s.width();
    a.box(in.writing, u, top, w, high, look.dark ? 0x1E1E1E : look.paper >= 0 ? std::uint32_t(look.paper) : 0xFFFFFF);
    a.text(s, Painter::plain(s), in.writing, u, in.v + v + in.baseline, -2);
    // Under the text, and in vertical text at its right.
    double at = !vertical ? top + high - 0.5 : in.writing == Writing::verticalRl ? top + 0.5 : top + high - 0.5;
    a.rule(in.writing, u, at, u + w, at, 1, a.ink(-1));
    double from = u, to = u;
    for (const Cluster& k : s.clusters) { if (k.from < clause.first) from += k.advance; if (k.from < clause.last) to += k.advance; }
    if (to > from) a.rule(in.writing, from, at + (in.writing == Writing::verticalRl ? 0.5 : -0.5), to, at + (in.writing == Writing::verticalRl ? 0.5 : -0.5), 2, a.ink(-1));
}
void paintShaped(SkCanvas& c, const Shaped& s, double x, double baseline, SkColor color) {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(color);
    for (const Piece& k : Painter::plain(s)) {
        const Cluster& x1 = s.clusters[std::size_t(k.cluster)];
        if (x1.run < 0) continue;
        const GlyphRun& r = s.runs[std::size_t(x1.run)];
        SkTextBlobBuilder b;
        const auto& n = b.allocRunPos(r.face->font, x1.glyphs);
        for (int i = 0; i < x1.glyphs; ++i) { n.glyphs[i] = r.glyphs[std::size_t(x1.glyph + i)]; n.points()[i] = {float(x) + k.u + r.x[std::size_t(x1.glyph + i)], float(baseline) + r.y[std::size_t(x1.glyph + i)]}; }
        c.drawTextBlob(b.make(), 0, 0, p);
    }
}

}  // namespace wr
