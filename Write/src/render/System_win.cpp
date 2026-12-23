// What Windows decodes for us: pages of PDF (Windows.Data.Pdf), BMP and TIFF (WIC).
#if defined(_WIN32)
#include "Render.h"
#include <windows.h>
#include <shcore.h>
#include <wincodec.h>
#include <windows.data.pdf.h>
#include <windows.data.pdf.interop.h>
#include <windows.storage.streams.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <algorithm>
#include <cmath>
#include <thread>

namespace wr {
using Microsoft::WRL::ComPtr;
namespace {
struct Com { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Com() { if (SUCCEEDED(hr)) CoUninitialize(); } };
ComPtr<IStream> streamOf(const Bytes& b) {
    ComPtr<IStream> s;
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, b.size());
    if (!m) return s;
    if (void* p = GlobalLock(m)) { std::copy(b.begin(), b.end(), static_cast<std::uint8_t*>(p)); GlobalUnlock(m); }
    if (FAILED(CreateStreamOnHGlobal(m, TRUE, &s))) GlobalFree(m);
    return s;
}
Pixels decode(IStream* s) {
    Pixels p;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICBitmapDecoder> d;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> c;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateDecoderFromStream(s, nullptr, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &frame)) || FAILED(f->CreateFormatConverter(&c)) ||
        FAILED(c->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return p;
    UINT w = 0, h = 0;
    c->GetSize(&w, &h);
    if (!w || !h || w > 32767 || h > 32767 || std::size_t(w) * h > 200000000) return p;
    p.bgra.resize(std::size_t(w) * h * 4);
    if (FAILED(c->CopyPixels(nullptr, w * 4, UINT(p.bgra.size()), p.bgra.data()))) return {};
    p.width = int(w); p.height = int(h);
    return p;
}
template <class Op, class R> bool wait(ComPtr<Op> op, ComPtr<R>* out) {
    ComPtr<ABI::Windows::Foundation::IAsyncInfo> info;
    if (FAILED(op.As(&info))) return false;
    for (int i = 0; i < 6000; ++i) {
        ABI::Windows::Foundation::AsyncStatus st{};
        if (FAILED(info->get_Status(&st))) return false;
        if (st == ABI::Windows::Foundation::AsyncStatus::Completed) return SUCCEEDED(op->GetResults(out->GetAddressOf()));
        if (st != ABI::Windows::Foundation::AsyncStatus::Started) return false;
        Sleep(5);
    }
    return false;
}
bool waitAction(ABI::Windows::Foundation::IAsyncAction* act) {
    ComPtr<ABI::Windows::Foundation::IAsyncInfo> info;
    if (FAILED(act->QueryInterface(IID_PPV_ARGS(&info)))) return false;
    for (int i = 0; i < 6000; ++i, Sleep(5)) {
        ABI::Windows::Foundation::AsyncStatus st{};
        if (FAILED(info->get_Status(&st))) return false;
        if (st != ABI::Windows::Foundation::AsyncStatus::Started) return st == ABI::Windows::Foundation::AsyncStatus::Completed;
    }
    return false;
}
Pixels pdfInThread(const Bytes& b, int page, double scale) {
    namespace Pdf = ABI::Windows::Data::Pdf;
    namespace Streams = ABI::Windows::Storage::Streams;
    using namespace Microsoft::WRL::Wrappers;
    Com com;
    Pixels none;
    ComPtr<Pdf::IPdfDocumentStatics> statics;
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Pdf_PdfDocument).Get(), IID_PPV_ARGS(&statics)))) return none;
    auto s = streamOf(b);
    ComPtr<Streams::IRandomAccessStream> in, out;
    if (!s || FAILED(CreateRandomAccessStreamOverStream(s.Get(), BSOS_DEFAULT, IID_PPV_ARGS(&in)))) return none;
    ComPtr<__FIAsyncOperation_1_Windows__CData__CPdf__CPdfDocument> load;
    ComPtr<Pdf::IPdfDocument> doc;
    if (FAILED(statics->LoadFromStreamAsync(in.Get(), &load)) || !wait(load, &doc)) return none;
    ComPtr<Pdf::IPdfPage> g;
    if (FAILED(doc->GetPage(UINT32(std::max(1, page) - 1), &g))) return none;
    ABI::Windows::Foundation::Size z{};
    g->get_Size(&z);
    double w = z.Width * 0.75, h = z.Height * 0.75;                                  // DIPs
    if (!(w > 0) || !(h > 0)) return none;
    scale = std::min(scale, std::sqrt(6e7 / (w * h)));
    ComPtr<IInspectable> made;
    if (FAILED(RoActivateInstance(HStringReference(RuntimeClass_Windows_Data_Pdf_PdfPageRenderOptions).Get(), &made))) return none;
    ComPtr<Pdf::IPdfPageRenderOptions> o;
    made.As(&o);
    o->put_DestinationWidth(UINT32(std::lround(w * scale)));
    o->put_DestinationHeight(UINT32(std::lround(h * scale)));
    ComPtr<IStream> mem;
    CreateStreamOnHGlobal(nullptr, TRUE, &mem);
    if (FAILED(CreateRandomAccessStreamOverStream(mem.Get(), BSOS_DEFAULT, IID_PPV_ARGS(&out)))) return none;
    ComPtr<ABI::Windows::Foundation::IAsyncAction> act;
    if (FAILED(g->RenderWithOptionsToStreamAsync(out.Get(), o.Get(), &act)) || !waitAction(act.Get())) return none;
    mem->Seek({}, STREAM_SEEK_SET, nullptr);
    return decode(mem.Get());
}
}  // namespace
Pixels pdfPixels(const Bytes& b, int page, double scale) {       // on a thread of its own: 4D's may be a single-threaded apartment
    Pixels p;
    std::thread([&] { p = pdfInThread(b, page, scale); }).join();
    return p;
}
Pixels systemPixels(const Bytes& b) {
    Pixels p;
    std::thread([&] { Com com; if (auto s = streamOf(b)) p = decode(s.Get()); }).join();
    return p;
}
}  // namespace wr
#endif
