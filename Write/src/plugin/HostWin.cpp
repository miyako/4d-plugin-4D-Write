// Windows: presentation, appearance, clipboard, input method (IMM32) and printing (GDI).
// Presentation, printing and the window subclass come from 4D Chart, Copyright (c) 2026 Keisuke Miyako (MIT);
// see THIRD-PARTY-NOTICES/4D-Chart.txt. The clipboard comes from 4D Draw.
#include "Adapter.h"
#include "AccessWin.h"
#if defined(_WIN32)
#include "Net.h"
#include "core/Text.h"
#include "render/Render.h"
#include <winsock2.h>
#include <windows.h>
#include <commdlg.h>
#include <imm.h>
#include <spellcheck.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace wr::plugin {

namespace {
std::wstring widen(const std::string& s) {
    int n = s.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(std::size_t(n), L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    int n = w.empty() ? 0 : WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(std::size_t(n), '\0');
    if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::u16string_view view(const std::wstring& w) { return {reinterpret_cast<const char16_t*>(w.data()), w.size()}; }
// Premultiplied pixels over white paper: GDI ignores alpha, so transparent pixels would come out black.
void overWhite(Bytes& bgra) {
    for (std::size_t i = 0; i + 3 < bgra.size(); i += 4) {
        unsigned a = 255u - bgra[i + 3];
        for (std::size_t k = 0; k < 3; ++k) bgra[i + k] = std::uint8_t(std::min(255u, bgra[i + k] + a));
        bgra[i + 3] = 255;
    }
}
BITMAPINFO dib(int width, int height) {
    BITMAPINFO b{};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = width;
    b.bmiHeader.biHeight = -height;               // top down
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    b.bmiHeader.biCompression = BI_RGB;
    return b;
}
}  // namespace

// ---- presentation ----------------------------------------------------------------------------------------------------

double backingScale(const DrawTarget& t) {
    HDC dc = static_cast<HDC>(t.context);
    if (!dc) return 1;
    POINT p[2] = {{0, 0}, {100, 100}};            // 4D scales with the DC's transform
    if (LPtoDP(dc, p, 2)) if (double s = (p[1].x - p[0].x) / 100.0; s >= 1 && s <= 4) return s;
    int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    return dpi > 0 ? dpi / 96.0 : 1;
}
void present(const DrawTarget& t, const void* pixels, int width, int height, std::size_t row) {
    HDC dc = static_cast<HDC>(t.context);
    if (!dc || width <= 0 || height <= 0) return;
    BITMAPINFO b = dib(int(row / 4), height);
    Bytes paper;
    if (t.printing) {
        paper.assign(static_cast<const std::uint8_t*>(pixels), static_cast<const std::uint8_t*>(pixels) + row * std::size_t(height));
        overWhite(paper);
        pixels = paper.data();
    }
    int saved = SaveDC(dc);
    if (t.printing) {                             // 4D's print DC is in device pixels, the area in points
        SetMapMode(dc, MM_ANISOTROPIC);
        SetWindowExtEx(dc, 72, 72, nullptr);
        SetViewportExtEx(dc, GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY), nullptr);
    }
    SetStretchBltMode(dc, t.printing ? HALFTONE : COLORONCOLOR);
    if (t.printing) SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, int(t.area.x), int(t.area.y), int(t.area.width + 0.5), int(t.area.height + 0.5), 0, 0, width, height, pixels, &b, DIB_RGB_COLORS, SRCCOPY);
    RestoreDC(dc, saved);
}
bool presentPdf(const DrawTarget&, const Bytes&) { return false; }
bool darkMode() {
    DWORD v = 1, n = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS && v == 0;
}
bool highContrast() {
    HIGHCONTRASTW h{};
    h.cbSize = sizeof h;
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof h, &h, 0) && (h.dwFlags & HCF_HIGHCONTRASTON);
}
bool rightButtonDown() { return GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) & 0x8000; }
bool mouseButtonDown() { return GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000; }
void setCursor(const std::string& n) {
    LPWSTR id = n == "ibeam" ? IDC_IBEAM : n == "move" ? IDC_SIZEALL : n == "hand" ? IDC_HAND
              : n == "resize-ew" ? IDC_SIZEWE : n == "resize-ns" ? IDC_SIZENS : IDC_ARROW;
    SetCursor(LoadCursorW(nullptr, id));
}
std::string nativePath(const std::string& path) { return path; }
std::string systemPathOf(const std::string& path) { return path; }

