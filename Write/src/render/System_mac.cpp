// What macOS decodes for us: pages of PDF, BMP and TIFF.
#if defined(__APPLE__)
#include "Render.h"
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <algorithm>
#include <cmath>

namespace wr {
static CGContextRef context(Pixels& p, int w, int h) {
    p.width = w; p.height = h;
    p.bgra.assign(std::size_t(w) * std::size_t(h) * 4, 0);
    CGColorSpaceRef s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(p.bgra.data(), std::size_t(w), std::size_t(h), 8, std::size_t(w) * 4, s, std::uint32_t(kCGImageAlphaPremultipliedFirst) | std::uint32_t(kCGBitmapByteOrder32Little));
    CGColorSpaceRelease(s);
    return c;
}
Pixels pdfPixels(const Bytes& b, int page, double scale) {
    Pixels p;
    CGDataProviderRef d = CGDataProviderCreateWithData(nullptr, b.data(), b.size(), nullptr);
    CGPDFDocumentRef pdf = CGPDFDocumentCreateWithProvider(d);
    CGDataProviderRelease(d);
    if (!pdf) return p;
    if (CGPDFPageRef g = CGPDFDocumentGetPage(pdf, std::size_t(std::max(1, page)))) {
        CGRect box = CGPDFPageGetBoxRect(g, kCGPDFCropBox);
        int turn = CGPDFPageGetRotationAngle(g);
        double w = turn % 180 ? box.size.height : box.size.width, h = turn % 180 ? box.size.width : box.size.height;
        if (w > 0 && h > 0) {
            scale = std::min(scale, std::sqrt(6e7 / (w * h)));
            int x = std::max(1, int(std::lround(w * scale))), y = std::max(1, int(std::lround(h * scale)));
            if (CGContextRef c = context(p, x, y)) {
                CGContextScaleCTM(c, x / w, y / h);
                CGContextConcatCTM(c, CGPDFPageGetDrawingTransform(g, kCGPDFCropBox, CGRectMake(0, 0, w, h), 0, true));
                CGContextDrawPDFPage(c, g);
                CGContextRelease(c);
            } else p = {};
        }
    }
    CGPDFDocumentRelease(pdf);
    return p;
}
Pixels systemPixels(const Bytes& b) {
    Pixels p;
    CFDataRef d = CFDataCreateWithBytesNoCopy(nullptr, b.data(), CFIndex(b.size()), kCFAllocatorNull);
    CGImageSourceRef s = CGImageSourceCreateWithData(d, nullptr);
    CGImageRef i = s ? CGImageSourceCreateImageAtIndex(s, 0, nullptr) : nullptr;
    if (i) {
        std::size_t w = CGImageGetWidth(i), h = CGImageGetHeight(i);
        if (w && h && w <= 32767 && h <= 32767 && w * h <= 200000000) if (CGContextRef c = context(p, int(w), int(h))) { CGContextDrawImage(c, CGRectMake(0, 0, double(w), double(h)), i); CGContextRelease(c); }
        CGImageRelease(i);
    }
    if (s) CFRelease(s);
    CFRelease(d);
    return p;
}
}  // namespace wr
#elif !defined(_WIN32)
#include "Render.h"
namespace wr { Pixels pdfPixels(const Bytes&, int, double) { return {}; } Pixels systemPixels(const Bytes&) { return {}; } }
#endif
