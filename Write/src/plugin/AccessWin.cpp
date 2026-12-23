// Windows: what a screen reader sees. The window is the fragment root, so that 4D's own provider for it stays; the
// area is its child, with the editor's controls and its document below.
//
// Providers are made each time they are asked for. They hold the number of a session (one area while it has the
// keyboard) and a path, never a pointer into the editor: the area may be closed between two calls.
#include "AccessWin.h"
#if defined(_WIN32)
#include "core/Edit.h"
#include "core/Text.h"
#include <objbase.h>
#include <uiautomation.h>
#include <wrl.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace wr::plugin {

namespace {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using ui::Accessible;
using R = Accessible::Role;
using Path = std::vector<int>;                    // from the window: 1 for the area, then a key for each child
constexpr int kArea = 1;

struct Session {
    TextInputClient* client = nullptr;
    HWND window = nullptr;
    Rect area;                                    // in the window, in points
    DWORD thread = 0;
    int number = 0;
} now;
struct Told { Path focus; Range selection; std::size_t length = 0, hash = 0, groups = 0; ULONGLONG at = 0; bool any = false; } told;
struct Kept { Accessible tree; int session = 0; ULONGLONG at = 0; } kept;                // a reader asks many questions in a row
bool answered = false;                            // a provider went out in this session

// Every method goes through here: the thread of the window, a living area, and no exception into UI Automation.
template <class F> HRESULT safely(int session, F f) {
    if (!now.client || session != now.number || GetCurrentThreadId() != now.thread || !IsWindow(now.window)) return UIA_E_ELEMENTNOTAVAILABLE;
    try { return f(); } catch (...) { return E_FAIL; }
}
const Accessible& tree() {
    ULONGLONG t = GetTickCount64();
    if (kept.session != now.number || t - kept.at > 40) { kept.tree = now.client->accessible(); kept.session = now.number; kept.at = GetTickCount64(); }
    return kept.tree;
}
void forget() { kept.session = 0; }
void redraw() {
    double k = GetDpiForWindow(now.window) / 96.0;
    RECT r{LONG(now.area.x * k), LONG(now.area.y * k), LONG(now.area.right() * k), LONG(now.area.bottom() * k)};
    InvalidateRect(now.window, &r, FALSE);
    forget();
}
UiaRect onScreen(const Rect& r) {
    double k = GetDpiForWindow(now.window) / 96.0;
    POINT o{};
    ClientToScreen(now.window, &o);
    return {o.x + (now.area.x + r.x) * k, o.y + (now.area.y + r.y) * k, r.width * k, r.height * k};
}
Point inArea(double x, double y) {
    double k = GetDpiForWindow(now.window) / 96.0;
    POINT o{};
    ClientToScreen(now.window, &o);
    return {(x - o.x) / k - now.area.x, (y - o.y) / k - now.area.y};
}

// The key of a child is its id, which stays when others come and go; without one, its place among those of its role.
Path keysOf(const Accessible& a) {
    Path out;
    std::map<R, int> places;
    std::set<int> used;
    for (const Accessible& c : a.children) {
        int place = ++places[c.role];
        out.push_back(c.id > 0 && used.insert(c.id).second ? c.id : -(int(c.role) * 100000 + place));
    }
    return out;
}
const Accessible* find(const Accessible& root, const Path& path) {
    if (path.empty() || path[0] != kArea) return nullptr;
    const Accessible* a = &root;
    for (std::size_t i = 1; i < path.size(); ++i) {
        Path keys = keysOf(*a);
        auto k = std::find(keys.begin(), keys.end(), path[i]);
        if (k == keys.end()) return nullptr;
        a = &a->children[std::size_t(k - keys.begin())];
    }
    return a;
}
// The deepest one that has the focus: a control of a panel, an item of a menu, the document.
bool focusIn(const Accessible& a, Path& path) {
    Path keys = keysOf(a);
    for (std::size_t i = a.children.size(); i-- > 0;) {                           // menus and panels are last, above the document
        path.push_back(keys[i]);
        if (focusIn(a.children[i], path)) return true;
        path.pop_back();
    }
    return a.focused;
}
Path focusPath(const Accessible& root) {
    Path p{kArea};
    return focusIn(root, p) ? p : Path{kArea};
}
const Accessible* document(const Accessible& root, Path* path = nullptr) {
    Path keys = keysOf(root);
    for (std::size_t i = 0; i < root.children.size(); ++i) if (root.children[i].role == R::text) { if (path) *path = {kArea, keys[i]}; return &root.children[i]; }
    return nullptr;
}

BSTR bstr(const std::u16string& s) { return SysAllocStringLen(reinterpret_cast<const OLECHAR*>(s.data()), UINT(s.size())); }
void put(VARIANT* v, const std::string& s) { v->vt = VT_BSTR; v->bstrVal = bstr(toUtf16(s)); }
void put(VARIANT* v, long n) { v->vt = VT_I4; v->lVal = n; }
void put(VARIANT* v, bool b) { v->vt = VT_BOOL; v->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE; }
template <class T> SAFEARRAY* arrayOf(VARTYPE type, const std::vector<T>& values) {
    SAFEARRAY* a = SafeArrayCreateVector(type, 0, ULONG(values.size()));
    for (LONG i = 0; a && i < LONG(values.size()); ++i) {
        if constexpr (std::is_pointer_v<T>) SafeArrayPutElement(a, &i, values[std::size_t(i)]);
        else { T v = values[std::size_t(i)]; SafeArrayPutElement(a, &i, &v); }
    }
    return a;
}

// Loaded at run time, like winspool.drv: the release checks know only the usual system libraries.
struct Uia {
    HMODULE m = LoadLibraryExW(L"UIAutomationCore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    template <class F> F* get(const char* name) const { return m ? reinterpret_cast<F*>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr; }
#define WR_UIA(name) decltype(&::name) name = get<decltype(::name)>(#name)
    WR_UIA(UiaReturnRawElementProvider);
    WR_UIA(UiaHostProviderFromHwnd);
    WR_UIA(UiaGetReservedNotSupportedValue);
    WR_UIA(UiaClientsAreListening);
    WR_UIA(UiaRaiseAutomationEvent);
    WR_UIA(UiaRaiseStructureChangedEvent);
    WR_UIA(UiaDisconnectProvider);
#undef WR_UIA
    bool ok() const { return UiaReturnRawElementProvider && UiaHostProviderFromHwnd && UiaGetReservedNotSupportedValue && UiaClientsAreListening && UiaRaiseAutomationEvent && UiaRaiseStructureChangedEvent && UiaDisconnectProvider; }
};
const Uia& uia() { static const Uia u; return u; }

// ---- text --------------------------------------------------------------------------------------------------------------------

// Units of the document. A unit starts at a stop; positions are UTF-16, a paragraph ends after its return.
struct Text {
    std::u16string s = now.client->document().first;
    std::int32_t size() const { return std::int32_t(s.size()); }
    std::int32_t paragraph(std::int32_t at) const { while (at > 0 && s[std::size_t(at - 1)] != u'\r') --at; return at; }
    std::int32_t paragraphEnd(std::int32_t at) const { while (at < size()) if (s[std::size_t(at++)] == u'\r') break; return at; }
    static bool sameLine(const Rect& a, const Rect& b) {
        bool vertical = a.width > a.height;       // the caret lies down in vertical text
        double from = vertical ? std::max(a.x, b.x) : std::max(a.y, b.y), to = vertical ? std::min(a.right(), b.right()) : std::min(a.bottom(), b.bottom());
        return to - from > 0.3 * (vertical ? std::min(a.width, b.width) : std::min(a.height, b.height));
    }
    // Where the units of one paragraph start, with its end.
    std::vector<std::int32_t> stops(TextUnit unit, std::int32_t from, std::int32_t to) const {
        std::u16string p = s.substr(std::size_t(from), std::size_t(to - from));
        std::vector<std::int32_t> out;
        if (unit == TextUnit_Character) out = textBreaks().graphemes(p);
        else if (unit == TextUnit_Word || unit == TextUnit_Format) {
            for (std::int32_t w : textBreaks().words(p, "")) if (out.empty() || std::size_t(w) >= p.size() || (p[std::size_t(w)] != u' ' && p[std::size_t(w)] != u'\r')) out.push_back(w);          // with the spaces after it
        } else if (unit == TextUnit_Line) {
            std::optional<Rect> last;
            for (std::int32_t g : textBreaks().graphemes(p)) {
                if (g == to - from) break;
                auto r = now.client->rectOf(from + g);
                if (out.empty() || (r && last && !sameLine(*last, *r))) out.push_back(g);
                if (r) last = r;
            }
        } else out = {0};
        if (out.empty()) out.push_back(0);
        if (out.back() != to - from) out.push_back(to - from);
        for (std::int32_t& x : out) x += from;
        return out;
    }
    static bool whole(TextUnit unit) { return unit == TextUnit_Page || unit == TextUnit_Document; }
    std::int32_t start(TextUnit unit, std::int32_t at) const {                    // of the unit that holds a position
        if (whole(unit) || !size()) return 0;
        at = std::clamp(at, 0, size());
        std::int32_t from = paragraph(at), to = paragraphEnd(at);
        if (from == to || unit == TextUnit_Paragraph) return from;
        auto v = stops(unit, from, to);
        auto k = std::upper_bound(v.begin(), v.end(), at);
        std::int32_t found = k == v.begin() ? from : *(k - 1);
        return found == to && unit != TextUnit_Character && v.size() > 1 ? v[v.size() - 2] : found;              // after the last character
    }
    std::int32_t next(TextUnit unit, std::int32_t at) const {                     // the first stop after a position
        if (whole(unit) || at >= size()) return size();
        std::int32_t from = paragraph(at), to = paragraphEnd(at);
        if (unit == TextUnit_Paragraph) return to;
        auto v = stops(unit, from, to);
        auto k = std::upper_bound(v.begin(), v.end(), at);
        return k == v.end() ? to : *k;
    }
    std::int32_t before(TextUnit unit, std::int32_t at) const {                   // the last stop before a position
        if (whole(unit) || at <= 0) return 0;
        std::int32_t from = paragraph(at - 1), to = paragraphEnd(at - 1);
        if (unit == TextUnit_Paragraph) return from;
        auto v = stops(unit, from, to);
        auto k = std::lower_bound(v.begin(), v.end(), at);
        return k == v.begin() ? from : *(k - 1);
    }
    std::int32_t step(TextUnit unit, std::int32_t at, int count, int& moved) const {
        for (moved = 0; moved != count;) {
            std::int32_t to = count > 0 ? next(unit, at) : before(unit, at);
            if (to == at) break;
            at = to;
            moved += count > 0 ? 1 : -1;
        }
        return at;
    }
};

struct __declspec(uuid("6F0B7C1E-52B8-4E0D-9E0C-3C5B1B6A7D21")) IOwnRange : IUnknown { virtual HRESULT STDMETHODCALLTYPE get(int* session, Range*) = 0; };
IRawElementProviderSimple* elementAt(const Path&);

class TextRange final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, ITextRangeProvider, IOwnRange> {
public:
    explicit TextRange(Range r) : session_(now.number), r_(r) {}
    IFACEMETHODIMP get(int* session, Range* r) override { *session = session_; *r = r_; return S_OK; }

