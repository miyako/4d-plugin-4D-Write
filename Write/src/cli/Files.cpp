#include "Files.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace wr::cli {
namespace fs = std::filesystem;

fs::path pathOf(const std::string& s) {
    fs::path p(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#if defined(_WIN32)
    // Windows takes more than 260 characters only with this prefix. A folder ends at 248; the temporary file adds some.
    std::error_code e;
    if (fs::path full = fs::absolute(p, e).lexically_normal().make_preferred(); !e && full.native().size() > 230 && full.native().rfind(L"\\\\?\\", 0) != 0)
        p = full.native().rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + full.native().substr(1) : L"\\\\?\\" + full.native();
#endif
    return p;
}
void binaryStreams() {
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
}
Result<Bytes> readFile(const std::string& path) {
    Result<Bytes> r;
    if (path == "-") {
        char b[65536];
        for (std::size_t n; (n = std::fread(b, 1, sizeof b, stdin)) > 0;) r.value.insert(r.value.end(), b, b + n);
        return r;
    }
    std::error_code e;
    fs::path p = pathOf(path);
    if (!fs::exists(p, e)) { r.error = Err::notFound; return r; }
    if (fs::is_directory(p, e)) { r.error = Err::notRead; return r; }
    std::ifstream f(p, std::ios::binary);
    if (!f) { r.error = Err::notRead; return r; }
    r.value.assign(std::istreambuf_iterator<char>(f), {});
    if (f.bad()) r.error = Err::notRead;
    return r;
}
Err writeFile(const std::string& path, const Bytes& b) {
    if (path == "-") return std::fwrite(b.data(), 1, b.size(), stdout) == b.size() && !std::fflush(stdout) ? Err::ok : Err::notSaved;
    fs::path p = pathOf(path), t = p;
#if defined(_WIN32)
    t += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
#else
    t += "." + std::to_string(getpid()) + ".tmp";
#endif
    std::error_code e;
    std::FILE* f =
#if defined(_WIN32)
        _wfopen(t.c_str(), L"wb");
#else
        std::fopen(t.c_str(), "wb");
#endif
    if (!f) return fs::is_directory(p.has_parent_path() ? p.parent_path() : fs::path("."), e) ? Err::notSaved : Err::notFound;
    bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size() && !std::fflush(f);
#if defined(_WIN32)
    ok = ok && !_commit(_fileno(f));
#else
    ok = ok && !fsync(fileno(f));
#endif
    ok = !std::fclose(f) && ok;
    if (ok) fs::rename(t, p, e);
    if (ok && !e) return Err::ok;
    std::error_code ignored;
    fs::remove(t, ignored);
    return ok ? Err::notSaved : Err::notSaved;
}
bool inside(const fs::path& root, const fs::path& file) {
    // Absolute first: for a relative path to a new file, Visual C++ gives back a relative path.
    std::error_code e, e2, e3;
    fs::path base = fs::absolute(root, e);
    fs::path r = fs::weakly_canonical(base, e2), f = fs::weakly_canonical(file.is_absolute() ? file : base / file, e3);
    if (e || e2 || e3) return false;
    auto [a, b] = std::mismatch(r.begin(), r.end(), f.begin(), f.end());
    (void)b;
    return a == r.end() || (std::next(a) == r.end() && a->empty());
}
}  // namespace wr::cli
