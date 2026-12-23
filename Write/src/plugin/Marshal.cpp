// Command parameters and results, converted from the types in the command table.
#include "SdkHost.h"
#include "core/Text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wr::plugin {

namespace {

double number(const Arg& a) {
    if (auto* i = std::get_if<std::int32_t>(&a.v)) return *i;
    if (auto* d = std::get_if<double>(&a.v)) return *d;
    return 0;
}
bool holdsText(PA_VariableKind k) { return k == eVK_ArrayUnicode || k == eVK_ArrayText; }
Arg array(PA_PluginParameters p, short i) {
    PA_Variable v = PA_GetVariableParameter(p, i);
    PA_VariableKind k = PA_GetVariableKind(v);
    if (k == eVK_ArrayOfArray) {
        Integers2D a;
        for (PA_long32 r = 0, n = PA_GetArrayNbElements(v); r <= n; ++r) {
            PA_Variable row = PA_GetArrayInArray(v, r);
            std::vector<std::int32_t> items;
            PA_VariableKind t = PA_GetVariableKind(row);
            if (t == eVK_ArrayLongint || t == eVK_ArrayInteger)
                for (PA_long32 c = 0, m = PA_GetArrayNbElements(row); c <= m; ++c) items.push_back(t == eVK_ArrayLongint ? PA_GetLongintInArray(row, c) : PA_GetIntegerInArray(row, c));
            a.rows.push_back(std::move(items));
        }
        return {std::move(a)};
    }
    TextArray a;
    a.text = holdsText(k) || k == eVK_Undefined;
    if (holdsText(k)) for (PA_long32 e = 1, n = PA_GetArrayNbElements(v); e <= n; ++e) { PA_Unistring u = PA_GetStringInArray(v, e); a.items.push_back(utf8(u)); }
    return {std::move(a)};
}
void setArray(PA_PluginParameters p, short i, const TextArray& a) {
    PA_Variable v = PA_GetVariableParameter(p, i);
    PA_VariableKind k = PA_GetVariableKind(v);
    bool made = k == eVK_Undefined;
    if (made) v = PA_CreateVariable(eVK_ArrayUnicode);
    else if (!holdsText(k)) return;                                              // another type: the core has reported it
    PA_ResizeArray(&v, PA_long32(a.items.size()));
    for (std::size_t e = 0; e < a.items.size(); ++e) {
        std::u16string w = toUtf16(a.items[e]);
        PA_Unistring u = PA_CreateUnistring(unichars(w));
        PA_SetStringInArray(v, PA_long32(e + 1), &u);
    }
    PA_SetVariableParameter(p, i, v, made ? 1 : 0);
}
// Interpreted code gives the pointer itself, compiled code a variable that holds a handle to it, or nothing.
void setPointer(PA_PluginParameters p, short i, const std::string& name) {
    Var q = name.empty() ? Var() : pointerTo(name);
    bool found = q.kind() == eVK_Pointer && q.raw().uValue.fPointer && *q.raw().uValue.fPointer;
    void* slot = reinterpret_cast<void**>(p->fParameters)[i - 1];
    if (!slot) return;
    if (!PA_IsCompiled(0)) {
        *static_cast<PointerBlock*>(slot) = found ? **q.raw().uValue.fPointer : PointerBlock{};
        return;
    }
    auto* v = static_cast<PA_Variable*>(slot);
    if (v->fType != eVK_Pointer) return;
    if (v->uValue.fPointer && *v->uValue.fPointer) **v->uValue.fPointer = found ? **q.raw().uValue.fPointer : PointerBlock{};
    else if (found) v->uValue.fPointer = q.release().uValue.fPointer;
}
Arg argument(PA_PluginParameters p, short i, Kind kind) {
    switch (kind) {
        case Kind::integer: return {std::int32_t(PA_GetLongParameter(p, i))};
        case Kind::real: return {double(PA_GetDoubleParameter(p, i))};
        case Kind::text: { PA_Unistring* u = PA_GetStringParameter(p, i); return {u ? utf8(*u) : std::string()}; }
        case Kind::date: { short d = 0, m = 0, y = 0; PA_GetDateParameter(p, i, &d, &m, &y); return {Date{y, m, d}}; }
        case Kind::time: return {std::int32_t(PA_GetTimeParameter(p, i))};
        case Kind::picture: return {Picture{pictureBytes(PA_GetPictureParameter(p, i))}};
        case Kind::blob: {
            Bytes b(std::size_t(std::max<PA_long32>(0, PA_GetBlobParameter(p, i, nullptr))));
            if (!b.empty()) PA_GetBlobParameter(p, i, b.data());
            return {std::move(b)};
        }
        case Kind::array: return array(p, i);
        case Kind::pointer: { PA_Pointer q = PA_GetPointerParameter(p, i); return {Pointer{q ? pointedName(*q) : ""}}; }
        default: return {};
    }
}
void output(PA_PluginParameters p, short i, Kind kind, const Arg& a) {
    switch (kind) {
        case Kind::integer: PA_SetLongParameter(p, i, PA_long32(number(a))); break;
        case Kind::real: PA_SetDoubleParameter(p, i, number(a)); break;
        case Kind::text:
            if (auto* s = std::get_if<std::string>(&a.v)) { std::u16string w = toUtf16(*s); if (PA_Unistring* u = PA_GetStringParameter(p, i)) PA_SetUnistring(u, unichars(w)); }
            break;
        case Kind::date: if (auto* d = std::get_if<Date>(&a.v)) PA_SetDateParameter(p, i, short(d->day), short(d->month), short(d->year)); break;
        case Kind::time: PA_SetTimeParameter(p, i, PA_long32(number(a))); break;
        case Kind::blob: if (auto* b = std::get_if<Bytes>(&a.v)) PA_SetBlobParameter(p, i, const_cast<std::uint8_t*>(b->data()), PA_long32(b->size())); break;
        case Kind::picture: if (auto* q = std::get_if<Picture>(&a.v)) PA_SetPictureParameter(p, i, makePicture4D(q->bytes)); break;
        case Kind::array: if (auto* t = std::get_if<TextArray>(&a.v)) setArray(p, i, *t); break;
        case Kind::pointer: if (auto* q = std::get_if<Pointer>(&a.v)) setPointer(p, i, q->variable); break;
        default: break;
    }
}
void result(PA_PluginParameters p, Kind kind, const Arg& a) {
    switch (kind) {
        case Kind::integer: PA_ReturnLong(p, PA_long32(number(a))); break;
        case Kind::real: PA_ReturnDouble(p, number(a)); break;
        case Kind::text: { auto* s = std::get_if<std::string>(&a.v); std::u16string w = s ? toUtf16(*s) : std::u16string(); PA_ReturnString(p, unichars(w)); break; }
        case Kind::date: { auto* d = std::get_if<Date>(&a.v); Date e = d ? *d : Date{}; PA_ReturnDate(p, short(e.day), short(e.month), short(e.year)); break; }
        case Kind::time: PA_ReturnTime(p, PA_long32(number(a))); break;
        case Kind::picture: { auto* q = std::get_if<Picture>(&a.v); PA_ReturnPicture(p, q ? makePicture4D(q->bytes) : nullptr); break; }
        case Kind::blob: { auto* b = std::get_if<Bytes>(&a.v); PA_ReturnBlob(p, b ? const_cast<std::uint8_t*>(b->data()) : nullptr, b ? PA_long32(b->size()) : 0); break; }
        case Kind::object: {                                                      // JSON; Null after an error
            auto* s = std::get_if<std::string>(&a.v);
            Var o = s && !s->empty() ? parseJson(*s) : Var();
            PA_ReturnObject(p, o.kind() == eVK_Object ? PA_GetObjectVariable(o.release()) : nullptr);
            break;
        }
        default: break;
    }
}

}  // namespace

void dispatch(std::int32_t selector, PluginBlock* params) {
    const auto& table = commandTable();
    if (selector < 2 || std::size_t(selector - 2) >= table.size()) return;
    const CommandInfo& c = table[std::size_t(selector - 2)];
    if (tracing()) std::fprintf(stderr, "WR %s\n", c.name);
    std::vector<Arg> args;
    for (std::size_t i = 0; i < c.parameters.size(); ++i)
        args.push_back(c.parameters[i].dir == Dir::out ? (c.parameters[i].kind == Kind::array ? array(params, short(i + 1)) : Arg{}) : argument(params, short(i + 1), c.parameters[i].kind));
    CallResult r = call(host(), selector, args);
    if (tracing() && r.error != Err::ok) std::fprintf(stderr, "WR %s: error %d\n", c.name, int(r.error));
    for (const auto& [i, v] : r.outputs) output(params, short(i + 1), c.parameters[std::size_t(i)].kind, v);
    if (c.returns != Kind::none) result(params, c.returns, r.result);
}

}  // namespace wr::plugin
