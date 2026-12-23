// Drawing pages, without Skia types: pictures of pages and PDF.
#pragma once
#include "layout/Layout.h"

namespace wr {

struct Pixels { int width = 0, height = 0; Bytes bgra; };
Pixels pixels(const Bytes& picture);              // empty when it cannot be decoded
Result<Bytes> encodePixels(const void* bgra, int width, int height, std::size_t rowBytes, double scale);        // PNG
Bytes rasterize(const Asset&, double scale);      // PNG of any picture, also SVG and PDF
struct PictureInfo { std::string mime; double width = 0, height = 0; };              // points; mime is empty when it is not a picture
PictureInfo pictureInfo(const Bytes&);
AssetPtr makeAsset(Bytes);                        // null when it is not a picture. BMP and TIFF become PNG
Pixels systemPixels(const Bytes& picture);         // BMP and TIFF, by the system
Pixels pdfPixels(const Bytes&, int page, double scale);          // by the system; empty where it cannot

struct PageLook {                                 // what is shown besides the document
    double scale = 1;                             // device pixels per point
    bool dark = false, contrast = false;
    bool invisibles = false, frames = false, pictures = true, references = false, dimMargins = false;
    std::int32_t paper = 0xFFFFFF;                // -1: none
    double from = 0, height = 0;                  // of a picture: a band of the page; height 0: all of it
};
std::uint32_t adaptColor(std::uint32_t rgb);      // for the dark theme: lightness inverted
double contrastOf(std::uint32_t a, std::uint32_t b);             // 1 to 21, as WCAG
Result<Bytes> pageImage(const Layout&, std::int32_t page, double scale, const PageLook& = {}, int* width = nullptr, int* height = nullptr);      // BGRA
Result<Bytes> pagePng(const Layout&, std::int32_t page, double scale, const PageLook& = {});

Result<Bytes> pageJpeg(const Layout&, std::int32_t page, double scale, const PageLook& = {});
Result<Bytes> pageSvg(const Layout&, std::int32_t page, const PageLook& = {});

struct PdfOptions { std::int32_t first = 0, last = 1 << 30; bool tagged = true; bool gray = false; double scale = 1, height = 0; std::function<bool()> stop; };
Result<Bytes> writePdf(const std::vector<LayoutPtr>&, const PdfOptions& = {});       // several: one document after the other
class PdfStream {                                 // a file that grows page by page (MRG-4)
public:
    PdfStream(const Document&, std::function<bool(const std::uint8_t*, std::size_t)> sink);
    ~PdfStream();
    bool add(const Layout&, const PdfOptions& = {});
    bool finish();
private:
    struct Impl;
    std::unique_ptr<Impl> i_;
};

}  // namespace wr
