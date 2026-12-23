// Value types shared by every layer. Standard library only.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wr {

using AreaId = std::int32_t;
using Bytes = std::vector<std::uint8_t>;

enum class Err : std::int32_t {                   // contracts/errors.json
    ok = 0, cancelled = -1,                       // cancelled is never reported: OK becomes 0
#define WR_ERROR_NAMES
#include "Tables.inc"
#undef WR_ERROR_NAMES
};

template <class T> struct Result {                // T is default-constructed on error
    T value{};
    Err error = Err::ok;
    explicit operator bool() const { return error == Err::ok; }
};

struct Point { double x = 0, y = 0; bool operator==(const Point&) const = default; };
struct Rect {
    double x = 0, y = 0, width = 0, height = 0;
    double right() const { return x + width; }
    double bottom() const { return y + height; }
    bool contains(Point p) const { return p.x >= x && p.x < right() && p.y >= y && p.y < bottom(); }
    bool meets(const Rect& r) const { return r.x < right() && r.right() > x && r.y < bottom() && r.bottom() > y; }
    bool operator==(const Rect&) const = default;
};

struct Range {                                    // UTF-16 positions in one story: first (left out) to last
    std::int32_t first = 0, last = 0;
    bool empty() const { return first >= last; }
    std::int32_t length() const { return last - first; }
    bool operator==(const Range&) const = default;
};

}  // namespace wr