    IFACEMETHODIMP Clone(ITextRangeProvider** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT { *out = Make<TextRange>(r_).Detach(); return *out ? S_OK : E_OUTOFMEMORY; });
    }
    IFACEMETHODIMP Compare(ITextRangeProvider* other, BOOL* same) override {
        if (!same) return E_INVALIDARG;
        *same = FALSE;
        return safely(session_, [&]() -> HRESULT { Range o; if (!same_(other, o)) return E_INVALIDARG; *same = o == r_; return S_OK; });
    }
    IFACEMETHODIMP CompareEndpoints(TextPatternRangeEndpoint mine, ITextRangeProvider* other, TextPatternRangeEndpoint its, int* out) override {
        if (!out) return E_INVALIDARG;
        *out = 0;
        return safely(session_, [&]() -> HRESULT { Range o; if (!same_(other, o)) return E_INVALIDARG; *out = end(r_, mine) - end(o, its); return S_OK; });
    }
    IFACEMETHODIMP ExpandToEnclosingUnit(TextUnit unit) override {
        return safely(session_, [&]() -> HRESULT { Text t; within(t); r_.first = t.start(unit, r_.first); r_.last = t.next(unit, r_.first); return S_OK; });
    }
    // Text goes out without its formatting: no attribute is known.
    IFACEMETHODIMP FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL, ITextRangeProvider** out) override { if (!out) return E_INVALIDARG; *out = nullptr; return S_OK; }
    IFACEMETHODIMP GetAttributeValue(TEXTATTRIBUTEID, VARIANT* out) override {
        if (!out) return E_INVALIDARG;
        VariantInit(out);
        out->vt = VT_UNKNOWN;
        return uia().UiaGetReservedNotSupportedValue(&out->punkVal);
    }
    IFACEMETHODIMP FindText(BSTR text, BOOL backward, BOOL ignoreCase, ITextRangeProvider** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT {
            Text t;
            within(t);
            int n = 0, want = int(SysStringLen(text));
            if (!want || r_.empty()) return S_OK;
            int at = FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, DWORD(backward ? FIND_FROMEND : FIND_FROMSTART) | DWORD(ignoreCase ? LINGUISTIC_IGNORECASE : 0), reinterpret_cast<LPCWSTR>(t.s.data()) + r_.first, r_.length(), text, want, &n, nullptr, nullptr, 0);
            if (at >= 0) *out = Make<TextRange>(Range{r_.first + at, r_.first + at + n}).Detach();
            return S_OK;
        });
    }
    IFACEMETHODIMP GetBoundingRectangles(SAFEARRAY** out) override {              // one for each line that can be seen
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT {
            Text t;
            within(t);
            std::vector<double> v;
            const Accessible* d = document(tree());
            Rect canvas = d ? d->rect : Rect{};
            std::optional<Rect> line, last;
            auto flush = [&] {
                if (!line) return;
                bool vertical = last->width > last->height;                       // the caret after the last character is on the next line
                (vertical ? line->height : line->width) += (vertical ? last->width : last->height) / 2;
                double x = std::max(line->x, canvas.x), y = std::max(line->y, canvas.y), right = std::min(line->right(), canvas.right()), bottom = std::min(line->bottom(), canvas.bottom());
                if (right > x && bottom > y) { UiaRect r = onScreen({x, y, right - x, bottom - y}); v.insert(v.end(), {r.left, r.top, r.width, r.height}); }
                line.reset();
            };
            Range seen = visible(t, canvas);
            std::int32_t from = std::max(r_.first, seen.first), to = std::min(r_.last, seen.last);
            for (std::int32_t at = from; at < to;) {
                std::int32_t pe = t.paragraphEnd(at), ps = t.paragraph(at);
                for (std::int32_t g : t.stops(TextUnit_Character, ps, pe)) {
                    if (g < from || g >= to || g >= pe) continue;
                    auto r = now.client->rectOf(g);
                    if (!r) continue;
                    if (line && !Text::sameLine(*last, *r)) flush();
                    if (!line) line = r;
                    else { double x = std::min(line->x, r->x), y = std::min(line->y, r->y); line = Rect{x, y, std::max(line->right(), r->right()) - x, std::max(line->bottom(), r->bottom()) - y}; }
                    last = r;
                }
                at = pe;
            }
            flush();
            *out = arrayOf(VT_R8, v);
            return *out ? S_OK : E_OUTOFMEMORY;
        });
    }
    IFACEMETHODIMP GetEnclosingElement(IRawElementProviderSimple** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT { Path p; if (!document(tree(), &p)) return UIA_E_ELEMENTNOTAVAILABLE; *out = elementAt(p); return S_OK; });
    }
    IFACEMETHODIMP GetText(int most, BSTR* out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT {
            Text t;
            within(t);
            std::int32_t n = most < 0 ? r_.length() : std::min<std::int32_t>(most, r_.length());
            *out = bstr(t.s.substr(std::size_t(r_.first), std::size_t(n)));
            return *out ? S_OK : E_OUTOFMEMORY;
        });
    }
    IFACEMETHODIMP Move(TextUnit unit, int count, int* moved) override {
        if (!moved) return E_INVALIDARG;
        *moved = 0;
        return safely(session_, [&]() -> HRESULT {
            Text t;
            within(t);
            bool caret = r_.empty();
            if (!count) return S_OK;
            std::int32_t at = t.start(unit, r_.first);
            int n = 0;
            std::int32_t to = t.step(unit, at, count, n);
            if (!caret && n > 0 && to >= t.size()) { int back = 0; to = t.step(unit, to, -1, back); if (to <= at) { to = at; n = 0; } else --n; }            // the end is not a unit
            r_ = {to, caret ? to : t.next(unit, to)};
            *moved = n;
            return S_OK;
        });
    }
    IFACEMETHODIMP MoveEndpointByUnit(TextPatternRangeEndpoint which, TextUnit unit, int count, int* moved) override {
        if (!moved) return E_INVALIDARG;
        *moved = 0;
        return safely(session_, [&]() -> HRESULT { Text t; within(t); set(which, t.step(unit, end(r_, which), count, *moved)); return S_OK; });
    }
    IFACEMETHODIMP MoveEndpointByRange(TextPatternRangeEndpoint which, ITextRangeProvider* other, TextPatternRangeEndpoint its) override {
        return safely(session_, [&]() -> HRESULT { Range o; if (!same_(other, o)) return E_INVALIDARG; set(which, end(o, its)); return S_OK; });
    }
    IFACEMETHODIMP Select() override { return safely(session_, [&]() -> HRESULT { Text t; within(t); now.client->select(r_); redraw(); return S_OK; }); }
    IFACEMETHODIMP AddToSelection() override { return UIA_E_INVALIDOPERATION; }                                          // one selection only
    IFACEMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP ScrollIntoView(BOOL) override {                                // the editor scrolls to its selection only
        return safely(session_, [&]() -> HRESULT { if (now.client->document().second != r_) return UIA_E_INVALIDOPERATION; now.client->select(r_); redraw(); return S_OK; });
    }
    IFACEMETHODIMP GetChildren(SAFEARRAY** out) override { if (!out) return E_INVALIDARG; *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 0); return *out ? S_OK : E_OUTOFMEMORY; }

    // From the first to the last position on the canvas.
    static Range visible(const Text& t, const Rect& canvas) {
        auto a = now.client->positionAt({canvas.x + 1, canvas.y + 1}), b = now.client->positionAt({canvas.right() - 1, canvas.bottom() - 1});
        if (!a || !b) return {0, t.size()};
        std::int32_t from = std::min(*a, *b), to = std::max(*a, *b);
        return {t.paragraph(std::clamp(from, 0, t.size())), t.paragraphEnd(std::clamp(to, 0, t.size()))};
    }
