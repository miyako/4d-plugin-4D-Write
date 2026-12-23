#include "Ui.h"
#include "core/Text.h"
#include "include/core/SkPath.h"
#include "include/utils/SkParsePath.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace wr::ui {

Theme Theme::of(bool dark, bool contrast) {
    Theme t{};
    t.dark = dark;
    t.contrast = contrast;
    if (dark) {
        t.chromeBackground = 0x25282D; t.chromeSurface = 0x2F3339; t.chromeBorder = 0x454B54; t.chromeText = 0xECEEF1; t.chromeAccent = 0x6FA8FF;
        t.chromeMuted = 0xA9B0BA; t.chromeHover = 0x3C424B; t.chromeOnAccent = 0x101418; t.chromeField = 0x1C1F23;
        t.rulerTick = 0x9BA3AE; t.selectionFill = 0x5B9BFF; t.selectionInactive = 0x8A919B; t.referenceBackground = 0x4C5666; t.invisibleGlyph = 0x6FA8FF;
        t.canvasBackground = 0x16181B; t.error = 0xFF8A80;
    } else {
        t.chromeBackground = 0xF5F6F8; t.chromeSurface = 0xFFFFFF; t.chromeBorder = 0xD3D7DD; t.chromeText = 0x1D2127; t.chromeAccent = 0x1A5FD0;
        t.chromeMuted = 0x59616C; t.chromeHover = 0xE4E8EE; t.chromeOnAccent = 0xFFFFFF; t.chromeField = 0xFFFFFF;
        t.rulerTick = 0x6A7380; t.selectionFill = 0x3D86F5; t.selectionInactive = 0x9AA2AD; t.referenceBackground = 0xDCE6F5; t.invisibleGlyph = 0x4A7FD0;
        t.canvasBackground = 0xE3E6EB; t.error = 0xB3261E;
    }
    t.pageBackground = 0xFFFFFF;                  // also in the dark appearance (UI-10)
    t.pageDimmed = 0x1E1E1E;
    t.pageShadow = 0x000000;
    if (contrast) {
        t.chromeBackground = t.chromeSurface = t.chromeField = dark ? 0x000000 : 0xFFFFFF;
        t.chromeBorder = t.chromeMuted = t.chromeText = t.rulerTick = dark ? 0xFFFFFF : 0x000000;
        t.chromeAccent = dark ? 0xFFE24A : 0x0037A8;
        t.chromeOnAccent = dark ? 0x000000 : 0xFFFFFF;
        t.chromeHover = dark ? 0x333333 : 0xD8D8D8;
    }
    return t;
}
std::vector<std::pair<const char*, std::uint32_t>> tokens(const Theme& t) {
    return {{"chrome.background", t.chromeBackground}, {"chrome.surface", t.chromeSurface}, {"chrome.border", t.chromeBorder}, {"chrome.text", t.chromeText},
        {"chrome.accent", t.chromeAccent}, {"chrome.muted", t.chromeMuted}, {"chrome.hover", t.chromeHover}, {"chrome.onAccent", t.chromeOnAccent}, {"chrome.field", t.chromeField},
        {"ruler.tick", t.rulerTick}, {"selection.fill", t.selectionFill}, {"selection.inactive", t.selectionInactive}, {"reference.background", t.referenceBackground},
        {"invisible.glyph", t.invisibleGlyph}, {"canvas.background", t.canvasBackground}, {"page.background", t.pageBackground}, {"page.dimmed", t.pageDimmed}};
}

// ---- painting ------------------------------------------------------------------------------------------------------------

static SkPaint paint(std::uint32_t rgb, double alpha = 1) {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(opaque(rgb));
    p.setAlphaf(float(alpha));
    return p;
}
void Pen::fill(const Rect& r, std::uint32_t rgb, double radius, double alpha) { if (radius > 0) c.drawRoundRect(skRect(r), float(radius), float(radius), paint(rgb, alpha)); else c.drawRect(skRect(r), paint(rgb, alpha)); }
void Pen::frame(const Rect& r, std::uint32_t rgb, double radius, double width) {
    SkPaint p = paint(rgb);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(float(width));
    SkRect q = skRect(r);
    q.inset(float(width / 2), float(width / 2));
    c.drawRoundRect(q, float(radius), float(radius), p);
}
void Pen::line(double x0, double y0, double x1, double y1, std::uint32_t rgb, double width) { SkPaint p = paint(rgb); p.setStrokeWidth(float(width)); c.drawLine(float(x0), float(y0), float(x1), float(y1), p); }