// ---- clipboard ---------------------------------------------------------------------------------------------------------

namespace {
struct Clipboard {
    bool open;
    Clipboard() : open(OpenClipboard(nullptr)) {}
    ~Clipboard() { if (open) CloseClipboard(); }
    static Bytes data(UINT format) {
        HANDLE h = GetClipboardData(format);
        const void* p = h ? GlobalLock(h) : nullptr;
        if (!p) return {};
        auto* b = static_cast<const std::uint8_t*>(p);
        Bytes out(b, b + GlobalSize(h));
        GlobalUnlock(h);
        return out;
    }
    static bool put(UINT format, const void* d, std::size_t n) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
        if (!h) return false;
        if (void* p = GlobalLock(h)) { std::memcpy(p, d, n); GlobalUnlock(h); }
        if (SetClipboardData(format, h)) return true;
        GlobalFree(h);
        return false;
    }
};
UINT fragmentFormat() { return RegisterClipboardFormatW(L"4D Write fragment"); }
UINT rtfFormat() { return RegisterClipboardFormatW(L"Rich Text Format"); }
UINT htmlFormat() { return RegisterClipboardFormatW(L"HTML Format"); }
UINT pngFormat() { return RegisterClipboardFormatW(L"PNG"); }
UINT svgFormat() { return RegisterClipboardFormatW(L"image/svg+xml"); }
// A device-independent bitmap, drawn by GDI into 32-bit pixels.
Bytes pngOfDib(const Bytes& d) {
    if (d.size() < sizeof(BITMAPINFOHEADER)) return {};
    auto* h = reinterpret_cast<const BITMAPINFOHEADER*>(d.data());
    int w = h->biWidth, y = std::abs(h->biHeight);
    if (w <= 0 || y <= 0 || double(w) * y > 100e6) return {};
    std::size_t colors = h->biBitCount <= 8 ? (h->biClrUsed ? h->biClrUsed : std::size_t(1) << h->biBitCount) : 0;
    std::size_t at = h->biSize + colors * sizeof(RGBQUAD) + (h->biSize == sizeof(BITMAPINFOHEADER) && h->biCompression == BI_BITFIELDS ? 12 : 0);
    if (at >= d.size()) return {};
    BITMAPINFO b = dib(w, y);
    void* pixels = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP m = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &pixels, nullptr, 0);
    Bytes out;
    if (m) {
        HGDIOBJ old = SelectObject(dc, m);
        StretchDIBits(dc, 0, 0, w, y, 0, 0, w, y, d.data() + at, reinterpret_cast<const BITMAPINFO*>(h), DIB_RGB_COLORS, SRCCOPY);
        GdiFlush();
        auto* p = static_cast<std::uint8_t*>(pixels);
        for (std::size_t i = 3; i < std::size_t(w) * std::size_t(y) * 4; i += 4) p[i] = 255;
        if (auto png = encodePixels(pixels, w, y, std::size_t(w) * 4, 1)) out = png.value;
        SelectObject(dc, old);
        DeleteObject(m);
    }
    DeleteDC(dc);
    return out;
}
}  // namespace

// The clipboard's HTML starts with a header that gives byte offsets.
std::string wrapHtml(const std::string& page) {
    const std::string before = "<html><body>\r\n<!--StartFragment-->", after = "<!--EndFragment-->\r\n</body></html>";
    char h[200];
    const char* form = "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n";
    unsigned n = unsigned(std::snprintf(h, sizeof h, form, 0u, 0u, 0u, 0u)), from = n + unsigned(before.size()), to = from + unsigned(page.size());
    std::snprintf(h, sizeof h, form, n, to + unsigned(after.size()), from, to);
    return h + before + page + after;
}
std::string unwrapHtml(const Bytes& b) {
    std::string s(b.begin(), b.end());
    s.resize(std::min(s.size(), s.find('\0')));
    auto offset = [&](const char* name) { std::size_t i = s.find(name); return i == std::string::npos ? 0ul : std::strtoul(s.c_str() + i + std::strlen(name), nullptr, 10); };
    std::size_t from = offset("StartFragment:"), to = offset("EndFragment:");
    return from && from < to && to <= s.size() ? s.substr(from, to - from) : std::string();
}