private:
    static std::int32_t end(const Range& r, TextPatternRangeEndpoint e) { return e == TextPatternRangeEndpoint_Start ? r.first : r.last; }
    void set(TextPatternRangeEndpoint e, std::int32_t at) {                       // the other end follows when they cross
        if (e == TextPatternRangeEndpoint_Start) { r_.first = at; r_.last = std::max(r_.last, at); }
        else { r_.last = at; r_.first = std::min(r_.first, at); }
    }
    void within(const Text& t) { r_.first = std::clamp(r_.first, 0, t.size()); r_.last = std::clamp(r_.last, r_.first, t.size()); }          // the text may be shorter now
    bool same_(ITextRangeProvider* other, Range& r) {
        ComPtr<IOwnRange> o;
        int session = 0;
        return other && SUCCEEDED(other->QueryInterface(IID_PPV_ARGS(&o))) && SUCCEEDED(o->get(&session, &r)) && session == session_;
    }
    int session_;
    Range r_;
};

// ---- elements -----------------------------------------------------------------------------------------------------------------

class Element final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, Microsoft::WRL::Implements<RuntimeClassFlags<ClassicCom>, IRawElementProviderFragmentRoot>,
                                          IRawElementProviderSimple, IRawElementProviderFragment, IInvokeProvider, IToggleProvider, IValueProvider, ITextProvider> {
public:
    explicit Element(Path p) : session_(now.number), path_(std::move(p)) {}

    // IRawElementProviderSimple
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* o) override { if (!o) return E_INVALIDARG; *o = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading); return S_OK; }
    IFACEMETHODIMP GetPatternProvider(PATTERNID id, IUnknown** out) override {
        return node(out, [&](const Accessible& a) {
            bool text = a.role == R::text, toggle = a.role == R::toggle || a.role == R::check;
            bool value = a.role == R::field || a.role == R::choice || a.role == R::list || a.role == R::slider;
            bool press = a.id > 0 && !toggle && (a.role == R::button || a.role == R::menu || a.role == R::choice);
            if ((id == UIA_TextPatternId && text) || (id == UIA_TogglePatternId && toggle) || (id == UIA_ValuePatternId && value) || (id == UIA_InvokePatternId && press)) {
                if (id == UIA_TextPatternId) *out = static_cast<ITextProvider*>(this);
                else if (id == UIA_TogglePatternId) *out = static_cast<IToggleProvider*>(this);
                else if (id == UIA_ValuePatternId) *out = static_cast<IValueProvider*>(this);
                else *out = static_cast<IInvokeProvider*>(this);
                AddRef();
            }
            return S_OK;
        });
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID id, VARIANT* out) override {
        if (!out) return E_INVALIDARG;
        VariantInit(out);
        if (path_.empty()) return S_OK;           // the window answers for itself
        return safely(session_, [&]() -> HRESULT {
            const Accessible* a = find(tree(), path_);
            if (!a) return UIA_E_ELEMENTNOTAVAILABLE;
            switch (id) {
                case UIA_ControlTypePropertyId: put(out, long(typeOf(*a))); break;
                case UIA_NamePropertyId: put(out, a->name); break;
                case UIA_AutomationIdPropertyId: put(out, a->id > 0 ? "wr" + std::to_string(a->id) : a->role == R::text ? "document" : path_.size() == 1 ? "area" : ""); break;
                case UIA_ClassNamePropertyId: put(out, std::string("4D Write")); break;
                case UIA_ProviderDescriptionPropertyId: put(out, std::string("4D Write plug-in")); break;
                case UIA_IsEnabledPropertyId: put(out, a->enabled); break;
                case UIA_HasKeyboardFocusPropertyId: put(out, path_ == focusPath(tree())); break;
                case UIA_IsKeyboardFocusablePropertyId: put(out, a->focused || a->role == R::text || a->role == R::field); break;
                case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: put(out, true); break;
                case UIA_AcceleratorKeyPropertyId: if (a->role == R::menuItem && !a->value.empty()) put(out, a->value); break;
                default: break;
            }
            return S_OK;
        });
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (!path_.empty()) return S_OK;
        return safely(session_, [&]() -> HRESULT { return uia().UiaHostProviderFromHwnd(now.window, out); });
    }

    // IRawElementProviderFragment
    IFACEMETHODIMP Navigate(NavigateDirection to, IRawElementProviderFragment** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT {
            Path p = path_;
            if (p.empty()) { if (to == NavigateDirection_FirstChild || to == NavigateDirection_LastChild) *out = Make<Element>(Path{kArea}).Detach(); return S_OK; }
            const Accessible* a = find(tree(), p);
            if (!a) return UIA_E_ELEMENTNOTAVAILABLE;
            if (to == NavigateDirection_FirstChild || to == NavigateDirection_LastChild) {
                Path keys = keysOf(*a);
                if (keys.empty()) return S_OK;
                p.push_back(to == NavigateDirection_FirstChild ? keys.front() : keys.back());
            } else {
                int own = p.back();
                p.pop_back();
                if (to != NavigateDirection_Parent) {
                    if (p.empty()) return S_OK;
                    Path keys = keysOf(*find(tree(), p));
                    auto k = std::find(keys.begin(), keys.end(), own);
                    if (k == keys.end() || (to == NavigateDirection_NextSibling ? k + 1 == keys.end() : k == keys.begin())) return S_OK;
                    p.push_back(to == NavigateDirection_NextSibling ? *(k + 1) : *(k - 1));
                }
            }
            *out = Make<Element>(p).Detach();
            return S_OK;
        });
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (path_.empty()) return S_OK;
        std::vector<int> id{UiaAppendRuntimeId, session_};
        id.insert(id.end(), path_.begin(), path_.end());
        *out = arrayOf(VT_I4, id);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* out) override {
        if (!out) return E_INVALIDARG;
        *out = {};
        if (path_.empty()) return S_OK;
        return safely(session_, [&]() -> HRESULT { const Accessible* a = find(tree(), path_); if (!a) return UIA_E_ELEMENTNOTAVAILABLE; *out = onScreen(a->rect); return S_OK; });
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** out) override { if (!out) return E_INVALIDARG; *out = nullptr; return S_OK; }
    IFACEMETHODIMP SetFocus() override {                                          // the area has the keyboard already
        return safely(session_, [&]() -> HRESULT {
            if (path_.empty()) return S_OK;
            const Accessible* a = find(tree(), path_);
            if (!a) return UIA_E_ELEMENTNOTAVAILABLE;
            if (a->role == R::field && a->id > 0 && a->enabled && !a->focused) { now.client->press(a->id); redraw(); }
            return S_OK;
        });
    }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT { *out = Make<Element>(Path{}).Detach(); return *out ? S_OK : E_OUTOFMEMORY; });
    }

    // IRawElementProviderFragmentRoot
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT {
            Point p = inArea(x, y);
            const Accessible* a = &tree();
            if (!a->rect.contains(p)) return S_OK;                                // 4D's part of the window
            Path path{kArea};
            for (bool deeper = true; deeper;) {
                deeper = false;
                Path keys = keysOf(*a);
                for (std::size_t i = a->children.size(); i-- > 0;) if (a->children[i].rect.contains(p)) { path.push_back(keys[i]); a = &a->children[i]; deeper = true; break; }
            }
            *out = Make<Element>(path).Detach();
            return S_OK;
        });
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        return safely(session_, [&]() -> HRESULT { *out = Make<Element>(focusPath(tree())).Detach(); return S_OK; });
    }

    // Controls. The next idle event runs what a click asked for.
    IFACEMETHODIMP Invoke() override { return click(); }
    IFACEMETHODIMP Toggle() override { return click(); }
    IFACEMETHODIMP get_ToggleState(ToggleState* out) override {
        return node(out, [&](const Accessible& a) { *out = a.role == R::check && a.value == "2" ? ToggleState_Indeterminate : a.on ? ToggleState_On : ToggleState_Off; return S_OK; }, ToggleState_Off);
    }
    IFACEMETHODIMP SetValue(LPCWSTR) override { return UIA_E_INVALIDOPERATION; }                                          // typed, not set
    IFACEMETHODIMP get_Value(BSTR* out) override { return node(out, [&](const Accessible& a) { *out = bstr(toUtf16(a.value)); return *out ? S_OK : E_OUTOFMEMORY; }); }
    IFACEMETHODIMP get_IsReadOnly(BOOL* out) override { if (!out) return E_INVALIDARG; *out = TRUE; return S_OK; }

    // ITextProvider
    IFACEMETHODIMP GetSelection(SAFEARRAY** out) override { return range(out, [] { return now.client->document().second; }); }
    IFACEMETHODIMP GetVisibleRanges(SAFEARRAY** out) override {
        return range(out, [] { Text t; const Accessible* d = document(tree()); return d ? TextRange::visible(t, d->rect) : Range{0, t.size()}; });
    }
    IFACEMETHODIMP RangeFromChild(IRawElementProviderSimple*, ITextRangeProvider** out) override { if (!out) return E_INVALIDARG; *out = nullptr; return E_INVALIDARG; }
    IFACEMETHODIMP RangeFromPoint(UiaPoint p, ITextRangeProvider** out) override {
        return node(out, [&](const Accessible&) { std::int32_t at = now.client->positionAt(inArea(p.x, p.y)).value_or(0); *out = Make<TextRange>(Range{at, at}).Detach(); return S_OK; });
    }
    IFACEMETHODIMP get_DocumentRange(ITextRangeProvider** out) override { return node(out, [&](const Accessible&) { *out = Make<TextRange>(Range{0, Text().size()}).Detach(); return S_OK; }); }
    IFACEMETHODIMP get_SupportedTextSelection(SupportedTextSelection* out) override { if (!out) return E_INVALIDARG; *out = SupportedTextSelection_Single; return S_OK; }