namespace {
ShapedPtr shaped(const std::string& s, double size, bool bold) {                       // the same words come back with every frame
    static std::unordered_map<std::string, ShapedPtr> cache;
    static std::mutex lock;
    std::string key = std::to_string(size) + (bold ? "b" : "n") + s;
    std::lock_guard g(lock);
    if (auto i = cache.find(key); i != cache.end()) return i->second;
    if (cache.size() > 4000) cache.clear();
    Look l;
#if defined(_WIN32)
    l.font = "Segoe UI";
#elif defined(__APPLE__)
    l.font = "Helvetica Neue";
#else
    l.font = "DejaVu Sans";
#endif
    l.size = size;
    l.bold = bold;
    return cache[key] = shapeText(toUtf16(s), l);
}
}
double textWidth(const std::string& s, double size, bool bold) { return s.empty() ? 0 : shaped(s, size, bold)->width(); }
void Pen::text(const std::string& s, const Rect& box, std::uint32_t rgb, double size, int align, bool bold) {
    if (s.empty() || box.width <= 0) return;
    ShapedPtr p = shaped(s, size, bold);
    double w = p->width();
    if (w > box.width + 0.5) {
        std::u16string u = toUtf16(s);
        std::size_t lo = 0, hi = u.size();
        while (lo < hi) { std::size_t m = (lo + hi + 1) / 2; if (textWidth(toUtf8(u.substr(0, std::size_t(clusterStart(u, std::int32_t(m))))) + "\u2026", size, bold) <= box.width) lo = m; else hi = m - 1; }
        p = shaped(toUtf8(u.substr(0, std::size_t(clusterStart(u, std::int32_t(lo))))) + "\u2026", size, bold);
        w = p->width();
        if (w > box.width + 0.5) return;
    }
    double x = align == 1 ? box.x + (box.width - w) / 2 : align == 2 ? box.right() - w : box.x;
    paintShaped(c, *p, x, box.y + box.height / 2 + size * 0.355, opaque(rgb));
}