Host::Clipboard readClipboard() {
    Clipboard c;
    Host::Clipboard out;
    if (!c.open) return out;
    if (Bytes f = c.data(fragmentFormat()); f.size() > 8) {                       // GlobalSize may be larger than what was put there: the length is in front
        std::uint64_t n = 0;
        std::memcpy(&n, f.data(), 8);
        if (n <= f.size() - 8) out.fragment.assign(f.begin() + 8, f.begin() + 8 + std::ptrdiff_t(n));
    }
    Bytes t = c.data(CF_UNICODETEXT);
    std::wstring w(t.size() / 2, L'\0');
    if (!w.empty()) std::memcpy(w.data(), t.data(), w.size() * 2);
    out.text = narrow(w.substr(0, w.find(L'\0')));
    out.html = unwrapHtml(c.data(htmlFormat()));
    Bytes r = c.data(rtfFormat());
    out.rtf.assign(r.begin(), std::find(r.begin(), r.end(), std::uint8_t(0)));
    Bytes svg = c.data(svgFormat()), png = c.data(pngFormat());
    while (!svg.empty() && !svg.back()) svg.pop_back();                          // text formats end with a zero
    if (!png.empty() && !pictureInfo(png).mime.empty()) out.picture = std::move(png);
    else if (!svg.empty() && !pictureInfo(svg).mime.empty()) out.picture = std::move(svg);
    else out.picture = pngOfDib(c.data(CF_DIB));
    return out;
}
void writeClipboard(const Host::Clipboard& k) {
    Clipboard c;
    if (!c.open || !EmptyClipboard()) return;
    if (!k.fragment.empty()) {
        std::uint64_t n = k.fragment.size();
        Bytes b(8);
        std::memcpy(b.data(), &n, 8);
        b.insert(b.end(), k.fragment.begin(), k.fragment.end());
        c.put(fragmentFormat(), b.data(), b.size());
    }
    if (!k.rtf.empty()) c.put(rtfFormat(), k.rtf.c_str(), k.rtf.size() + 1);
    if (!k.html.empty()) { std::string h = wrapHtml(k.html); c.put(htmlFormat(), h.c_str(), h.size() + 1); }
    if (!k.text.empty()) {
        std::wstring w;
        wchar_t last = 0;
        for (wchar_t x : widen(k.text)) { if (x == L'\r' || (x == L'\n' && last != L'\r')) w += L"\r\n"; else if (x != L'\n') w += x; last = x; }
        c.put(CF_UNICODETEXT, w.c_str(), (w.size() + 1) * 2);
    }
    if (k.picture.empty()) return;
    std::string mime = pictureInfo(k.picture).mime;
    if (mime == "image/svg+xml") c.put(svgFormat(), k.picture.data(), k.picture.size());
    Bytes png;
    if (mime == "image/png") png = k.picture;
    else if (AssetPtr a = makeAsset(k.picture)) png = rasterize(*a, 2);
    if (!png.empty()) c.put(pngFormat(), png.data(), png.size());
    Pixels p = pixels(png);                                       // for programs that know only bitmaps
    if (!p.width) return;
    overWhite(p.bgra);
    BITMAPINFO b = dib(p.width, p.height);
    b.bmiHeader.biHeight = p.height;                                              // bottom up, as every program expects
    std::size_t row = std::size_t(p.width) * 4;
    Bytes d(sizeof b.bmiHeader + p.bgra.size());
    std::memcpy(d.data(), &b.bmiHeader, sizeof b.bmiHeader);
    for (int y = 0; y < p.height; ++y) std::memcpy(d.data() + sizeof b.bmiHeader + std::size_t(p.height - 1 - y) * row, p.bgra.data() + std::size_t(y) * row, row);
    c.put(CF_DIB, d.data(), d.size());
}

// ---- printing ------------------------------------------------------------------------------------------------------------

