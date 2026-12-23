// Pages as pixels and as PDF.
#include "Skia.h"
#include "core/Text.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/docs/SkPDFDocument.h"
#include "include/docs/SkPDFJpegHelpers.h"
#include "include/effects/SkColorMatrix.h"
#include "include/encode/SkJpegEncoder.h"
#include "include/svg/SkSVGCanvas.h"
#include <algorithm>
#include <cmath>
#include <ctime>

namespace wr {

static sk_sp<SkSurface> surface(const Layout& l, std::int32_t page, double scale, const PageLook& look) {
    if (page < 0 || page >= l.pages()) return nullptr;
    const Page& p = l.page(page);
    const double high = look.height > 0 ? look.height : p.height;
    scale = std::min(scale, std::sqrt(1.5e8 / std::max(1.0, p.width * high)));
    int w = std::max(1, int(std::ceil(p.width * scale - 0.01))), h = std::max(1, int(std::ceil(high * scale - 0.01)));
    auto s = SkSurfaces::Raster(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
    if (!s) return nullptr;
    s->getCanvas()->clear(SK_ColorTRANSPARENT);
    s->getCanvas()->scale(float(scale), float(scale));
    s->getCanvas()->translate(0, float(-look.from));
    PageLook k = look;
    k.scale = scale;
    paintPage(*s->getCanvas(), l, page, k);
    return s;
}
Result<Bytes> pageImage(const Layout& l, std::int32_t page, double scale, const PageLook& look, int* width, int* height) {
    auto s = surface(l, page, scale, look);
    SkPixmap m;
    if (!s || !s->peekPixels(&m)) return {{}, Err::memory};
    Bytes b(std::size_t(m.width()) * std::size_t(m.height()) * 4);
    for (int y = 0; y < m.height(); ++y) std::copy_n(static_cast<const std::uint8_t*>(m.addr(0, y)), std::size_t(m.width()) * 4, b.data() + std::size_t(y) * std::size_t(m.width()) * 4);
    if (width) *width = m.width();
    if (height) *height = m.height();
    return {std::move(b), Err::ok};
}
Result<Bytes> pagePng(const Layout& l, std::int32_t page, double scale, const PageLook& look) {
    auto s = surface(l, page, scale, look);
    SkPixmap m;
    if (!s || !s->peekPixels(&m)) return {{}, Err::memory};
    return encodePixels(m.addr(), m.width(), m.height(), m.rowBytes(), scale);
}
Result<Bytes> pageJpeg(const Layout& l, std::int32_t page, double scale, const PageLook& look) {
    auto s = surface(l, page, scale, look);
    SkPixmap m;
    SkDynamicMemoryWStream out;
    SkJpegEncoder::Options o;
    o.fQuality = 92;
    o.fAlphaOption = SkJpegEncoder::AlphaOption::kBlendOnBlack;
    if (!s || !s->peekPixels(&m) || !SkJpegEncoder::Encode(&out, m, o)) return {{}, Err::memory};
    Bytes b(out.bytesWritten());
    out.copyTo(b.data());
    if (b.size() > 18 && b[6] == 'J' && b[7] == 'F') { int d = std::clamp(int(std::lround(scale * 72)), 1, 65535); b[13] = 1; b[14] = b[16] = std::uint8_t(d >> 8); b[15] = b[17] = std::uint8_t(d); }        // its resolution
    return {std::move(b), Err::ok};
}
Result<Bytes> pageSvg(const Layout& l, std::int32_t page, const PageLook& look) {
    if (page < 0 || page >= l.pages()) return {{}, Err::page};
    const Page& p = l.page(page);
    SkDynamicMemoryWStream out;
    {
        auto c = SkSVGCanvas::Make(SkRect::MakeWH(float(p.width), float(p.height)), &out, SkSVGCanvas::kConvertTextToPaths_Flag);       // looks the same without the fonts
        paintPage(*c, l, page, look);
    }
    Bytes b(out.bytesWritten());
    out.copyTo(b.data());
    return {std::move(b), Err::ok};
}

// ---- PDF ------------------------------------------------------------------------------------------------------------------

namespace {
using Node = SkPDF::StructureElementNode;
struct Tree {
    std::unique_ptr<Node> root = std::make_unique<Node>();
    Tags tags;
    int next = 1;
    Node* add(Node* to, const char* type, const std::string& id = {}) {
        auto n = std::make_unique<Node>();
        n->fTypeString = type;
        n->fNodeId = next++;
        if (!id.empty()) tags.ids[id] = n->fNodeId;
        to->fChildVector.push_back(std::move(n));
        return to->fChildVector.back().get();
    }
    void blocks(Node* to, const Blocks& b, const Document& d) {
        Node* list = nullptr;
        for (const Block& k : b.items) {
            if (auto* pp = std::get_if<ParagraphPtr>(&k)) {
                const Paragraph& p = **pp;
                int level = int(p.props->get(prop::outline));
                bool item = p.props->has(prop::listId) || p.props->get(prop::bullet) != 0;
                Node* n;
                if (item) { if (!list) list = add(to, "L"); Node* li = add(list, "LI"); n = add(li, "LBody", p.id); }
                else { list = nullptr; n = add(to, level > 0 ? ("H" + std::to_string(std::min(level, 6))).c_str() : "P", p.id); }
                std::string lang = p.runs.empty() ? "" : p.runs.front().props->text(prop::languageTag);
                if (!lang.empty()) n->fLang = lang.c_str();
                for (const ObjectPtr& o : p.objects) {
                    if (o->kind == Object::Kind::picture) { Node* f = add(n, "Figure", o->id); f->fAlt = o->alt.c_str(); }
                    if (o->kind == Object::Kind::footnote && o->note) { Node* f = add(n, "Note"); blocks(f, *o->note, d); }
                }
            } else {
                list = nullptr;
                const Table& t = *std::get<TablePtr>(k);
                Node* n = add(to, "Table");
                if (!t.description.empty()) n->fAlt = t.description.c_str();
                for (std::size_t y = 0; y < t.rows.size(); ++y) {
                    Node* r = add(n, "TR");
                    for (const Cell& c : t.rows[y].cells) {
                        if (c.covered) continue;
                        bool head = std::int32_t(y) < t.headerRows;
                        Node* x = add(r, head ? "TH" : "TD");
                        if (head) x->fAttributes.appendName("Table", "Scope", "Column");
                        if (c.colSpan > 1) x->fAttributes.appendInt("Table", "ColSpan", c.colSpan);
                        if (c.rowSpan > 1) x->fAttributes.appendInt("Table", "RowSpan", c.rowSpan);
                        blocks(x, c.content, d);
                    }
                }
            }
        }
    }
};
SkPDF::DateTime timeOf(double t) {
    SkPDF::DateTime d{};
    if (t <= 0) return d;
    std::time_t s = std::time_t(t);
    std::tm m{};
#if defined(_WIN32)
    gmtime_s(&m, &s);
#else
    gmtime_r(&s, &m);
#endif
    d.fYear = std::uint16_t(m.tm_year + 1900); d.fMonth = std::uint8_t(m.tm_mon + 1); d.fDay = std::uint8_t(m.tm_mday); d.fDayOfWeek = std::uint8_t(m.tm_wday);
    d.fHour = std::uint8_t(m.tm_hour); d.fMinute = std::uint8_t(m.tm_min); d.fSecond = std::uint8_t(m.tm_sec);
    return d;
}
SkPDF::Metadata metadata(const Document& d, Tree* tree) {
    SkPDF::Metadata m = SkPDF::JPEG::MetadataWithCallbacks();
    m.fTitle = d.info.title.c_str();
    m.fAuthor = d.info.author.c_str();
    m.fSubject = d.info.subject.c_str();
    m.fCreator = "4D Write";
    m.fProducer = "4D Write (Skia/PDF)";
    m.fLang = languageTagOf(d.settings.language).c_str();
    m.fCreation = timeOf(d.info.created);
    m.fModified = timeOf(d.info.modified);
    m.fRasterDPI = 300;
    if (tree) { m.fStructureElementTreeRoot = tree->root.get(); m.fOutline = SkPDF::Metadata::Outline::StructureElementHeaders; }
    return m;
}
bool pages(SkDocument& pdf, const Layout& l, const PdfOptions& o, const Tags* tags) {
    static const Tags none;
    for (std::int32_t i = std::max(0, o.first); i <= std::min(o.last, l.pages() - 1); ++i) {
        if (o.stop && o.stop()) return false;
        const Page& p = l.page(i);
        SkCanvas* c = pdf.beginPage(float(p.width * o.scale), float((o.height > 0 ? std::min(o.height, p.height) : p.height) * o.scale));
        if (!c) return false;
        c->scale(float(o.scale), float(o.scale));
        if (o.gray) {
            SkPaint g;
            SkColorMatrix m;
            m.setSaturation(0);
            g.setColorFilter(SkColorFilters::Matrix(m));
            c->saveLayer(nullptr, &g);
        }
        PageLook k;
        k.paper = -1;
        k.scale = 0;
        k.references = l.references();
        paintPage(*c, l, i, k, tags ? tags : &none);
        if (o.gray) c->restore();
        pdf.endPage();
    }
    return true;
}
class Sink final : public SkWStream {
public:
    explicit Sink(std::function<bool(const std::uint8_t*, std::size_t)> f) : f_(std::move(f)) {}
    bool write(const void* p, std::size_t n) override { n_ += n; ok_ = ok_ && f_(static_cast<const std::uint8_t*>(p), n); return ok_; }
    std::size_t bytesWritten() const override { return n_; }
    bool good() const { return ok_; }
private:
    std::function<bool(const std::uint8_t*, std::size_t)> f_;
    std::size_t n_ = 0;
    bool ok_ = true;
};
}  // namespace

Result<Bytes> writePdf(const std::vector<LayoutPtr>& all, const PdfOptions& o) {
    if (all.empty() || !all[0]) return {{}, Err::memory};
    SkDynamicMemoryWStream out;
    Tree tree;
    const Document& d = all[0]->document();
    const bool tagged = o.tagged && all.size() == 1;
    if (tagged) {
        tree.root->fTypeString = "Document";
        tree.root->fNodeId = tree.next++;
        tree.root->fLang = languageTagOf(d.settings.language).c_str();
        for (const SectionPtr& s : d.sections) tree.blocks(d.sections.size() > 1 ? tree.add(tree.root.get(), "Sect") : tree.root.get(), s->stories[0], d);
        for (const PagePicture& p : d.pictures) if (!p.alt.empty()) tree.add(tree.root.get(), "Figure", p.id)->fAlt = p.alt.c_str();
    }
    auto pdf = SkPDF::MakeDocument(&out, metadata(d, tagged ? &tree : nullptr));
    if (!pdf) return {{}, Err::memory};
    for (const LayoutPtr& l : all) if (!pages(*pdf, *l, o, tagged ? &tree.tags : nullptr)) { pdf->abort(); return {{}, Err::cancelled}; }
    pdf->close();
    auto data = out.detachAsData();
    return {Bytes(data->bytes(), data->bytes() + data->size()), Err::ok};
}

struct PdfStream::Impl { Sink sink; sk_sp<SkDocument> pdf; };
PdfStream::PdfStream(const Document& d, std::function<bool(const std::uint8_t*, std::size_t)> sink) : i_(new Impl{Sink(std::move(sink)), nullptr}) { i_->pdf = SkPDF::MakeDocument(&i_->sink, metadata(d, nullptr)); }
PdfStream::~PdfStream() { if (i_->pdf) i_->pdf->abort(); }
bool PdfStream::add(const Layout& l, const PdfOptions& o) { return i_->pdf && pages(*i_->pdf, l, o, nullptr) && i_->sink.good(); }
bool PdfStream::finish() { if (!i_->pdf) return false; i_->pdf->close(); i_->pdf = nullptr; return i_->sink.good(); }

}  // namespace wr