// Line icons on a grid of 20, drawn for this plug-in. "f:" fills instead.
static const std::unordered_map<std::int32_t, const char*>& icons() {
    static const std::unordered_map<std::int32_t, const char*> m{
        {1, "M5 8H12.5A3.5 3.5 0 0 1 12.5 15H8 M8 4.5L4.5 8L8 11.5"},
        {2, "M15 8H7.5A3.5 3.5 0 0 0 7.5 15H12 M12 4.5L15.5 8L12 11.5"},
        {3, "M6 4L13 13.5 M14 4L7 13.5 M5.5 13A2 2 0 1 0 5.5 17A2 2 0 1 0 5.5 13 M14.5 13A2 2 0 1 0 14.5 17A2 2 0 1 0 14.5 13"},
        {4, "M7.5 7.5H15.5V16.5H7.5Z M12.5 7.5V3.5H4.5V12.5H7.5"},
        {5, "M7 4.5H4.5V16.5H15.5V4.5H13 M7 3H13V6H7Z M7.5 10H12.5 M7.5 13H12.5"},
        {101, "M5 3H11.5L15 6.5V17H5Z M11.5 3V6.5H15"},
        {102, "M3 16V5H8L9.5 7H16V9 M3 16L5.5 9H18L15.5 16Z"},
        {103, "M4 4H13.5L16 6.5V16H4Z M7 4V8H12.5V4 M7 16V11.5H13V16"},
        {108, "M6 7V3.5H14V7 M6 14H3.5V7H16.5V14H14 M6 11.5H14V17H6Z"},
        {208, "M9 4A5 5 0 1 0 9 14A5 5 0 1 0 9 4 M12.7 12.7L17 17"},
        {316, "M9.5 17V4H15 M12.5 4V17 M9.5 4H8A3.2 3.2 0 0 0 8 10.5H9.5"},
        {407, "M4 5.5H16V14.5H4Z M7 8.5V11.5 M10 8.5V11.5 M13 8.5V11.5"},
        {413, "M8.5 11.5L11.5 8.5 M9 6.5L11 4.5A3.2 3.2 0 0 1 15.5 9L13.5 11 M11 13.5L9 15.5A3.2 3.2 0 0 1 4.5 11L6.5 9"},
        {502, "M6.5 4H10.5A3 3 0 0 1 10.5 10H6.5Z M6.5 10H11.3A3.2 3.2 0 0 1 11.3 16.4H6.5Z"},
        {503, "M8 4H14 M6 16H12 M11.5 4L8.5 16"},
        {521, "M6 3.5V9.5A4 4 0 0 0 14 9.5V3.5 M5 16.5H15"},
        {505, "M4 10H16 M13.5 6.5A3.5 2.8 0 0 0 6.5 7.2C6.8 9 13 10.5 13.5 13A3.6 2.9 0 0 1 6.3 13.4"},
        {504, "M6 5H13 M9.5 5V14 M8 7H15 M11.5 7V16"},
        {506, "M4 7L10 16 M10 7L4 16 M12.5 4.2A1.7 1.7 0 0 1 15.8 5C15.8 6.4 12.5 7 12.5 8.5H16"},
        {507, "M4 4L10 13 M10 4L4 13 M12.5 12.2A1.7 1.7 0 0 1 15.8 13C15.8 14.4 12.5 15 12.5 16.5H16"},
        {711, "M3.5 5H16.5 M3.5 8.5H11.5 M3.5 12H16.5 M3.5 15.5H11.5"},
        {712, "M3.5 5H16.5 M6 8.5H14 M3.5 12H16.5 M6 15.5H14"},
        {713, "M3.5 5H16.5 M8.5 8.5H16.5 M3.5 12H16.5 M8.5 15.5H16.5"},
        {714, "M3.5 5H16.5 M3.5 8.5H16.5 M3.5 12H16.5 M3.5 15.5H16.5"},
        {721, "M9 5.5H16.5 M9 10H16.5 M9 14.5H16.5 M5 7V13 M3.5 8.2L5 6.7L6.5 8.2 M3.5 11.8L5 13.3L6.5 11.8"},
        {722, "M9 4.5H16.5 M9 10H16.5 M9 15.5H16.5 M5 5.5V14.5 M3.5 6.7L5 5.2L6.5 6.7 M3.5 13.3L5 14.8L6.5 13.3"},
        {723, "M9 3.5H16.5 M9 10H16.5 M9 16.5H16.5 M5 4V16 M3.5 5.2L5 3.7L6.5 5.2 M3.5 14.8L5 16.3L6.5 14.8"},
        {1024, "M8 5.5H16.5 M8 10H16.5 M8 14.5H16.5 M4.3 5.5H4.7 M4.3 10H4.7 M4.3 14.5H4.7"},
        {1012, "M8 5.5H16.5 M8 10H16.5 M8 14.5H16.5 M4.3 5.5H4.7 M4.3 10H4.7 M4.3 14.5H4.7"},
        {1005, "M4 4V16 M7 4H16V16H7"}, {1007, "M16 4V16 M13 4H4V16H13"}, {1015, "M4 4H16 M4 7V16H16V7"}, {1016, "M4 16H16 M4 13V4H16V13"},
        {1006, "M4 7.5H16 M4 4H16 M4 16H16"}, {1008, "M4 12.5H16 M4 4H16 M4 16H16"},
        {1009, "M4 4H16V16H4Z"}, {1010, "M4 8H16 M4 12H16"}, {1011, "M4 4H16V16H4Z M4 16L16 4"},
        {1031, "M10 5V14H15"}, {1032, "M10 5V14 M6 14H14"}, {1033, "M10 5V14H5"}, {1034, "M10 5V14 M6 14H14 M13 9.5H13.4"}, {1035, "M10 4V16"},
        {9001, "M7 4V16 M4.5 13.5L7 16L9.5 13.5 M14 4V16"},
        {9002, "M3.5 4.5H16.5V15.5H3.5Z M3.5 8H16.5 M3.5 11.8H16.5 M8 4.5V15.5 M12.2 4.5V15.5"},
        {801, "M4 13L7 5L10 13 M5 10.5H9 M10.5 14L12.5 16.5L16.5 9.5"},
        {314, "M4 6H16V14H4Z M7 10H13"},
        {-1, "M6 8L10 12L14 8"}, {-2, "M5 10L9 14L15.5 6"}, {-3, "M5.5 5.5L14.5 14.5 M14.5 5.5L5.5 14.5"}, {-4, "M8 6L12 10L8 14"}, {-5, "M5 6L9 10L5 14 M11 6L15 10L11 14"},
    };
    return m;
}
bool hasIcon(std::int32_t c) { return icons().count(c) != 0; }
void Pen::icon(std::int32_t command, const Rect& box, std::uint32_t rgb) {
    auto i = icons().find(command);
    if (i == icons().end()) return;
    static std::unordered_map<std::int32_t, SkPath> paths;
    auto [p, isNew] = paths.try_emplace(command);
    if (isNew) if (auto q = SkParsePath::FromSVGString(i->second)) p->second = *q;
    double k = std::min(box.width, box.height) / 20;
    c.save();
    c.translate(float(box.x + (box.width - 20 * k) / 2), float(box.y + (box.height - 20 * k) / 2));
    c.scale(float(k), float(k));
    SkPaint q = paint(rgb);
    q.setStyle(SkPaint::kStroke_Style);
    q.setStrokeWidth(command == 502 ? 2.f : 1.4f);
    q.setStrokeCap(SkPaint::kRound_Cap);
    q.setStrokeJoin(SkPaint::kRound_Join);
    c.drawPath(p->second, q);
    c.restore();
}