private:
    template <class T, class F> HRESULT node(T* out, F f, T none = T{}) {
        if (!out) return E_INVALIDARG;
        *out = none;
        return safely(session_, [&]() -> HRESULT {
            if (path_.empty()) return S_OK;
            const Accessible* a = find(tree(), path_);
            return a ? f(*a) : UIA_E_ELEMENTNOTAVAILABLE;
        });
    }
    template <class F> HRESULT range(SAFEARRAY** out, F f) {
        return node(out, [&](const Accessible&) -> HRESULT {
            ComPtr<ITextRangeProvider> r = Make<TextRange>(f());
            *out = arrayOf(VT_UNKNOWN, std::vector<IUnknown*>{r.Get()});
            return *out ? S_OK : E_OUTOFMEMORY;
        });
    }
    HRESULT click() {
        return safely(session_, [&]() -> HRESULT {
            const Accessible* a = find(tree(), path_);
            if (!a) return UIA_E_ELEMENTNOTAVAILABLE;
            if (!a->enabled) return UIA_E_ELEMENTNOTENABLED;
            if (a->id <= 0) return UIA_E_INVALIDOPERATION;
            now.client->press(a->id);
            redraw();
            return S_OK;
        });
    }
    static CONTROLTYPEID typeOf(const Accessible& a) {
        switch (a.role) {
            case R::toolbar: return UIA_ToolBarControlTypeId;
            case R::button: case R::toggle: return UIA_ButtonControlTypeId;       // a toggle is a button with the toggle pattern
            case R::menu: return a.id > 0 ? UIA_MenuItemControlTypeId : UIA_MenuControlTypeId;
            case R::menuItem: return UIA_MenuItemControlTypeId;
            case R::field: return UIA_EditControlTypeId;
            case R::choice: return UIA_ComboBoxControlTypeId;
            case R::check: return UIA_CheckBoxControlTypeId;
            case R::list: return UIA_ListControlTypeId;
            case R::item: case R::label: return UIA_TextControlTypeId;
            case R::slider: return UIA_SliderControlTypeId;
            case R::text: return UIA_DocumentControlTypeId;
            case R::group: break;
        }
        return UIA_GroupControlTypeId;
    }
    int session_;
    Path path_;
};
IRawElementProviderSimple* elementAt(const Path& p) { return Make<Element>(p).Detach(); }
ComPtr<IRawElementProviderSimple> ownRoot() { ComPtr<IRawElementProviderSimple> x; x.Attach(elementAt({})); return x; }
}  // namespace

