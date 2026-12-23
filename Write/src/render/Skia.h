// Shared by the Skia files of render/ and editor/.
#pragma once
#include "Render.h"
#include "typography/Fonts.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"

namespace wr {

inline SkColor opaque(std::uint32_t rgb) { return 0xFF000000 | rgb; }
inline SkRect skRect(const Rect& r) { return SkRect::MakeXYWH(SkScalar(r.x), SkScalar(r.y), SkScalar(r.width), SkScalar(r.height)); }
struct Tags { std::map<std::string, int> ids; };  // of paragraphs and pictures, for PDF
// One page in points, its corner at 0,0. The caller scales.
void paintPage(SkCanvas&, const Layout&, std::int32_t page, const PageLook&, const Tags* = nullptr);
bool paintAsset(SkCanvas&, const AssetPtr&, const Rect& box, std::int32_t mode = 3, const std::array<double, 4>& crop = {}, double rotation = 0);
void paintShaped(SkCanvas&, const Shaped&, double x, double baseline, SkColor);      // one line, for the interface
void paintComposition(SkCanvas&, const Layout&, const Page&, const PageLook&, const Shaped&, const LineBox& in, double u, double v, Range clause = {});      // over a line of the page; v: how far it is below the line it starts in; clause: underlined twice as thick
sk_sp<SkImage> image(const AssetPtr&);            // cached; null for SVG, PDF and bad data
Bytes withResolution(const Bytes& png, double pixelsPerPoint);

}  // namespace wr