// ---- controls -----------------------------------------------------------------------------------------------------------

static constexpr double kPad = 7;
double fieldOffset(const Control& k, std::int32_t at) { return kPad - k.scroll + textWidth(toUtf8(toUtf16(k.text).substr(0, std::size_t(std::max(0, at))))); }
std::int32_t fieldPosition(const Control& k, double x) {
    std::u16string u = toUtf16(k.text);
    std::int32_t best = 0;
    double d = 1e9;
    for (std::int32_t at : textBreaks().graphemes(u)) if (double e = std::fabs(fieldOffset(k, at) - (x - k.rect.x)); e < d) { d = e; best = at; }
    return best;
}
void paintControl(Pen& p, const Control& k, bool hot, bool pressed, bool focused, const std::u16string& marked) {
    using R = Control::Role;
    if (!k.visible) return;
    const Theme& t = p.t;
    std::uint32_t ink = k.enabled ? t.chromeText : t.chromeMuted;
    if (!k.enabled) p.c.saveLayerAlphaf(nullptr, 0.55f);
    Rect inside{k.rect.x + kPad, k.rect.y, k.rect.width - 2 * kPad, k.rect.height};
    switch (k.role) {
        case R::button: case R::toggle: case R::menu: {
            bool on = k.on == 1, plain = k.command != 0 || k.role != R::button;                       // plain: on a toolbar
            if (plain) { if (on || pressed) p.fill(k.rect, on ? t.chromeAccent : t.chromeHover, 4, on ? (t.dark ? 0.35 : 0.16) : 1); else if (hot && k.enabled) p.fill(k.rect, t.chromeHover, 4); }
            else if (on) p.fill(k.rect, t.chromeAccent, 5);
            else { p.fill(k.rect, hot ? t.chromeHover : t.chromeSurface, 5); p.frame(k.rect, t.chromeBorder, 5); }
            if (on && t.contrast) p.frame(k.rect, t.chromeAccent, 4, 2);
            if (k.color > -2) {
                Rect s{k.rect.x + 4, k.rect.y + 4, k.rect.width - 8, k.rect.height - 8};
                if (k.color >= 0) p.fill(s, std::uint32_t(k.color), 2);
                p.frame(s, t.chromeBorder, 2);
                if (k.color < 0) p.line(s.x + 2, s.bottom() - 2, s.right() - 2, s.y + 2, t.error);
            } else if (hasIcon(k.command) && k.text.empty()) p.icon(k.command, {k.rect.x + 3, k.rect.y + 3, k.rect.width - 6, k.rect.height - 6}, on && !t.dark ? t.chromeAccent : ink);
            else p.text(k.text, plain ? Rect{k.rect.x + 4, k.rect.y, k.rect.width - 8, k.rect.height} : inside, !plain && on ? t.chromeOnAccent : ink, 12, 1);
            break;
        }
        case R::field: {
            p.fill(k.rect, t.chromeField, 4);
            p.frame(k.rect, focused ? t.chromeAccent : t.chromeBorder, 4, focused ? 2 : 1);
            p.c.save();
            p.c.clipRect(skRect({k.rect.x + 2, k.rect.y + 2, k.rect.width - 4, k.rect.height - 4}));
            double w = k.unit.empty() ? 0 : textWidth(k.unit, 11) + 6;
            std::u16string shown = toUtf16(k.text);
            std::int32_t a = std::min(k.anchor, k.caret), b = std::max(k.anchor, k.caret);
            if (focused && a < b) p.fill({k.rect.x + fieldOffset(k, a), k.rect.y + 4, fieldOffset(k, b) - fieldOffset(k, a), k.rect.height - 8}, t.selectionFill, 0, 0.35);
            if (focused && !marked.empty()) shown.insert(std::size_t(std::min<std::int32_t>(k.caret, std::int32_t(shown.size()))), marked);
            p.text(toUtf8(shown), {k.rect.x + kPad - k.scroll, k.rect.y, 4000, k.rect.height}, ink);
            double x = k.rect.x + fieldOffset(k, k.caret);
            if (!marked.empty() && focused) { double m = textWidth(toUtf8(marked)); p.line(x, k.rect.bottom() - 5, x + m, k.rect.bottom() - 5, t.chromeText); x += m; }
            if (focused) p.fill({x - 0.5, k.rect.y + 4, 1.2, k.rect.height - 8}, t.chromeText);
            p.c.restore();
            if (w > 0) { p.fill({k.rect.right() - w - 4, k.rect.y + 2, w + 2, k.rect.height - 4}, t.chromeField); p.text(k.unit, {k.rect.right() - w - 2, k.rect.y, w, k.rect.height}, t.chromeMuted, 11); }
            break;
        }
        case R::choice:
            p.fill(k.rect, hot ? t.chromeHover : t.chromeField, 4);
            p.frame(k.rect, focused ? t.chromeAccent : t.chromeBorder, 4, focused ? 2 : 1);
            p.text(k.selected >= 0 && std::size_t(k.selected) < k.options.size() ? k.options[std::size_t(k.selected)] : k.text, {inside.x, inside.y, inside.width - 12, inside.height}, ink);
            p.icon(-1, {k.rect.right() - 17, k.rect.y + (k.rect.height - 13) / 2, 13, 13}, ink);
            break;
        case R::check: {
            Rect b{k.rect.x, k.rect.y + (k.rect.height - 15) / 2, 15, 15};
            p.fill(b, k.on ? t.chromeAccent : t.chromeField, 3);
            p.frame(b, focused || k.on ? t.chromeAccent : t.chromeMuted, 3, 1);
            if (k.on == 1) p.icon(-2, b, t.chromeOnAccent);
            if (k.on == 2) p.fill({b.x + 3.5, b.y + 6.5, 8, 2}, t.chromeOnAccent);
            p.text(k.text, {k.rect.x + 22, k.rect.y, k.rect.width - 22, k.rect.height}, ink);
            break;
        }
        case R::list: {
            p.fill(k.rect, t.chromeField, 4);
            p.c.save();
            p.c.clipRect(skRect(k.rect));
            for (std::size_t i = 0; i < k.options.size(); ++i) {
                Rect r{k.rect.x + 2, k.rect.y + 2 + double(i) * kRowHeight - k.scroll, k.rect.width - 4, kRowHeight};
                if (r.bottom() < k.rect.y || r.y > k.rect.bottom()) continue;
                bool chosen = std::int32_t(i) == k.selected;
                if (chosen) p.fill(r, t.chromeAccent, 3);
                p.text(k.options[i], {r.x + 6, r.y, r.width - 12, r.height}, chosen ? t.chromeOnAccent : ink);
            }
            p.c.restore();
            p.frame(k.rect, focused ? t.chromeAccent : t.chromeBorder, 4, focused ? 2 : 1);
            break;
        }
        case R::slider: {
            double y = k.rect.y + k.rect.height / 2, at = k.high > k.low ? (k.value - k.low) / (k.high - k.low) : 0;
            p.fill({k.rect.x, y - 1.5, k.rect.width, 3}, t.chromeBorder, 1.5);
            p.fill({k.rect.x, y - 1.5, k.rect.width * at, 3}, t.chromeAccent, 1.5);
            p.fill({k.rect.x + k.rect.width * at - 5, y - 5, 10, 10}, t.chromeAccent, 5);
            break;
        }
        case R::label: p.text(k.text, k.rect, t.chromeMuted, 11, k.on); break;
        default: p.text(k.text, k.rect, ink, 13, 0, true); break;
    }
    if (focused && (k.role == R::button || k.role == R::toggle || k.role == R::menu || k.role == R::check || k.role == R::slider)) p.frame({k.rect.x - 2, k.rect.y - 1, k.rect.width + 4, k.rect.height + 2}, t.chromeAccent, 5, 2);
    if (!k.enabled) p.c.restore();
}

