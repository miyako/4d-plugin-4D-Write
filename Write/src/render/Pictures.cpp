// Pictures: decoding, SVG, the six mapping modes. From 4D Draw, Copyright (c) 2026 Keisuke Miyako (MIT).
#include "Skia.h"
#include "core/Json.h"
#include "formats/Xml.h"
#include "formats/Zip.h"

#include "include/codec/SkCodec.h"
#include "include/codec/SkGifDecoder.h"
#include "include/codec/SkJpegDecoder.h"
#include "include/codec/SkPngDecoder.h"
#include "include/codec/SkWebpDecoder.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "modules/skresources/include/SkResources.h"
#include "modules/skshaper/include/SkShaper_factory.h"
#include "modules/skshaper/include/SkShaper_harfbuzz.h"
#include "modules/skshaper/include/SkShaper_skunicode.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include "modules/svg/include/SkSVGDOM.h"
#include "modules/svg/include/SkSVGRenderContext.h"
#include "modules/svg/include/SkSVGSVG.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <mutex>

namespace wr {

static double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
static double gamma(double v) { v = std::clamp(v, 0.0, 1.0); return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
// Lightness inverted in OKLab and kept between the dark page (0.2) and near-white (0.97).
std::uint32_t adaptColor(std::uint32_t c) {
    double r = linear((c >> 16 & 255) / 255.0), g = linear((c >> 8 & 255) / 255.0), b = linear((c & 255) / 255.0);
    double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b),
           s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s, B = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    L = 0.97 - L * 0.77;
    l = L + 0.3963377774 * A + 0.2158037573 * B;
    m = L - 0.1055613458 * A - 0.0638541728 * B;
    s = L - 0.0894841775 * A - 1.2914855480 * B;
    l = l * l * l; m = m * m * m; s = s * s * s;
    auto byte = [](double v) { return std::uint32_t(std::lround(gamma(v) * 255)); };
    return byte(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s) << 16 | byte(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s) << 8 | byte(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s);
}

double contrastOf(std::uint32_t a, std::uint32_t b) {
    auto light = [](std::uint32_t c) { return 0.2126 * linear((c >> 16 & 255) / 255.0) + 0.7152 * linear((c >> 8 & 255) / 255.0) + 0.0722 * linear((c & 255) / 255.0); };
    double x = light(a), y = light(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}
static double length(const std::string& s) {
    char* end = nullptr;
    double v = json::readNumber(s.c_str(), &end);
    std::string u = end ? end : "";
    if (u == "in") return v * 72;
    if (u == "cm") return v * 72 / 2.54;
    if (u == "mm") return v * 72 / 25.4;
    if (u == "pc") return v * 12;
    if (u == "%") return 0;
    return v;
}
PictureInfo pictureInfo(const Bytes& b) {
    auto be = [&](std::size_t i, int n) { std::uint32_t v = 0; for (int k = 0; k < n; ++k) v = v << 8 | b[i + std::size_t(k)]; return v; };
    auto starts = [&](const char* s, std::size_t n) { return b.size() >= n && !std::memcmp(b.data(), s, n); };
    if (starts("\x89PNG\r\n\x1a\n", 8) && b.size() >= 33) {
        PictureInfo r{"image/png", double(be(16, 4)), double(be(20, 4))};
        for (std::size_t i = 8; i + 12 <= b.size();) {                               // the resolution, when there is one
            std::size_t n = be(i, 4);
            if (!std::memcmp(&b[i + 4], "IDAT", 4) || n > b.size() - i - 12) break;
            if (!std::memcmp(&b[i + 4], "pHYs", 4) && n == 9 && b[i + 16] == 1 && be(i + 8, 4) > 1000) { r.width *= 72 / (be(i + 8, 4) * 0.0254); r.height *= 72 / (be(i + 12, 4) * 0.0254); break; }
            i += n + 12;
        }
        return r;
    }
    if (starts("\xFF\xD8\xFF", 3)) {
        double scale = 1;
        for (std::size_t i = 2; i + 9 < b.size();) {
            if (b[i] != 0xFF) { ++i; continue; }
            int m = b[i + 1];
            if (m == 0xFF || m == 0 || (m >= 0xD0 && m <= 0xD8)) { ++i; continue; }
            std::size_t n = be(i + 2, 2);
            if (m == 0xE0 && n >= 16 && i + 18 < b.size() && !std::memcmp(&b[i + 4], "JFIF", 4)) { double d = be(i + 12, 2) * (b[i + 11] == 2 ? 2.54 : 1); if (b[i + 11] && d >= 30) scale = 72 / d; }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) return {"image/jpeg", be(i + 7, 2) * scale, be(i + 5, 2) * scale};
            i += n + 2;
        }
        return {};
    }
    if ((starts("GIF87a", 6) || starts("GIF89a", 6)) && b.size() > 10) return {"image/gif", double(b[6] | b[7] << 8), double(b[8] | b[9] << 8)};
    if (starts("BM", 2) && b.size() > 26) return {"image/bmp", double(b[18] | b[19] << 8 | b[20] << 16), std::fabs(double(std::int32_t(std::uint32_t(b[22]) | std::uint32_t(b[23]) << 8 | std::uint32_t(b[24]) << 16 | std::uint32_t(b[25]) << 24)))};
    if (starts("%PDF-", 5)) {
        std::string s(b.begin(), b.end());
        if (std::size_t i = s.find("/MediaBox"); i != std::string::npos && (i = s.find('[', i)) != std::string::npos) {
            double v[4] = {};
            const char* p = s.c_str() + i + 1;
            char* e = nullptr;
            for (double& x : v) { x = json::readNumber(p, &e); p = e; }
            if (v[2] > v[0] && v[3] > v[1]) return {"application/pdf", v[2] - v[0], v[3] - v[1]};
        }
        return {"application/pdf", 612, 792};
    }
    std::string head(b.begin(), b.begin() + std::ptrdiff_t(std::min<std::size_t>(b.size(), 4096)));
    if (std::size_t i = head.find("<svg"); i != std::string::npos || head.find(":svg") != std::string::npos) {
        std::string_view all(reinterpret_cast<const char*>(b.data()), b.size());
        if (std::size_t d = head.find("<!DOCTYPE"); d != std::string::npos && d < i && i != std::string::npos) all = all.substr(i);
        XmlReader x(all);
        for (auto e = x.next(); e != XmlReader::Event::end && e != XmlReader::Event::error; e = x.next()) {
            if (e != XmlReader::Event::open) continue;
            if (x.name() != "svg") return {};
            double w = length(x.attribute("width")), h = length(x.attribute("height")), v[4] = {};
            std::string box = x.attribute("viewBox");
            for (char& c : box) if (c == ',') c = ' ';
            const char* p = box.c_str();
            char* q = nullptr;
            for (double& k : v) { k = json::readNumber(p, &q); p = q; }
            if (w <= 0) w = h > 0 && v[3] > 0 ? h * v[2] / v[3] : v[2];
            if (h <= 0) h = v[2] > 0 ? w * v[3] / v[2] : v[3];
            return {"image/svg+xml", w > 0 ? w : 300, h > 0 ? h : 150};
        }
    }
    return {};
}
static std::unique_ptr<SkCodec> codec(const Bytes& b) {
    auto data = SkData::MakeWithCopy(b.data(), b.size());
    if (SkPngDecoder::IsPng(b.data(), b.size())) return SkPngDecoder::Decode(data, nullptr);
    if (SkJpegDecoder::IsJpeg(b.data(), b.size())) return SkJpegDecoder::Decode(data, nullptr);
    if (SkGifDecoder::IsGif(b.data(), b.size())) return SkGifDecoder::Decode(data, nullptr);
    if (SkWebpDecoder::IsWebp(b.data(), b.size())) return SkWebpDecoder::Decode(data, nullptr);
    return nullptr;
}
namespace {
struct Shapers final : SkShapers::Factory {                  // HarfBuzz with font fallback, for <text> in SVG pictures
    sk_sp<SkUnicode> unicode = SkUnicodes::ICU::Make();
    std::unique_ptr<SkShaper> makeShaper(sk_sp<SkFontMgr> fallback) override { return SkShapers::HB::ShaperDrivenWrapper(unicode, std::move(fallback)); }
    std::unique_ptr<SkShaper::BiDiRunIterator> makeBidiRunIterator(const char* t, size_t n, uint8_t level) override { return SkShapers::unicode::BidiRunIterator(unicode, t, n, level); }
    std::unique_ptr<SkShaper::ScriptRunIterator> makeScriptRunIterator(const char* t, size_t n, SkFourByteTag script) override { return SkShapers::HB::ScriptRunIterator(t, n, script); }
    SkUnicode* getUnicode() override { return unicode.get(); }
};
std::mutex& pictureMutex() { static auto* m = new std::mutex; return *m; }
template <class T> struct Cache {
    std::list<std::pair<AssetPtr, T>> items;
    std::size_t bytes = 0;
    template <class F> T get(const AssetPtr& key, F make) {
        for (auto i = items.begin(); i != items.end(); ++i) if (i->first == key) { items.splice(items.begin(), items, i); return items.front().second; }
        items.emplace_front(key, make(*key));
        bytes += key->bytes.size();
        while (items.size() > 1 && (items.size() > 64 || bytes > 128u << 20)) { bytes -= items.back().first->bytes.size(); items.pop_back(); }
        return items.front().second;
    }
};
// Only data: URIs are resolved, so a picture cannot reach the network or other files.
sk_sp<SkSVGDOM> dom(const Bytes& b) {
    SkMemoryStream s(b.data(), b.size());
    return SkSVGDOM::Builder().setFontManager(fontManager()).setTextShapingFactory(sk_make_sp<Shapers>())
        .setResourceProvider(skresources::DataURIResourceProviderProxy::Make(nullptr, skresources::ImageDecodeStrategy::kPreDecode, fontManager())).make(s);
}
SkSize svgSize(SkSVGDOM& d) {
    SkSize s = d.getRoot()->intrinsicSize(SkSVGLengthContext(SkSize::Make(0, 0)));
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define WRITE_ASAN 1                              // Skia's headers lay out containers differently here than the library was built
#endif
#endif
#if !defined(WRITE_ASAN)
    if (s.isEmpty()) if (auto& v = d.getRoot()->getViewBox(); v.has_value()) s = SkSize::Make(v->width(), v->height());
#endif
    return s.isEmpty() ? SkSize::Make(300, 150) : s;
}
bool stretch(SkCanvas& canvas, const AssetPtr& p, const Rect& box) {              // the whole picture into the box
    if (p->mime == "image/svg+xml") {
        static auto* cache = new Cache<sk_sp<SkSVGDOM>>;
        std::lock_guard g(pictureMutex());
        auto d = cache->get(p, [](const Asset& k) { return dom(k.bytes); });
        if (!d) return false;
        SkSize s = svgSize(*d);
        canvas.save();
        canvas.translate(SkScalar(box.x), SkScalar(box.y));
        canvas.scale(SkScalar(box.width) / s.width(), SkScalar(box.height) / s.height());
        canvas.clipRect(SkRect::MakeSize(s));
        d->setContainerSize(s);
        d->render(&canvas);
        canvas.restore();
        return true;
    }
    if (p->mime == "application/pdf") {
        static auto* cache = new Cache<sk_sp<SkImage>>;
        std::lock_guard g(pictureMutex());
        auto i = cache->get(p, [](const Asset& k) -> sk_sp<SkImage> {
            Pixels x = pdfPixels(k.bytes, 1, std::min(300 / 72.0, std::sqrt(6e7 / std::max(1.0, k.width * k.height))));
            if (x.bgra.empty()) return nullptr;
            auto data = SkData::MakeWithCopy(x.bgra.data(), x.bgra.size());
            return SkImages::RasterFromData(SkImageInfo::Make(x.width, x.height, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()), data, std::size_t(x.width) * 4);
        });
        if (!i) return false;
        canvas.drawImageRect(i, skRect(box), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
        return true;
    }
    auto i = image(p);
    if (!i) return false;
    canvas.drawImageRect(i, skRect(box), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
    return true;
}
}  // namespace
sk_sp<SkImage> image(const AssetPtr& p) {
    if (!p || p->bytes.empty()) return nullptr;
    static auto* cache = new Cache<sk_sp<SkImage>>;
    std::lock_guard g(pictureMutex());
    return cache->get(p, [](const Asset& k) -> sk_sp<SkImage> { auto c = codec(k.bytes); return c && double(c->dimensions().width()) * c->dimensions().height() <= 1e8 ? SkCodecs::DeferredImage(std::move(c)) : nullptr; });
}
bool paintAsset(SkCanvas& c, const AssetPtr& p, const Rect& box, std::int32_t mode, const std::array<double, 4>& crop, double rotation) {
    if (!p || box.width <= 0 || box.height <= 0) return false;
    double w = p->width > 0 ? p->width : box.width, h = p->height > 0 ? p->height : box.height;
    c.save();
    if (rotation != 0) c.rotate(SkScalar(rotation), SkScalar(box.x + box.width / 2), SkScalar(box.y + box.height / 2));
    bool ok = false, cropped = crop[0] != 0 || crop[1] != 0 || crop[2] != 0 || crop[3] != 0;
    if (mode != 3 || cropped) c.clipRect(skRect(box), true);
    if (mode == 3) {
        double a = std::max(0.01, 1 - crop[1] - crop[3]), b = std::max(0.01, 1 - crop[0] - crop[2]);
        ok = stretch(c, p, {box.x - box.width / a * crop[3], box.y - box.height / b * crop[0], box.width / a, box.height / b});
    } else if (mode == 4 || mode == 5) {
        double f = std::min(box.width / w, box.height / h);
        ok = stretch(c, p, {box.x + (mode == 5 ? (box.width - w * f) / 2 : 0), box.y + (mode == 5 ? (box.height - h * f) / 2 : 0), w * f, h * f});
    } else if (mode == 1) ok = stretch(c, p, {box.x + (box.width - w) / 2, box.y + (box.height - h) / 2, w, h});
    else if (mode == 2) { int n = 0; for (double y = 0; y < box.height; y += std::max(1.0, h)) for (double x = 0; x < box.width && n < 10000; x += std::max(1.0, w), ++n) ok = stretch(c, p, {box.x + x, box.y + y, w, h}); }
    else ok = stretch(c, p, {box.x, box.y, w, h});
    c.restore();
    return ok;
}

static SkImageInfo info(int w, int h) { return SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()); }
Pixels pixels(const Bytes& b) {
    Pixels p;
    auto c = codec(b);
    if (!c || c->dimensions().width() > 32768 || c->dimensions().height() > 32768) return p;
    p.width = c->dimensions().width();
    p.height = c->dimensions().height();
    p.bgra.resize(std::size_t(p.width) * std::size_t(p.height) * 4);
    if (c->getPixels(info(p.width, p.height), p.bgra.data(), std::size_t(p.width) * 4) != SkCodec::kSuccess) return {};
    return p;
}
static void put32(Bytes& b, std::uint32_t v) { for (int s = 24; s >= 0; s -= 8) b.push_back(std::uint8_t(v >> s)); }
Bytes withResolution(const Bytes& png, double scale) {        // pHYs, so that 4D and others know the size in points
    if (png.size() < 33) return png;
    Bytes out(png.begin(), png.begin() + 33), d;              // signature and IHDR
    std::uint32_t v = std::uint32_t(std::lround(scale * 72 / 0.0254));
    put32(d, v); put32(d, v); d.push_back(1);
    put32(out, 9);
    std::size_t at = out.size();
    for (char c : std::string("pHYs")) out.push_back(std::uint8_t(c));
    out.insert(out.end(), d.begin(), d.end());
    put32(out, crc32(out.data() + at, 13));
    out.insert(out.end(), png.begin() + 33, png.end());
    return out;
}
Result<Bytes> encodePixels(const void* bgra, int w, int h, std::size_t row, double scale) {
    SkDynamicMemoryWStream out;
    if (!SkPngEncoder::Encode(&out, SkPixmap(info(w, h), bgra, row), {})) return {{}, Err::memory};
    auto d = out.detachAsData();
    return {withResolution(Bytes(d->bytes(), d->bytes() + d->size()), scale), Err::ok};
}
Bytes rasterize(const Asset& p, double scale) {
    double w = std::max(1.0, p.width), h = std::max(1.0, p.height);
    scale = std::min(scale, std::sqrt(6e7 / (w * h)));
    int x = int(std::ceil(w * scale)), y = int(std::ceil(h * scale));
    auto s = SkSurfaces::Raster(info(x, y));
    if (!s) return {};
    s->getCanvas()->clear(SK_ColorTRANSPARENT);
    if (!paintAsset(*s->getCanvas(), std::make_shared<const Asset>(p), {0, 0, double(x), double(y)})) return {};
    SkPixmap m;
    if (!s->peekPixels(&m)) return {};
    return encodePixels(m.addr(), x, y, m.rowBytes(), scale).value;
}

static bool tiff(const Bytes& b) { return b.size() > 8 && ((b[0] == 'I' && b[1] == 'I' && b[2] == 42 && !b[3]) || (b[0] == 'M' && b[1] == 'M' && !b[2] && b[3] == 42)); }
AssetPtr makeAsset(Bytes b) {
    PictureInfo i = pictureInfo(b);
    if (i.mime == "image/bmp" || tiff(b)) {
        Pixels p = systemPixels(b);
        if (p.bgra.empty()) return nullptr;
        auto png = encodePixels(p.bgra.data(), p.width, p.height, std::size_t(p.width) * 4, 1);
        if (!png) return nullptr;
        b = std::move(png.value);
        i = {"image/png", double(p.width), double(p.height)};
    }
    if (i.mime.empty() || !(i.width > 0) || !(i.height > 0) || i.width > 1e6 || i.height > 1e6) return nullptr;
    return std::make_shared<const Asset>(Asset{std::move(b), i.mime, i.width, i.height});
}

}  // namespace wr