// ---- the window procedure and its events -----------------------------------------------------------------------------------------

void accessBegin(TextInputClient& client, HWND window, const Rect& area) {
    if (now.client == &client && now.window == window) { now.area = area; return; }
    if (now.client) accessEnd();
    now = {&client, window, area, GetCurrentThreadId(), now.number + 1};
    told = {};
}
void accessEnd() {
    if (!now.client) return;
    if (std::exchange(answered, false)) if (ComPtr<IRawElementProviderSimple> root = ownRoot()) uia().UiaDisconnectProvider(root.Get());
    now.client = nullptr;
    kept = {};
}
bool accessAnswer(HWND window, WPARAM a, LPARAM b, LRESULT& result) {
    if (static_cast<long>(b) != static_cast<long>(UiaRootObjectId) || !now.client || window != now.window || GetCurrentThreadId() != now.thread || !uia().ok()) return false;
    ComPtr<IRawElementProviderSimple> root;
    root.Attach(elementAt({}));
    if (!root) return false;
    answered = true;
    result = uia().UiaReturnRawElementProvider(window, a, b, root.Get());
    return true;
}
void accessChanged() {
    ULONGLONG t = GetTickCount64();
    if (!now.client || t - told.at < 60 || !uia().ok() || !uia().UiaClientsAreListening()) return;
    told.at = t;
    try {
        forget();
        auto [text, selection] = now.client->document();
        const Accessible& root = tree();
        Path focus = focusPath(root), body;
        const bool there = document(root, &body) != nullptr;
        const std::size_t groups = root.children.size(), hash = std::hash<std::u16string>{}(text);
        Told before = std::exchange(told, {focus, selection, text.size(), hash, groups, t, true});
        auto raise = [&](const Path& p, EVENTID e) { ComPtr<IRawElementProviderSimple> x; x.Attach(elementAt(p)); if (x) uia().UiaRaiseAutomationEvent(x.Get(), e); };
        if (before.any && before.groups != groups) {                              // a menu or a panel came or went
            ComPtr<IRawElementProviderSimple> x;
            x.Attach(elementAt({kArea}));
            int id[] = {UiaAppendRuntimeId, now.number, kArea};
            if (x) uia().UiaRaiseStructureChangedEvent(x.Get(), StructureChangeType_ChildrenInvalidated, id, 3);
        }
        if (there && before.any && (before.length != text.size() || before.hash != hash)) raise(body, UIA_Text_TextChangedEventId);
        if (!before.any || before.focus != focus) raise(focus, UIA_AutomationFocusChangedEventId);
        if (there && before.any && before.selection != selection) raise(body, UIA_Text_TextSelectionChangedEventId);
    } catch (...) {}
}

}  // namespace wr::plugin
#endif
