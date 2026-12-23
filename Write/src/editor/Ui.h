// The widgets of the editor: colours by name (UI-12), text, icons and controls. One list of controls serves painting,
// hit testing, the keyboard and accessibility, so that these cannot disagree.
#pragma once
#include "Editor.h"
#include "render/Skia.h"

namespace wr::ui {

struct Theme {                                    // the tokens of section 14.3
    bool dark = false, contrast = false;
    std::uint32_t chromeBackground, chromeSurface, chromeBorder, chromeText, chromeAccent, chromeMuted, chromeHover, chromeOnAccent, chromeField;
    std::uint32_t rulerTick, selectionFill, selectionInactive, referenceBackground, invisibleGlyph, canvasBackground, pageBackground, pageDimmed, pageShadow, error;
    static Theme of(bool dark, bool contrast);
};
std::vector<std::pair<const char*, std::uint32_t>> tokens(const Theme&);                 // with their names, for the tests

class Pen {                                       // paints the interface, in points
public:
    Pen(SkCanvas& canvas, const Theme& theme) : c(canvas), t(theme) {}
    SkCanvas& c;
    const Theme& t;
    void fill(const Rect&, std::uint32_t rgb, double radius = 0, double alpha = 1);
    void frame(const Rect&, std::uint32_t rgb, double radius = 0, double width = 1);
    void line(double x0, double y0, double x1, double y1, std::uint32_t rgb, double width = 1);
    // Cut with an ellipsis when it is wider than the box. align: 0 left, 1 centre, 2 right.
    void text(const std::string&, const Rect& box, std::uint32_t rgb, double size = 12, int align = 0, bool bold = false);
    void icon(std::int32_t command, const Rect& box, std::uint32_t rgb);
};
double textWidth(const std::string&, double size = 12, bool bold = false);
bool hasIcon(std::int32_t command);

struct Control {
    using Role = Accessible::Role;
    Role role = Role::button;
    int id = 0;
    std::int32_t command = 0;                     // what a click runs; 0: the owner of the control knows
    Rect rect;
    std::string name;                             // spoken, and shown as a tooltip
    std::string text;                             // shown; for a field: its text
    bool enabled = true, visible = true;
    std::int32_t on = 0;                          // toggles and checks: 0, 1, or 2 for some
    std::vector<std::string> options;             // choice and list
    std::int32_t selected = -1;
    std::int32_t color = -2;                      // a swatch; -1: none, -2: no swatch
    std::int32_t caret = 0, anchor = 0;           // field, UTF-16
    std::string unit;                             // after a field
    double low = 0, high = 1, value = 0;          // slider
    double scroll = 0;                            // list, points
};
void paintControl(Pen&, const Control&, bool hot, bool pressed, bool focused, const std::u16string& marked = {});
constexpr double kRowHeight = 22;                 // of lists and menus
std::int32_t fieldPosition(const Control&, double x);           // the caret stop under a point
double fieldOffset(const Control&, std::int32_t position);      // from the left of the control
bool editField(Control&, const Input&, Host::Clipboard* clipboard = nullptr);            // typing in a field. False: not a key for it

}  // namespace wr::ui
