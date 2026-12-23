// Character and paragraph formatting. A property is set or unset (MOD-3); its number is that of the WR Text
// properties theme, so commands, style sheets and files share one table.
#pragma once
#include "Types.h"

namespace wr {

namespace prop {
enum : std::int16_t {
    // characters
    bold = 0, italic, shadow, strike, underline, script, caps, fontNumber, size, color, backColor, strikeColor, underlineColor, shadowColor,
    linkLook, style, user,
    // paragraphs
    align = 32, lineSpacing, bullet, left, indent, right, borderBack, borderColor, borderStyle, borderLeft, borderRight, borderInTop, borderInBottom,
    borderSpace, borderTop, borderBottom,
    tabCount = 64,
    // extensions
    highlight = 100, spaceBefore, spaceAfter, outline, keepNext, keepLines, widow, spacing, kerning, ligatures, emphasis, orientation, tateChuYoko,
    language, listLevel, listRestart,
    // not numbers of the language
    font = 200, fontEast, fontComplex, languageTag, colorAlpha,          // characters
    spacingRule = 220, tabs, listId, pageBreakBefore, rtl, listFormat,   // paragraphs. spacingRule: 0 multiple, 1 at least, 2 exact (points)
};
bool ofParagraph(int);
bool known(int);                                  // a number that WR SET TEXT PROPERTY takes
bool isColor(int);
bool isLength(int);                               // given in the document's unit
bool valid(int, double);
double fallback(int);                             // when nothing sets it
}

struct Tab {
    double at = 0;                                // points from the text margin
    std::int32_t align = 1;                       // 1 left, 2 centre, 3 right, 4 decimal, 5 vertical separator
    std::u16string leader;                        // "" or one character
    bool operator==(const Tab&) const = default;
};

class Props {
public:
    struct Item {
        std::int16_t id = 0;
        double n = 0;
        std::string s;                            // font, language, style
        std::vector<Tab> tabs;
        bool operator==(const Item&) const = default;
    };
    const std::vector<Item>& items() const { return items_; }
    bool empty() const { return items_.empty(); }
    const Item* find(int id) const;
    bool has(int id) const { return find(id) != nullptr; }
    double get(int id) const { auto* i = find(id); return i ? i->n : prop::fallback(id); }
    std::string text(int id) const { auto* i = find(id); return i ? i->s : std::string(); }
    const std::vector<Tab>& tabs() const;
    Props& set(int id, double);
    Props& set(int id, std::string);
    Props& setTabs(std::vector<Tab>);             // sorted by position
    Props& unset(int id);
    Props& merge(const Props& over);              // what is set in over wins
    Props over(const Props& base) const { Props p = base; return p.merge(*this); }
    Props without(const Props& base) const;       // what differs from base
    bool operator==(const Props&) const = default;
private:
    Item& at(int id);
    std::vector<Item> items_;                     // by id
};
using PropsPtr = std::shared_ptr<const Props>;
PropsPtr share(Props);                            // equal properties may share one object

}  // namespace wr