bool editField(Control& k, const Input& e, Host::Clipboard* clip) {
    std::u16string u = toUtf16(k.text);
    std::int32_t n = std::int32_t(u.size()), a = std::clamp(std::min(k.anchor, k.caret), 0, n), b = std::clamp(std::max(k.anchor, k.caret), 0, n);
    auto put = [&](std::u16string s) {
        for (char16_t& x : s) if (x < 0x20) x = u' ';
        u.replace(std::size_t(a), std::size_t(b - a), s);
        k.text = toUtf8(u);
        k.caret = k.anchor = a + std::int32_t(s.size());
    };
    auto move = [&](std::int32_t to) { k.caret = to; if (!(e.modifiers & shift)) k.anchor = to; };
    const bool mac = convention() == Convention::mac;
    auto step = [&](bool back) {
        auto stops = (e.modifiers & (mac ? option : command)) ? textBreaks().words(u, "") : textBreaks().graphemes(u);
        std::int32_t at = back ? 0 : n;
        for (std::int32_t s : stops) { if (back && s < k.caret) at = s; if (!back && s > k.caret) { at = s; break; } }
        return at;
    };
    bool done = true;
    if (e.type == Input::Type::text) {
        if (e.modifiers & command) {
            char16_t c = e.text.empty() ? 0 : char16_t(e.text[0] | 0x20);
            if (c == u'a') { k.anchor = 0; k.caret = n; }
            else if (c == u'v' && clip) put(toUtf16(clip->text));
            else if ((c == u'c' || c == u'x') && clip) { if (a < b) { *clip = {}; clip->text = toUtf8(u.substr(std::size_t(a), std::size_t(b - a))); if (c == u'x') put({}); } }
            else done = false;
        } else put(e.text);
    } else if (e.type == Input::Type::key) switch (e.key) {
        case Key::left: move(mac && (e.modifiers & command) ? 0 : a < b && !(e.modifiers & shift) ? a : step(true)); break;
        case Key::right: move(mac && (e.modifiers & command) ? n : a < b && !(e.modifiers & shift) ? b : step(false)); break;
        case Key::home: move(0); break;
        case Key::end: move(n); break;
        case Key::backspace: if (a == b) a = mac && (e.modifiers & command) ? 0 : step(true); put({}); break;
        case Key::del: if (a == b) b = mac && (e.modifiers & command) ? n : step(false); put({}); break;
        default: done = false;
    } else done = false;
    if (done) {                                   // the caret stays in sight
        double room = k.rect.width - 2 * kPad - (k.unit.empty() ? 0 : textWidth(k.unit, 11) + 6), x = fieldOffset(k, k.caret) - kPad + k.scroll;
        k.scroll = std::clamp(k.scroll, std::max(0.0, x - room), std::max(0.0, x));
    }
    return done;
}

}  // namespace wr::ui