namespace {
// The paper, copies, sides and colour: drivers merge it with their own settings.
DEVMODEW paperMode(const PrintJob& job, const std::wstring& printer) {
    DEVMODEW d{};
    d.dmSize = sizeof d;
    d.dmSpecVersion = DM_SPECVERSION;
    wcsncpy_s(d.dmDeviceName, printer.c_str(), _TRUNCATE);
    d.dmFields = DM_ORIENTATION | DM_COPIES | DM_COLOR;
    d.dmCopies = short(std::clamp(job.settings.copies, 1, 9999));
    d.dmColor = job.settings.color == 1 ? DMCOLOR_MONOCHROME : DMCOLOR_COLOR;
    d.dmFields |= DM_COLLATE;
    d.dmCollate = job.settings.collate ? DMCOLLATE_TRUE : DMCOLLATE_FALSE;
    if (job.settings.duplex) { d.dmFields |= DM_DUPLEX; d.dmDuplex = job.settings.binding ? DMDUP_HORIZONTAL : DMDUP_VERTICAL; }
    if (job.settings.source > 0) { d.dmFields |= DM_DEFAULTSOURCE; d.dmDefaultSource = short(job.settings.source); }
    d.dmOrientation = job.paperWidth > job.paperHeight ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    double shorter = std::min(job.paperWidth, job.paperHeight), longer = std::max(job.paperWidth, job.paperHeight);
    static const struct { short code; double w, h; } known[] = {{DMPAPER_LETTER, 612, 792}, {DMPAPER_LEGAL, 612, 1008}, {DMPAPER_A4, 595.28, 841.89}, {DMPAPER_A3, 841.89, 1190.55}, {DMPAPER_A5, 419.53, 595.28}};
    for (const auto& k : known) if (std::fabs(k.w - shorter) < 2 && std::fabs(k.h - longer) < 2) { d.dmFields |= DM_PAPERSIZE; d.dmPaperSize = k.code; return d; }
    d.dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH;
    d.dmPaperSize = DMPAPER_USER;
    d.dmPaperWidth = short(shorter / 72 * 254 + 0.5);
    d.dmPaperLength = short(longer / 72 * 254 + 0.5);
    return d;
}
// winspool.drv is loaded at run time, so that the plugin imports only the usual system libraries.
std::wstring defaultPrinter() {
    HMODULE m = LoadLibraryW(L"winspool.drv");
    auto get = m ? reinterpret_cast<BOOL(WINAPI*)(LPWSTR, LPDWORD)>(GetProcAddress(m, "GetDefaultPrinterW")) : nullptr;
    DWORD n = 0;
    if (get) get(nullptr, &n);
    std::wstring s(n, L'\0');
    bool ok = n && get(s.data(), &n);
    if (m) FreeLibrary(m);
    return ok ? s.substr(0, s.find(L'\0')) : std::wstring();
}
HGLOBAL global(const void* d, std::size_t n) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
    if (void* p = h ? GlobalLock(h) : nullptr) { std::memcpy(p, d, n); GlobalUnlock(h); }
    return h;
}
HGLOBAL deviceNames(const std::wstring& device) {
    std::wstring s(sizeof(DEVNAMES) / 2, L'\0');
    auto start = WORD(s.size());
    s += L'\0';                                   // driver
    s += device + L'\0';
    s += L'\0';                                   // output
    DEVNAMES n{start, WORD(start + 1), WORD(start + 2 + device.size()), 0};
    std::memcpy(s.data(), &n, sizeof n);
    return global(s.data(), s.size() * 2);
}
}  // namespace

// Pages are drawn into the printer as they are laid out. Merged documents are one job.
class WinPrinter final : public Printer {
public:
    explicit WinPrinter(HDC dc, const PrintJob& job) : dc_(dc), job_(job) {}
    ~WinPrinter() override { if (started_) AbortDoc(dc_); DeleteDC(dc_); }
    Err start() {
        std::wstring title = widen(job_.title), output = job_.settings.destination != 1 ? widen(job_.settings.path) : std::wstring();
        DOCINFOW info{};
        info.cbSize = sizeof info;
        info.lpszDocName = title.c_str();
        info.lpszOutput = output.empty() ? nullptr : output.c_str();
        if (StartDocW(dc_, &info) <= 0) return GetLastError() == ERROR_CANCELLED ? Err::cancelled : Err::print;
        started_ = true;
        return Err::ok;
    }
    Err add(const LayoutPtr& l) override {
        double x = GetDeviceCaps(dc_, LOGPIXELSX) / 72.0, y = GetDeviceCaps(dc_, LOGPIXELSY) / 72.0;             // printer pixels per point
        int last = job_.settings.last < 0 ? l->pages() : std::min(l->pages(), job_.settings.last);
        PageLook look;
        look.paper = -1;
        for (int page = std::max(0, job_.settings.first - 1); page < last; ++page) {
            const Page& p = l->page(page);
            // The sheet is the whole paper. On smaller paper, chosen in the dialog, it is reduced.
            double fit = std::min({job_.settings.scale / 100, (GetDeviceCaps(dc_, PHYSICALWIDTH) + 2) / (p.width * x), (GetDeviceCaps(dc_, PHYSICALHEIGHT) + 2) / (p.height * y)});
            double scale = std::min(x * fit, 600 / 72.0);                         // 600 dpi is enough
            int w = 0, h = 0;
            auto image = pageImage(*l, page, scale, look, &w, &h);
            if (!image) return image.error;
            overWhite(image.value);
            if (StartPage(dc_) <= 0) return Err::print;
            BITMAPINFO b = dib(w, h);
            int left = -GetDeviceCaps(dc_, PHYSICALOFFSETX), top = -GetDeviceCaps(dc_, PHYSICALOFFSETY);         // 0,0 is the corner of the printable area
            SetStretchBltMode(dc_, HALFTONE);
            SetBrushOrgEx(dc_, 0, 0, nullptr);
            StretchDIBits(dc_, left, top, int(w / scale * x * fit + 0.5), int(h / scale * y * fit + 0.5), 0, 0, w, h, image.value.data(), &b, DIB_RGB_COLORS, SRCCOPY);
            if (EndPage(dc_) <= 0) return Err::print;
        }
        return Err::ok;
    }
    Err finish() override { started_ = false; return EndDoc(dc_) > 0 ? Err::ok : Err::print; }
private:
    HDC dc_;
    PrintJob job_;
    bool started_ = false;
};

