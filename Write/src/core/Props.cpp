#include "Props.h"
#include <algorithm>
#include <cmath>

namespace wr {
namespace prop {
bool ofParagraph(int id) { return (id >= align && id <= borderBottom) || id == tabCount || (id >= spaceBefore && id <= widow) || id == listLevel || id == listRestart || id >= spacingRule; }
bool known(int id) { return (id >= 0 && id <= user) || (id >= align && id <= borderBottom) || (id >= highlight && id <= listRestart); }
bool isColor(int id) { return (id >= color && id <= shadowColor) || id == borderBack || id == borderColor || id == highlight; }
bool isLength(int id) { return id == left || id == indent || id == right || id == borderSpace || id == spaceBefore || id == spaceAfter || id == spacing; }
bool valid(int id, double v) {
    if (!std::isfinite(v)) return false;
    auto whole = [&](double a, double b) { return v == std::floor(v) && v >= a && v <= b; };
    if (isColor(id)) return whole(-1, 0xFFFFFF);
    switch (id) {
        case underline: return whole(0, 4);
        case script: case caps: case linkLook: case tateChuYoko: case orientation: return whole(0, 2);
        case size: return v > 0 && v <= 4000;
        case align: return whole(0, 3);
        case lineSpacing: return v >= 0.5 && v <= 20;
        case bullet: return whole(0, 0x10FFFF);
        case borderStyle: return whole(0, 11);
        case fontNumber: case language: return whole(0, 1e6);
        case emphasis: return whole(0, 3);
        case outline: case listLevel: return whole(0, 9);
        case left: case right: case borderSpace: case spaceBefore: case spaceAfter: return v >= -14400 && v <= 14400;
        case indent: case spacing: return std::fabs(v) <= 14400;
        case user: return whole(-2147483648.0, 2147483647.0);
        default: return whole(0, 1);
    }
}
double fallback(int id) {
    if (isColor(id)) return -1;
    switch (id) {
        case size: return 12;
        case lineSpacing: case kerning: case ligatures: case widow: case colorAlpha: return 1;
        case tateChuYoko: return 2;                  // automatic: short numbers stand across a vertical line
        default: return 0;
    }
}
}  // namespace prop

const Props::Item* Props::find(int id) const {
    auto i = std::lower_bound(items_.begin(), items_.end(), id, [](const Item& a, int b) { return a.id < b; });
    return i != items_.end() && i->id == id ? &*i : nullptr;
}
Props::Item& Props::at(int id) {
    auto i = std::lower_bound(items_.begin(), items_.end(), id, [](const Item& a, int b) { return a.id < b; });
    if (i == items_.end() || i->id != id) { Item x; x.id = std::int16_t(id); i = items_.insert(i, std::move(x)); }
    return *i;
}
const std::vector<Tab>& Props::tabs() const { static const std::vector<Tab> none; auto* i = find(prop::tabs); return i ? i->tabs : none; }
Props& Props::set(int id, double n) { at(id).n = n; return *this; }
Props& Props::set(int id, std::string s) { at(id).s = std::move(s); return *this; }
Props& Props::setTabs(std::vector<Tab> t) {
    std::stable_sort(t.begin(), t.end(), [](const Tab& a, const Tab& b) { return a.at < b.at; });
    if (t.empty()) unset(prop::tabs); else at(prop::tabs).tabs = std::move(t);
    return *this;
}
Props& Props::unset(int id) { std::erase_if(items_, [&](const Item& i) { return i.id == id; }); return *this; }
Props& Props::merge(const Props& o) { if (items_.empty()) { items_ = o.items_; return *this; } for (const Item& i : o.items_) at(i.id) = i; return *this; }
Props Props::without(const Props& base) const {
    Props p;
    for (const Item& i : items_) { auto* b = base.find(i.id); if (!b || !(*b == i)) p.items_.push_back(i); }
    return p;
}
PropsPtr share(Props p) {
    static const auto* none = new PropsPtr(std::make_shared<const Props>());
    return p.empty() ? *none : std::make_shared<const Props>(std::move(p));
}
}  // namespace wr
