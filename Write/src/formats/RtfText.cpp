// The code pages of RTF. ICU, which comes with Skia, holds the converters.
#include "Rtf.h"
#include "core/Text.h"
#include "typography/Typography.h"
#include <algorithm>

// Skia's archives build ICU as a static library whose functions end in _skiko.
#define U_STATIC_IMPLEMENTATION
#define U_DISABLE_VERSION_SUFFIX 1
#define U_HAVE_LIB_SUFFIX 1
#define U_LIB_SUFFIX_C_NAME _skiko
#include <unicode/ucnv.h>

namespace wr::rtf {
namespace {

// Not in Skia's ICU data: the DOS code pages, from 0x80.
const char16_t k437[] =
    u"\u00C7\u00FC\u00E9\u00E2\u00E4\u00E0\u00E5\u00E7\u00EA\u00EB\u00E8\u00EF\u00EE\u00EC\u00C4\u00C5\u00C9\u00E6\u00C6\u00F4\u00F6\u00F2\u00FB\u00F9\u00FF\u00D6\u00DC\u00A2\u00A3\u00A5\u20A7\u0192\u00E1\u00ED\u00F3\u00FA\u00F1\u00D1\u00AA\u00BA"
    u"\u00BF\u2310\u00AC\u00BD\u00BC\u00A1\u00AB\u00BB\u2591\u2592\u2593\u2502\u2524\u2561\u2562\u2556\u2555\u2563\u2551\u2557\u255D\u255C\u255B\u2510\u2514\u2534\u252C\u251C\u2500\u253C\u255E\u255F\u255A\u2554\u2569\u2566\u2560\u2550\u256C\u2567"
    u"\u2568\u2564\u2565\u2559\u2558\u2552\u2553\u256B\u256A\u2518\u250C\u2588\u2584\u258C\u2590\u2580\u03B1\u00DF\u0393\u03C0\u03A3\u03C3\u00B5\u03C4\u03A6\u0398\u03A9\u03B4\u221E\u03C6\u03B5\u2229\u2261\u00B1\u2265\u2264\u2320\u2321\u00F7\u2248"
    u"\u00B0\u2219\u00B7\u221A\u207F\u00B2\u25A0\u00A0";
const char16_t k850[] =
    u"\u00C7\u00FC\u00E9\u00E2\u00E4\u00E0\u00E5\u00E7\u00EA\u00EB\u00E8\u00EF\u00EE\u00EC\u00C4\u00C5\u00C9\u00E6\u00C6\u00F4\u00F6\u00F2\u00FB\u00F9\u00FF\u00D6\u00DC\u00F8\u00A3\u00D8\u00D7\u0192\u00E1\u00ED\u00F3\u00FA\u00F1\u00D1\u00AA\u00BA"
    u"\u00BF\u00AE\u00AC\u00BD\u00BC\u00A1\u00AB\u00BB\u2591\u2592\u2593\u2502\u2524\u00C1\u00C2\u00C0\u00A9\u2563\u2551\u2557\u255D\u00A2\u00A5\u2510\u2514\u2534\u252C\u251C\u2500\u253C\u00E3\u00C3\u255A\u2554\u2569\u2566\u2560\u2550\u256C\u00A4"
    u"\u00F0\u00D0\u00CA\u00CB\u00C8\u0131\u00CD\u00CE\u00CF\u2518\u250C\u2588\u2584\u00A6\u00CC\u2580\u00D3\u00DF\u00D4\u00D2\u00F5\u00D5\u00B5\u00FE\u00DE\u00DA\u00DB\u00D9\u00FD\u00DD\u00AF\u00B4\u00AD\u00B1\u2017\u00BE\u00B6\u00A7\u00F7\u00B8"
    u"\u00B0\u00A8\u00B7\u00B9\u00B3\u00B2\u25A0\u00A0";
// The Symbol font of Adobe: from 0x20, and from 0xA0.
const char16_t kSymbolLow[] =
    u" !\u2200#\u2203%&\u220D()\u2217+,\u2212./0123456789:;<=>\u003F\u2245\u0391\u0392\u03A7\u0394\u0395\u03A6\u0393"
    u"\u0397\u0399\u03D1\u039A\u039B\u039C\u039D\u039F\u03A0\u0398\u03A1\u03A3\u03A4\u03A5\u03C2\u03A9\u039E\u03A8\u0396[\u2234]\u22A5_\uF8E5\u03B1\u03B2\u03C7\u03B4\u03B5\u03C6\u03B3\u03B7\u03B9\u03D5\u03BA\u03BB\u03BC\u03BD\u03BF"
    u"\u03C0\u03B8\u03C1\u03C3\u03C4\u03C5\u03D6\u03C9\u03BE\u03C8\u03B6{|}\u223C";
const char16_t kSymbolHigh[] =
    u"\u20AC\u03D2\u2032\u2264\u2044\u221E\u0192\u2663\u2666\u2665\u2660\u2194\u2190\u2191\u2192\u2193\u00B0\u00B1\u2033\u2265\u00D7\u221D\u2202\u2022\u00F7\u2260\u2261\u2248\u2026\uF8E6\uF8E7\u21B5\u2135\u2111\u211C\u2118\u2297\u2295\u2205\u2229"
    u"\u222A\u2283\u2287\u2284\u2282\u2286\u2208\u2209\u2220\u2207\u00AE\u00A9\u2122\u220F\u221A\u22C5\u00AC\u2227\u2228\u21D4\u21D0\u21D1\u21D2\u21D3\u22C4\u2329\uF8E8\uF8E9\uF8EA\u2211\uF8EB\uF8EC\uF8ED\uF8EE\uF8EF\uF8F0\uF8F1\uF8F2\uF8F3\uF8F4"
    u"\uF8FF\u232A\u222B\u2320\uF8F5\u2321\uF8F6\uF8F7\uF8F8\uF8F9\uF8FA\uF8FB\uF8FC\uF8FD\uF8FE";

const char* nameOf(int cp) {                      // the names that ICU's trimmed data knows
    switch (cp) {
        case 874: return "windows-874"; case 932: case 10001: return "shift_jis"; case 936: case 10008: case 20936: return "gbk"; case 949: case 10003: return "euc-kr"; case 950: case 10002: return "big5";
        case 1250: return "windows-1250"; case 1251: return "windows-1251"; case 1252: return "windows-1252"; case 1253: return "windows-1253"; case 1254: return "windows-1254"; case 1255: return "windows-1255";
        case 1256: return "windows-1256"; case 1257: return "windows-1257"; case 1258: return "windows-1258"; case 10000: return "macintosh"; case 10007: return "x-mac-cyrillic"; case 866: return "ibm866";
        case 20866: return "koi8-r"; case 21866: return "koi8-u"; case 28592: return "iso-8859-2"; case 28595: return "iso-8859-5"; case 28597: return "iso-8859-7"; case 28605: return "iso-8859-15"; case 54936: return "gb18030"; case 65001: return "utf-8";
        default: return nullptr;
    }
}

}  // namespace

int codePageOfCharset(int c, int document) {
    switch (c) {
        case 0: return 1252; case 2: return 42; case 77: return 10000; case 78: return 10001; case 79: return 10003; case 80: return 10008; case 81: return 10002; case 89: return 10007;
        case 128: return 932; case 129: return 949; case 130: return 1361; case 134: return 936; case 136: return 950; case 161: return 1253; case 162: return 1254; case 163: return 1258;
        case 177: return 1255; case 178: return 1256; case 186: return 1257; case 204: return 1251; case 222: return 874; case 238: return 1250; case 254: return 437; case 255: return 850;
        default: return document;
    }
}
bool leads(int cp, std::uint8_t b) {
    switch (cp) {
        case 932: case 10001: return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
        case 936: case 949: case 950: case 10002: case 10003: case 10008: case 20936: return b >= 0x81 && b <= 0xFE;
        case 1361: return (b >= 0x84 && b <= 0xD3) || (b >= 0xD8 && b <= 0xDE) || (b >= 0xE0 && b <= 0xF9);
        default: return false;
    }
}
Decoder::~Decoder() { for (auto& [cp, c] : open_) if (c) ucnv_close(static_cast<UConverter*>(c)); }
std::u16string Decoder::decode(std::string_view s, int cp) {
    std::u16string out;
    if (cp == 437 || cp == 850) { for (char c : s) out += std::uint8_t(c) < 0x80 ? char16_t(c) : (cp == 437 ? k437 : k850)[std::uint8_t(c) - 0x80]; return out; }
    auto [i, isNew] = open_.try_emplace(cp, nullptr);
    if (isNew) {
        installTypography();                      // on Windows ICU has no data before this
        const char* name = nameOf(cp);
        UErrorCode e = U_ZERO_ERROR;
        if (name) i->second = ucnv_open(name, &e);
        if (!i->second) missing = true;
    }
    if (!i->second) return cp == 1252 ? toUtf16(decodeText(Bytes(s.begin(), s.end()), Format::text1252)) : decode(s, 1252);
    out.resize(s.size() * 2 + 1);
    UErrorCode e = U_ZERO_ERROR;
    std::int32_t n = ucnv_toUChars(static_cast<UConverter*>(i->second), out.data(), std::int32_t(out.size()), s.data(), std::int32_t(s.size()), &e);
    out.resize(U_SUCCESS(e) ? std::size_t(std::clamp<std::int32_t>(n, 0, std::int32_t(out.size()))) : 0);
    return out;
}
char32_t symbolOf(const std::string& font, std::uint8_t c) {
    std::string f = lower(font);
    char32_t u = 0;
    if (f.find("wingdings") != std::string::npos && f.find_first_of("23") == std::string::npos) {
        switch (c) {
            case 0x20: return ' '; case 0x6C: return 0x25CF; case 0x6D: return 0x274D; case 0x6E: return 0x25A0; case 0x6F: return 0x25A1; case 0x71: return 0x2751; case 0x75: return 0x25C6; case 0x76: return 0x2756; case 0x77: return 0x2B25;
            case 0x9F: return 0x2022; case 0xA7: return 0x25AA; case 0xA8: return 0x25FB; case 0xB7: return 0x2022; case 0xD8: return 0x27A2; case 0xDF: return 0x2190; case 0xE0: return 0x2192; case 0xE1: return 0x2191; case 0xE2: return 0x2193;
            case 0xE8: return 0x2794; case 0xF0: return 0x21E8; case 0xFB: return 0x2717; case 0xFC: return 0x2713; case 0xFD: return 0x2612; case 0xFE: return 0x2611; case 0x4A: return 0x263A; case 0x4C: return 0x2639;
            default: return 0;
        }
    }
    if (f.find("symbol") == std::string::npos) return 0;
    if (c >= 0x20 && c < 0x7F) u = kSymbolLow[c - 0x20]; else if (c >= 0xA0 && c < 0xFF) u = kSymbolHigh[c - 0xA0];
    return u == 0xFFFD || (u >= 0xE000 && u < 0xF900) ? 0 : u;
}
int westernByte(char16_t c) {
    static const char16_t k[] = u"\u20AC\u0081\u201A\u0192\u201E\u2026\u2020\u2021\u02C6\u2030\u0160\u2039\u0152\u008D\u017D\u008F\u0090\u2018\u2019\u201C\u201D\u2022\u2013\u2014\u02DC\u2122\u0161\u203A\u0153\u009D\u017E\u0178";
    if (c >= 0x20 && c < 0x7F) return c;
    if (c >= 0xA0 && c < 0x100) return c;
    for (int i = 0; i < 32; ++i) if (k[i] == c && c > 0xFF) return 0x80 + i;
    return -1;
}

}  // namespace wr::rtf