Result<std::unique_ptr<Printer>> startPrinting(const PrintJob& job) {
    std::wstring printer = job.printer.empty() ? defaultPrinter() : widen(job.printer);
    DEVMODEW mode = paperMode(job, printer);
    HDC dc = nullptr;
    if (job.dialog) {
        PRINTDLGW d{};
        d.lStructSize = sizeof d;
        d.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
        d.hwndOwner = GetActiveWindow();
        if (!printer.empty()) d.hDevNames = deviceNames(printer);
        d.hDevMode = global(&mode, sizeof mode);
        bool ok = PrintDlgW(&d);
        if (d.hDevMode) GlobalFree(d.hDevMode);
        if (d.hDevNames) GlobalFree(d.hDevNames);
        if (!ok) return {nullptr, CommDlgExtendedError() ? Err::print : Err::cancelled};
        dc = d.hDC;
    } else if (!printer.empty()) dc = CreateDCW(L"WINSPOOL", printer.c_str(), nullptr, &mode);
    if (!dc) return {nullptr, Err::print};
    auto p = std::make_unique<WinPrinter>(dc, job);
    if (Err e = p->start(); e != Err::ok) return {nullptr, e};
    return {std::move(p), Err::ok};
}

// ---- pictures from the network --------------------------------------------------------------------------------------------

namespace {
struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } operator HINTERNET() const { return h; } };
}
Bytes download(const std::string& url) {
    constexpr std::size_t kMost = 20u << 20;
    const ULONGLONG end = GetTickCount64() + 10000;
    std::string at = url;
    for (int hop = 0; hop < 5; ++hop) {           // each redirect is checked as the first address was
        if (!publicUrl(at)) return {};
        std::wstring w = widen(at);
        wchar_t host[256], path[4096];
        URL_COMPONENTS u{};
        u.dwStructSize = sizeof u;
        u.lpszHostName = host;
        u.dwHostNameLength = 256;
        u.lpszUrlPath = path;
        u.dwUrlPathLength = 4096;
        if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return {};
        Handle session{WinHttpOpen(L"Mozilla/5.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
        if (!session.h) return {};
        WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
        Handle server{WinHttpConnect(session, host, u.nPort, 0)};
        Handle request{server.h ? WinHttpOpenRequest(server, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr};
        if (!request.h) return {};
        DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
        if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr)) return {};
        DWORD status = 0, n = sizeof status;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &n, WINHTTP_NO_HEADER_INDEX);
        if (status >= 300 && status < 400) {
            wchar_t next[4096];
            n = sizeof next;
            if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, next, &n, WINHTTP_NO_HEADER_INDEX)) return {};
            std::string to = narrow({next, n / 2});
            if (to.rfind("//", 0) == 0) to = "https:" + to;
            else if (!to.empty() && to[0] == '/') to = "https://" + narrow(host) + ":" + std::to_string(u.nPort) + to;
            at = to;
            continue;
        }
        if (status != 200) return {};
        Bytes out;
        for (;;) {
            std::uint8_t part[16384];
            if (!WinHttpReadData(request, part, sizeof part, &n)) return {};
            if (!n) return out;
            out.insert(out.end(), part, part + n);
            if (out.size() > kMost || GetTickCount64() > end) return {};
        }
    }
    return {};
}

