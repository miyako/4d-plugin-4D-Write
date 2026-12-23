// Comparable text, by ICU's own functions.
#include "Typography.h"
// The Skia archive builds ICU as a static library whose functions end in _skiko.
#define U_STATIC_IMPLEMENTATION
#define U_DISABLE_VERSION_SUFFIX 1
#define U_HAVE_LIB_SUFFIX 1
#define U_LIB_SUFFIX_C_NAME _skiko
#include "third_party/externals/icu/source/common/unicode/uchar.h"
#include "third_party/externals/icu/source/common/unicode/unorm2.h"
#include "third_party/externals/icu/source/common/unicode/utf16.h"

namespace wr {

std::u16string foldText(std::u16string_view in, bool matchCase) {
    bool plain = true;
    for (char16_t c : in) if (c >= 0xC0 || c == 0xA0 || c == 0xB5) { plain = false; break; }
    std::u16string s(in);
    for (char16_t& c : s) { if (c == 0xA0) c = u' '; if (!matchCase && c >= u'A' && c <= u'Z') c = char16_t(c + 32); }
    if (plain) return s;
    installTypography();                          // loads the data
    UErrorCode e = U_ZERO_ERROR;
    const UNormalizer2* n = unorm2_getNFDInstance(&e);
    auto decomposed = [&](const std::u16string& t) {
        std::u16string o(t.size() * 4 + 16, u'\0');
        UErrorCode r = U_ZERO_ERROR;
        std::int32_t k = unorm2_normalize(n, reinterpret_cast<const UChar*>(t.data()), std::int32_t(t.size()), reinterpret_cast<UChar*>(o.data()), std::int32_t(o.size()), &r);
        if (U_FAILURE(r)) return t;
        o.resize(std::size_t(k));
        return o;
    };
    if (U_FAILURE(e)) return s;
    if (!matchCase) {
        std::u16string f;
        for (std::size_t i = 0; i < s.size();) { UChar32 c; U16_NEXT(s.data(), i, s.size(), c); c = u_foldCase(c, U_FOLD_CASE_DEFAULT); if (c > 0xFFFF) { f += U16_LEAD(c); f += U16_TRAIL(c); } else f += char16_t(c); }
        s = std::move(f);
    }
    return decomposed(s);
}

std::u16string withCase(std::u16string_view s, Case kind) {
    installTypography();
    std::u16string out(s);
    bool start = true;
    for (std::int32_t i = 0, n = std::int32_t(s.size()); i < n;) {
        std::int32_t at = i;
        UChar32 c;
        U16_NEXT(s.data(), i, n, c);
        UChar32 to = c;
        switch (kind) {
            case Case::lower: to = u_tolower(c); break;
            case Case::upper: to = u_toupper(c); break;
            case Case::title: to = start ? u_totitle(c) : u_tolower(c); break;
            case Case::toggle: to = u_isupper(c) ? u_tolower(c) : u_toupper(c); break;
        }
        start = !u_isalnum(c) && c != 0x27 && c != 0x2019;
        if (U16_LENGTH(to) != i - at) continue;
        std::int32_t k = at;
        U16_APPEND_UNSAFE(out, k, to);
    }
    return out;
}

}  // namespace wr
