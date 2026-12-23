// Reads whatever some bytes are.
#include "Formats.h"

namespace wr {
Loaded readAny(const Bytes& b, Format forced, const ReadOptions& o, Report& r) {
    Format f = forced == Format::unknown ? sniff(b) : forced;
    if (b.empty()) { r.source = "TEXT"; return readText(b, Format::text8, o); }
    auto failed = [](Err e) { Loaded l; l.error = e; return l; };
    switch (f) {
        case Format::native: case Format::nativeTemplate:
            if (sniff(b) == Format::legacy) return failed(Err::legacy);
            r.source = "4WWD";
            return readNative(b);
        case Format::docx: r.source = "DOCX"; return readDocx(b, o, r);
        case Format::rtf: r.source = "RTF"; return readRtf(b, o, r);
        case Format::html: r.source = "HTML"; return readHtml(b, o, r);
        case Format::legacy: return failed(Err::legacy);
        case Format::doc: return failed(Err::noConverter);
        case Format::pdf: return failed(Err::fileType);
        case Format::unknown: {
            // Text, or something else: text has no zero bytes, and does not start as a ZIP archive does.
            if (b.size() >= 4 && b[0] == 'P' && b[1] == 'K' && b[2] < 9 && b[3] < 9) return failed(Err::fileType);
            for (std::size_t i = 0; i < b.size() && i < 4096; ++i) if (!b[i]) return failed(Err::fileType);
            r.source = "TEXT";
            return readText(b, Format::unknown, o);
        }
        default: r.source = "TEXT"; return readText(b, f, o);
    }
}
}  // namespace wr