// ---- spelling --------------------------------------------------------------------------------------------------------------

namespace {
template <class T> struct Com {                   // releases what it holds
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};
// 4D has set COM up on its main thread. The checker of the last language is kept.
ISpellChecker* checker(const std::string& language, bool same = false) {
    static std::string known = "?";
    static ISpellChecker* last = nullptr;
    if (same || language == known) return last;
    if (last) last->Release();
    last = nullptr;
    known = language;
    Com<ISpellCheckerFactory> f;
    if (FAILED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER, __uuidof(ISpellCheckerFactory), reinterpret_cast<void**>(&f.p)))) return nullptr;
    std::wstring tag = widen(language.empty() ? "en-US" : language);
    BOOL there = FALSE;
    if (SUCCEEDED(f->IsSupported(tag.c_str(), &there)) && there) f->CreateSpellChecker(tag.c_str(), &last);
    return last;
}
}  // namespace
std::vector<Range> misspelled(const std::u16string& text, const std::string& language) {
    std::vector<Range> out;
    if (language.rfind("ja", 0) == 0 || text.empty()) return out;                 // SPL-3
    runOnMainThread([&] {
        ISpellChecker* c = checker(language);
        std::wstring w(reinterpret_cast<const wchar_t*>(text.data()), text.size());
        Com<IEnumSpellingError> all;
        if (!c || FAILED(c->Check(w.c_str(), &all.p)) || !all) return;
        for (;;) {
            Com<ISpellingError> e;
            if (all->Next(&e.p) != S_OK) return;
            ULONG start = 0, length = 0;
            e->get_StartIndex(&start);
            e->get_Length(&length);
            if (length && start + length <= text.size()) out.push_back({std::int32_t(start), std::int32_t(start + length)});
        }
    });
    return out;
}
std::vector<std::string> suggestions(const std::string& word, const std::string& language) {
    std::vector<std::string> out;
    runOnMainThread([&] {
        ISpellChecker* c = checker(language);
        Com<IEnumString> all;
        if (!c || FAILED(c->Suggest(widen(word).c_str(), &all.p)) || !all) return;
        for (LPOLESTR s = nullptr; all->Next(1, &s, nullptr) == S_OK; s = nullptr) { out.push_back(narrow(s)); CoTaskMemFree(s); }
    });
    return out;
}
void learn(const std::string& word) { runOnMainThread([&] { if (ISpellChecker* c = checker({}, true)) c->Add(widen(word).c_str()); }); }

// ---- input method ----------------------------------------------------------------------------------------------------------
// The focused 4D window is subclassed while text is typed: the editor draws the composition, and the candidate
// window follows the caret. Other keys keep arriving through 4D's area events.

