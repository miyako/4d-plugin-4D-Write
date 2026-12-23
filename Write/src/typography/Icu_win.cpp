// Windows: icudtl.dat is embedded as RCDATA "ICUDTL" and handed to ICU before the first text call.
#if defined(_WIN32)
#include <windows.h>
// The Skia archive builds ICU as a static library whose functions end in _skiko, not _74.
#define U_STATIC_IMPLEMENTATION
#define U_DISABLE_VERSION_SUFFIX 1
#define U_HAVE_LIB_SUFFIX 1
#define U_LIB_SUFFIX_C_NAME _skiko
#include "third_party/externals/icu/source/common/unicode/udata.h"

bool SkLoadICU();

namespace wr {
bool setIcuData(const void* data) {
    UErrorCode e = U_ZERO_ERROR;
    udata_setCommonData(data, &e);
    return U_SUCCESS(e);
}
void loadIcu() { SkLoadICU(); }
}  // namespace wr

// Replaces Skia's own function, which SkUnicodes::ICU::Make() calls and which accepts only a file
// icudtl.dat beside the program. The linker takes this one: write_render comes before Skia's libraries.
bool SkLoadICU() {
    static const bool loaded = [] {
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&SkLoadICU), &m);
        HRSRC r = FindResourceW(m, L"ICUDTL", MAKEINTRESOURCEW(10));  // RT_RCDATA
        HGLOBAL g = r ? LoadResource(m, r) : nullptr;
        return g && wr::setIcuData(LockResource(g));
    }();
    return loaded;
}
#endif