namespace {
struct Hook { TextInputClient* client = nullptr; HWND window = nullptr; WNDPROC previous = nullptr; Rect area; bool resting = false, lent = false; int tall = -1; } hook;
struct Script { bool on = false; std::wstring composition, result; } script;     // WR_IME_TEST

// 4D takes the input context away from a window while none of its own fields is edited: without one no input method opens.
void lendContext(HWND w) {
    if (HIMC c = ImmGetContext(w)) { ImmReleaseContext(w, c); return; }
    hook.lent = ImmAssociateContextEx(w, nullptr, IACE_DEFAULT);
}
void takeContextBack(HWND w) { hook.tall = -1; if (std::exchange(hook.lent, false)) ImmAssociateContextEx(w, nullptr, 0); }
double scaleOf(HWND w) { UINT d = GetDpiForWindow(w); return d ? d / 96.0 : 1; }
std::wstring composed(HIMC c, DWORD kind) {
    if (script.on) return kind == GCS_RESULTSTR ? script.result : script.composition;
    LONG n = c ? ImmGetCompositionStringW(c, kind, nullptr, 0) : 0;
    std::wstring s(std::size_t(std::max<LONG>(0, n)) / 2, L'\0');
    if (!s.empty()) ImmGetCompositionStringW(c, kind, s.data(), DWORD(n));
    return s;
}
void place(HWND w) {
    auto r = hook.client ? hook.client->composed(0) : std::nullopt;
    HIMC c = r ? ImmGetContext(w) : nullptr;
    if (!c) return;
    double k = scaleOf(w);
    POINT at{LONG((hook.area.x + r->x) * k), LONG((hook.area.y + r->y) * k)};
    COMPOSITIONFORM f{};
    f.dwStyle = CFS_POINT;
    f.ptCurrentPos = at;
    ImmSetCompositionWindow(c, &f);
    LOGFONTW font{};                              // tells the input method the direction (IME-3)
    bool tall = hook.client->vertical();
    font.lfHeight = -LONG(std::max(8.0, tall ? r->width : r->height) * k);
    font.lfCharSet = DEFAULT_CHARSET;
    font.lfEscapement = font.lfOrientation = tall ? 2700 : 0;
    wcscpy_s(font.lfFaceName, tall ? L"@Yu Gothic" : L"Yu Gothic");
    ImmSetCompositionFontW(c, &font);
    CANDIDATEFORM d{};
    d.dwStyle = CFS_EXCLUDE;
    d.ptCurrentPos = at;
    d.rcArea = {at.x, at.y, at.x + LONG(std::max(1.0, r->width) * k), at.y + LONG(r->height * k)};
    ImmSetCandidateWindow(c, &d);
    ImmReleaseContext(w, c);
}
void invalidate(HWND w) {
    double k = scaleOf(w);
    RECT r{LONG(hook.area.x * k), LONG(hook.area.y * k), LONG(hook.area.right() * k), LONG(hook.area.bottom() * k)};
    InvalidateRect(w, &r, FALSE);
}
LRESULT CALLBACK inputProc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (LRESULT r = 0; m == WM_GETOBJECT && accessAnswer(w, a, b, r)) return r;
    if (TextInputClient* client = hook.client; client && w == hook.window && !hook.resting) switch (m) {
        case WM_IME_SETCONTEXT: b &= ~LPARAM(ISC_SHOWUICOMPOSITIONWINDOW); break;
        case WM_IME_STARTCOMPOSITION: place(w); return 0;
        case WM_IME_COMPOSITION: {
            HIMC c = script.on ? nullptr : ImmGetContext(w);
            if (b & GCS_RESULTSTR) { std::wstring s = composed(c, GCS_RESULTSTR); client->insertText(view(s)); }
            if (b & GCS_COMPSTR) {
                std::wstring s = composed(c, GCS_COMPSTR);
                LONG caret = (b & GCS_CURSORPOS) && c ? ImmGetCompositionStringW(c, GCS_CURSORPOS, nullptr, 0) : LONG(s.size());
                Range clause;                     // the target of the conversion
                std::vector<BYTE> kinds(s.size());
                LONG n = c && !kinds.empty() ? ImmGetCompositionStringW(c, GCS_COMPATTR, kinds.data(), DWORD(kinds.size())) : 0;
                for (LONG i = 0; i < n; ++i) if (kinds[std::size_t(i)] == ATTR_TARGET_CONVERTED || kinds[std::size_t(i)] == ATTR_TARGET_NOTCONVERTED) { if (clause.empty()) clause.first = std::int32_t(i); clause.last = std::int32_t(i) + 1; }
                client->setMarkedText(view(s), std::int32_t(std::clamp<LONG>(caret, 0, LONG(s.size()))), clause);
            }
            if (c) ImmReleaseContext(w, c);
            place(w);
            invalidate(w);
            return 0;
        }
        case WM_IME_ENDCOMPOSITION: client->unmarkText(); invalidate(w); return 0;
        default: break;
    }
    WNDPROC previous = w == hook.window ? hook.previous : nullptr;
    return previous ? CallWindowProcW(previous, w, m, a, b) : DefWindowProcW(w, m, a, b);
}

// WR_IME_TEST: key messages through 4D's loop, then the messages of a composition and its commit.
void CALLBACK testTick(HWND, UINT, UINT_PTR id, DWORD) {
    static int stage = 0;
    static const ULONGLONG start = GetTickCount64();
    ULONGLONG t = GetTickCount64() - start;
    HWND w = hook.window;
    auto compose = [&](const wchar_t* composition, const wchar_t* result, LPARAM flags) { script = {true, composition, result}; SendMessageW(w, WM_IME_COMPOSITION, 0, flags); script = {}; };
    if (!hook.client || !IsWindow(w)) { KillTimer(nullptr, id); return; }
    if (HIMC c = ImmGetContext(w)) ImmReleaseContext(w, c); else if (t > 200) { if (tracing()) std::fprintf(stderr, "WR no input context\n"); KillTimer(nullptr, id); return; }     // a real input method could not open
    if (stage == 0 && t > 200) { for (wchar_t k : {L'A', L'B'}) { PostMessageW(w, WM_KEYDOWN, k, 1); PostMessageW(w, WM_KEYUP, k, LPARAM(0xC0000001)); } stage = 1; }
    else if (stage == 1 && t > 600) { SendMessageW(w, WM_IME_STARTCOMPOSITION, 0, 0); compose(L"\u306B\u307B\u3093", L"", GCS_COMPSTR | GCS_CURSORPOS); stage = 2; }
    else if (stage == 2 && t > 1200) {
        if (auto r = hook.client->caret(); r && tracing()) std::fprintf(stderr, "WR ime caret %.0f,%.0f %.0fx%.0f\n", r->x, r->y, r->width, r->height);
        compose(L"", L"\u65E5\u672C", GCS_RESULTSTR);
        SendMessageW(w, WM_IME_ENDCOMPOSITION, 0, 0);
        KillTimer(nullptr, id);
    }
}

class WinTextInput final : public TextInput {
public:
    ~WinTextInput() override { end(); }
    bool begin(TextInputClient& client, const Rect& area) override {
        if (!attach(client, area)) return false;
        hook.resting = false;
        lendContext(hook.window);
        if (int tall = client.vertical(); std::exchange(hook.tall, tall) != tall) place(hook.window);    // the input method asks for the direction before the first key
        return true;
    }
    void rest(TextInputClient& client, const Rect& area) override {               // a screen reader still reads the menu or the document
        if (!attach(client, area) || std::exchange(hook.resting, true)) return;
        cancel();
        takeContextBack(hook.window);
    }
    void end() override {
        if (!active()) return;
        accessEnd();
        client_ = nullptr;
        hook.client = nullptr;
        if (!IsWindow(hook.window)) { hook = {}; return; }
        cancel();
        takeContextBack(hook.window);
        // When someone subclassed after us, stay in the chain and pass everything through.
        if (GetWindowLongPtrW(hook.window, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(inputProc)) {
            SetWindowLongPtrW(hook.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hook.previous));
            hook = {};
        }
        if (tracing()) std::fprintf(stderr, "WR text input ends\n");
    }
    void discard() override {
        if (!active()) return;
        TextInputClient* c = std::exchange(hook.client, nullptr);                       // the messages of the cancellation are not for the editor
        if (HIMC h = ImmGetContext(hook.window)) { ImmNotifyIME(h, NI_COMPOSITIONSTR, CPS_CANCEL, 0); ImmReleaseContext(hook.window, h); }
        hook.client = c;
    }
    bool active() const override { return client_ && hook.client == client_; }
    bool ownsFocus() const override { return false; }
private:
    static void cancel() { if (HIMC c = ImmGetContext(hook.window)) { ImmNotifyIME(c, NI_COMPOSITIONSTR, CPS_CANCEL, 0); ImmReleaseContext(hook.window, c); } }
    bool attach(TextInputClient& client, const Rect& area) {
        if (hook.client == &client) { hook.area = area; accessBegin(client, hook.window, area); accessChanged(); return true; }
        if (hook.client) return false;            // another area is still typing
        HWND w = GetFocus();
        if (!w) return false;
        client_ = &client;
        if (w == hook.window && hook.previous) {  // still in the chain from an earlier session
            hook.client = &client;
            hook.area = area;
            accessBegin(client, w, area);
            return true;
        }
        hook = {&client, w, nullptr, area};
        hook.previous = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(w, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(inputProc)));
        if (!hook.previous) { hook = {}; client_ = nullptr; return false; }
        accessBegin(client, w, area);
        if (tracing()) std::fprintf(stderr, "WR text input begins %p\n", static_cast<void*>(w));
        static bool tested = false;
        if (std::getenv("WR_IME_TEST") && !std::exchange(tested, true)) SetTimer(nullptr, 0, 50, testTick);
        return true;
    }
    TextInputClient* client_ = nullptr;
};
}  // namespace

std::unique_ptr<TextInput> TextInput::create() { return std::make_unique<WinTextInput>(); }

}  // namespace wr::plugin
#endif
