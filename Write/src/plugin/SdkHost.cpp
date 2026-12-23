// From 4D Draw and 4D View, Copyright (c) 2026 Keisuke Miyako (MIT); see THIRD-PARTY-NOTICES.
#include "SdkHost.h"
#include "EntryPoints.h"
#include "PrivateTypes.h"
#include "cli/Files.h"
#include "core/Strings.h"
#include "core/Text.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

namespace wr::plugin {

namespace {
namespace cmd {                                   // 4D command numbers
enum : PA_long32 {
    string = 10, currentDate = 33, alert = 41, printSettings = 106, beep = 151, confirm = 162, pushRecord = 176, popRecord = 177, currentTime = 178,
    getPointer = 304, get4DFolder = 485, openUrl = 673, printableArea = 703, printableMargin = 711, setPrintOption = 733, getPrintOption = 734,
    printOptionValues = 785, currentPrinter = 788, selectDocument = 905, convertPicture = 1002, databaseLocalization = 1009, jsonParse = 1218,
    applicationInfo = 1599, formulaFromString = 1601, processInfo = 1843,
};
}
std::thread::id gMain;
std::string environment(const char* name) { const char* v = std::getenv(name); return v ? v : ""; }
bool failed() { return PA_GetLastError() != eER_NoErr; }
}  // namespace

bool tracing() { static const bool on = std::getenv("WR_TRACE") != nullptr; return on; }

// ---- conversions -----------------------------------------------------------------------------------------------

std::string utf8(const PA_Unichar* s, PA_long32 n) { return s && n > 0 ? toUtf8(std::u16string_view(reinterpret_cast<const char16_t*>(s), std::size_t(n))) : std::string(); }
std::string utf8(PA_Unistring& u) { return utf8(PA_GetUnistring(&u), PA_GetUnistringLength(&u)); }

Var Var::number(std::int32_t n) { Var v = of(eVK_Longint); PA_SetLongintVariable(&v.v_, n); return v; }
Var Var::real(double n) { Var v = of(eVK_Real); PA_SetRealVariable(&v.v_, n); return v; }
Var Var::text(const std::string& s) {
    std::u16string w = toUtf16(s);
    PA_Unistring u = PA_CreateUnistring(unichars(w));
    Var v = of(eVK_Unistring);
    PA_SetStringVariable(&v.v_, &u);              // the variable owns it now
    return v;
}
Var Var::table(std::int32_t table) { Var v; PA_SetTableFieldVariable(&v.v_, short(table), 0); return v; }      // nothing to clear
double Var::toNumber() const {
    switch (kind()) {
        case eVK_Longint: case eVK_Integer: return PA_GetLongintVariable(v_);
        case eVK_Real: return PA_GetRealVariable(v_);
        case eVK_Boolean: return PA_GetBooleanVariable(v_) ? 1 : 0;
        case eVK_Time: return PA_GetTimeVariable(v_);
        default: return 0;
    }
}
std::string Var::toText() const {
    if (kind() != eVK_Unistring && kind() != eVK_Text) return {};
    PA_Unistring u = PA_GetStringVariable(v_);
    return utf8(u);
}
Var run4D(PA_long32 command, std::vector<Var>& args) {
    std::vector<PA_Variable> v;
    for (auto& a : args) v.push_back(a.raw());
    PA_Variable r = PA_ExecuteCommandByID(command, v.empty() ? nullptr : v.data(), short(v.size()));
    for (std::size_t i = 0; i < args.size(); ++i) args[i].raw() = v[i];         // output parameters
    return Var(r);
}
Var run4D(PA_long32 command) { std::vector<Var> none; return run4D(command, none); }
Var parseJson(const std::string& s) { std::vector<Var> a; a.push_back(Var::text(s)); return run4D(cmd::jsonParse, a); }
Var pointerTo(const std::string& variable) { std::vector<Var> a; a.push_back(Var::text(variable)); return run4D(cmd::getPointer, a); }
std::string pointedName(const PointerBlock& p) {
    if (p.fClass != 1) return {};
    const char* n = p.uValue.fVariable.fName;
    std::string name(n, strnlen(n, sizeof p.uValue.fVariable.fName));
    if (p.fScope == 2 && name.rfind("<>", 0) != 0) name = "<>" + name;
    if (p.uValue.fVariable.fIndice > 0) name += "{" + std::to_string(p.uValue.fVariable.fIndice) + "}";
    return name;
}

static Bytes representation(PA_Picture p, PA_long32 index) {
    Bytes b;
    PA_Handle h = PA_NewHandle(0);
    PA_Unistring type = PA_GetPictureData(p, index, h);
    if (!failed()) {
        if (PA_long32 n = PA_GetHandleSize(h); n > 0) {
            auto* d = reinterpret_cast<std::uint8_t*>(PA_LockHandle(h));
            b.assign(d, d + n);
            PA_UnlockHandle(h);
        }
    }
    PA_DisposeUnistring(&type);
    PA_DisposeHandle(h);
    return b;
}
static PA_long32 find(PA_Picture p, std::initializer_list<const char*> types) {
    PA_long32 best = 0;
    std::size_t rank = types.size();
    for (PA_long32 i = 1; i < 64; ++i) {
        PA_Unistring u = PA_GetPictureData(p, i, nullptr);
        if (failed()) break;
        std::string t = utf8(u);
        PA_DisposeUnistring(&u);
        std::size_t k = 0;
        for (const char* name : types) { if (k < rank && t.rfind(name, 0) == 0) { rank = k; best = i; } ++k; }
    }
    return best;
}
Bytes pictureBytes(PA_Picture p) {
    if (!p) return {};
    if (PA_long32 i = find(p, {".svg", ".pdf", ".png", ".jpg", ".jpeg"})) return representation(p, i);
    std::vector<Var> a;
    a.push_back(Var::of(eVK_Picture));
    PA_SetPictureVariable(&a[0].raw(), PA_DuplicatePicture(p, 0));
    a.push_back(Var::text(".png"));
    run4D(cmd::convertPicture, a);
    PA_Picture q = PA_GetPictureVariable(a[0].raw());
    PA_long32 i = q ? find(q, {".png"}) : 0;
    return i ? representation(q, i) : Bytes{};
}
PA_Picture makePicture4D(const Bytes& b) { return b.empty() ? nullptr : PA_CreatePicture(const_cast<std::uint8_t*>(b.data()), PA_long32(b.size())); }

// ---- processes ---------------------------------------------------------------------------------------

void start() { gMain = std::this_thread::get_id(); }
static std::optional<bool> flag(Var& object, const char16_t* name) {
    if (object.kind() != eVK_Object) return {};
    std::u16string key = name;
    PA_Unistring k = PA_CreateUnistring(unichars(key));
    PA_Variable p = PA_GetObjectProperty(PA_GetObjectVariable(object.raw()), &k);
    std::optional<bool> r;
    if (!failed() && PA_GetVariableKind(p) == eVK_Boolean) r = PA_GetBooleanVariable(p) != 0;
    PA_DisposeUnistring(&k);
    return r;
}
bool cooperative() {
    if (std::this_thread::get_id() == gMain) return true;
    std::vector<Var> a;
    a.push_back(Var::number(PA_GetCurrentProcessNumber()));
    Var info = run4D(cmd::processInfo, a);
    auto preemptive = flag(info, u"preemptive");
    return preemptive && !*preemptive;            // unknown: as in a preemptive process
}
bool SdkHost::interactive() {
    static const bool headless = [] { Var i = run4D(cmd::applicationInfo); return flag(i, u"headless").value_or(false); }();
    return !headless && cooperative();
}
bool runOnMainThread(const std::function<void()>& fn) {
    if (std::this_thread::get_id() == gMain) { fn(); return true; }
    struct Call { const std::function<void()>& fn; bool ran; } call{fn, false};
    PA_RunInMainProcess([](void* p) {
        auto* c = static_cast<Call*>(p);
        try { c->fn(); c->ran = true; } catch (...) {}                           // nothing may cross 4D
    }, &call);
    return call.ran;
}
SdkHost& host() { static SdkHost h; return h; }

// ---- methods and expressions ------------------------------------------------------------------------------

bool SdkHost::callMethod(const std::string& name, const std::vector<Arg>& values, std::int32_t* result) {
    std::u16string n = toUtf16(name);
    PA_long32 id = name.empty() || n.size() > 255 ? 0 : PA_GetMethodID(unichars(n));
    if (id <= 0) return false;
    std::vector<Var> a;
    for (const Arg& v : values) {
        if (auto* i = std::get_if<std::int32_t>(&v.v)) a.push_back(Var::number(*i));
        else if (auto* d = std::get_if<double>(&v.v)) a.push_back(Var::real(*d));
        else if (auto* s = std::get_if<std::string>(&v.v)) a.push_back(Var::text(*s));
        else if (auto* p = std::get_if<Pointer>(&v.v)) a.push_back(pointerTo(p->variable));
    }
    std::vector<PA_Variable> raw;
    for (auto& v : a) raw.push_back(v.raw());
    Var r(PA_ExecuteMethodByID(id, raw.empty() ? nullptr : raw.data(), short(raw.size())));
    for (std::size_t i = 0; i < a.size(); ++i) a[i].raw() = raw[i];
    if (result) *result = std::int32_t(std::clamp(r.toNumber(), -2147483648.0, 2147483647.0));
    return true;
}
// PA_ExecuteObjectMethod passes 4D two variables whose filler byte it never sets, and 4D may then crash.
static Var callObject(Var& object, std::vector<Var>& nameAndArguments) {
    std::vector<PA_Variable*> p{&object.raw()};
    for (Var& v : nameAndArguments) p.push_back(&v.raw());
    PA_Variable result{};
    result.fType = eVK_Undefined;
    EngineBlock b{};
    b.fPtr1 = p.data();
    b.fPtr2 = &result;
    b.fParam2 = sLONG_PTR(p.size());
    Call4D(EX_CALL_OBJ_FUNCTION, &b);
    return Var(result);
}
// 1: in the host database, also when a component such as WriteKit made the call.
// Try keeps 4D's error window away, for an expression that does not parse as well as for one that fails.
static Var evaluate(const std::string& code, bool runIt) {
    std::vector<Var> f, a;
    f.push_back(Var::text(runIt ? "Try(Formula from string($1;1).call(Null))" : "Try(Formula from string($1;1))"));
    Var formula = run4D(cmd::formulaFromString, f);
    if (formula.kind() != eVK_Object) return {};
    a.push_back(Var::text("call"));
    a.push_back(Var::of(eVK_Null));
    a.push_back(Var::text(code));
    return callObject(formula, a);
}
bool SdkHost::validExpression(const std::string& s) {
    Var v = evaluate(s, false);
    return v.kind() == eVK_Object && PA_GetObjectVariable(v.raw()) != nullptr;
}
// As 4D's String writes it, with the formats of the reference (REF-11).
static Shown shown(Var value, const Object& o) {
    PA_VariableKind k = value.kind();
    if (k == eVK_Unistring || k == eVK_Text) return {value.toText(), {}};
    if (k == eVK_Picture) return {{}, pictureBytes(PA_GetPictureVariable(value.raw()))};
    if (k == eVK_Date) { short d = 0, m = 0, y = 0; PA_GetDateVariable(value.raw(), &d, &m, &y); if (!d && !m && !y) return {}; }
    if (k != eVK_Real && k != eVK_Longint && k != eVK_Integer && k != eVK_Boolean && k != eVK_Date && k != eVK_Time) return {};
    std::vector<Var> a;
    a.push_back(std::move(value));
    if (k == eVK_Date) { if (o.dateFormat) a.push_back(Var::number(o.dateFormat)); }
    else if (k == eVK_Time) { if (o.timeFormat) a.push_back(Var::number(o.timeFormat)); }
    else if (!o.format.empty()) a.push_back(Var::text(o.format));
    return {run4D(cmd::string, a).toText(), {}};
}
static PA_FieldKind fieldKind(std::int32_t t, std::int32_t f) {
    PA_FieldKind kind = eFK_InvalidFieldKind;
    short length = 0;
    char indexed = 0;
    PA_long32 attributes = 0;
    if (t < 1 || t > PA_CountTables() || f < 1 || f > PA_CountFields(short(t))) return kind;
    PA_GetFieldProperties(short(t), short(f), &kind, &length, &indexed, &attributes);
    return failed() ? eFK_InvalidFieldKind : kind;
}
Result<Shown> SdkHost::compute(const Object& o) {
    if (o.kind == Object::Kind::dateTime) {
        std::string s;
        if (o.dateFormat) s = shown(run4D(cmd::currentDate), o).text;
        if (o.timeFormat) s += (s.empty() ? "" : " ") + shown(run4D(cmd::currentTime), o).text;
        return {{s, {}}, Err::ok};
    }
    if (o.kind == Object::Kind::expression) {
        Var v = evaluate(o.source, true);
        if (v.kind() == eVK_Undefined) return {{}, Err::expression};
        return {shown(std::move(v), o), Err::ok};
    }
    short t = short(o.table), f = short(o.field);
    PA_FieldKind k = fieldKind(o.table, o.field);
    if (k == eFK_InvalidFieldKind) return {{}, Err::field};
    if (PA_RecordNumber(t) == -1) return {{}, Err::ok};                            // no current record: blank (REF-9). -3 is a new one
    Var v;
    switch (k) {
        case eFK_AlphaField: case eFK_TextField: { PA_Unistring u = PA_GetStringField(t, f); std::string s = utf8(u); PA_DisposeUnistring(&u); return {{s, {}}, Err::ok}; }
        case eFK_IntegerField: v = Var::number(PA_GetIntegerField(t, f)); break;
        case eFK_LongintField: v = Var::number(PA_GetLongintField(t, f)); break;
        case eFK_RealField: case eFK_FloatField: case eFK_Long8: v = Var::real(PA_GetRealField(t, f)); break;
        case eFK_BooleanField: v = Var::of(eVK_Boolean); PA_SetBooleanVariable(&v.raw(), PA_GetBooleanField(t, f)); break;
        case eFK_TimeField: v = Var::of(eVK_Time); PA_SetTimeVariable(&v.raw(), PA_GetTimeField(t, f)); break;
        case eFK_DateField: { short d = 0, m = 0, y = 0; PA_GetDateField(t, f, &d, &m, &y); v = Var::of(eVK_Date); PA_SetDateVariable(&v.raw(), d, m, y); break; }
        case eFK_PictureField: return {{{}, pictureBytes(PA_GetPictureField(t, f))}, Err::ok};
        default: return {{}, Err::field};
    }
    return {shown(std::move(v), o), Err::ok};
}

// ---- fields and records ------------------------------------------------------------------------------------------

static std::string nameOf(void (*get)(short, short, PA_Unichar*), short t, short f) {
    PA_Unichar b[256] = {};
    get(t, f, b);
    PA_long32 n = 0;
    while (n < 255 && b[n]) ++n;
    return utf8(b, n);
}
static std::string tableName(std::int32_t t) { return nameOf([](short a, short, PA_Unichar* n) { PA_GetTableName(a, n); }, short(t), 0); }
static std::string fieldName(std::int32_t t, std::int32_t f) { return nameOf([](short a, short b, PA_Unichar* n) { PA_GetFieldName(a, b, n); }, short(t), short(f)); }
Result<FieldInfo> SdkHost::fieldInfo(std::int32_t t, std::int32_t f) {
    PA_FieldKind k = fieldKind(t, f);
    if (k == eFK_InvalidFieldKind) return {{}, Err::field};
    FieldInfo i;
    i.table = tableName(t);
    i.field = fieldName(t, f);
    using K = FieldInfo::Type;
    switch (k) {
        case eFK_AlphaField: case eFK_TextField: i.type = K::text; break;
        case eFK_RealField: case eFK_IntegerField: case eFK_LongintField: case eFK_Long8: case eFK_FloatField: i.type = K::number; break;
        case eFK_DateField: i.type = K::date; break;
        case eFK_TimeField: i.type = K::time; break;
        case eFK_BooleanField: i.type = K::boolean; break;
        case eFK_PictureField: i.type = K::picture; break;
        case eFK_BlobField: i.type = K::blob; break;
        case eFK_ObjectField: i.type = K::object; break;
        default: i.type = K::other;
    }
    return {i, Err::ok};
}
std::pair<std::int32_t, std::int32_t> SdkHost::findField(const std::string& table, const std::string& field) {
    for (std::int32_t t = 1, n = PA_CountTables(); t <= n; ++t) {
        if (!sameName(tableName(t), table)) continue;
        for (std::int32_t f = 1, m = PA_CountFields(short(t)); f <= m; ++f) if (fieldKind(t, f) != eFK_InvalidFieldKind && sameName(fieldName(t, f), field)) return {t, f};
    }
    return {0, 0};
}
// The current record is pushed and popped, with changes that are not saved yet (MRG-3).
Err SdkHost::eachRecord(std::int32_t table, const std::function<bool(std::int32_t, std::int32_t)>& fn) {
    if (table < 1 || table > PA_CountTables()) return Err::field;
    short t = short(table);
    std::int32_t count = PA_RecordsInSelection(t);
    PA_long32 selected = PA_SelectedRecordNumber(t);
    bool loaded = PA_RecordNumber(t) != -1;
    auto onTable = [&](PA_long32 command) { std::vector<Var> a; a.push_back(Var::table(table)); run4D(command, a); };
    if (loaded) onTable(cmd::pushRecord);
    for (std::int32_t i = 0; i < count; ++i) {
        PA_GotoSelectedRecord(t, i + 1);
        if (!fn(i, count)) break;
        PA_YieldAbsolute();
    }
    if (count && selected >= 0) PA_GotoSelectedRecord(t, selected + 1);
    if (loaded) onTable(cmd::popRecord);
    return Err::ok;
}
Bytes SdkHost::readField(std::int32_t table, std::int32_t field) {
    PA_FieldKind k = fieldKind(table, field);
    short t = short(table), f = short(field);
    if (k == eFK_InvalidFieldKind || PA_RecordNumber(t) == -1) return {};
    if (k == eFK_PictureField) return pictureBytes(PA_GetPictureField(t, f));
    if (k != eFK_BlobField) return {};
    Bytes b(std::size_t(std::max<PA_long32>(0, PA_GetBlobField(t, f, nullptr))));
    if (!b.empty()) PA_GetBlobField(t, f, b.data());
    return b;
}

// ---- files -------------------------------------------------------------------------------------------------------------

std::string SdkHost::systemPath(const std::string& p) { return systemPathOf(p); }
std::string SdkHost::fullPath(const std::string& p) {                             // a bare name is beside the structure
    if (p.empty() || p.find_first_of("/\\:") != std::string::npos) return nativePath(p);
    std::vector<Var> a;
    a.push_back(Var::number(PA_Is4DClient() ? 3 : 4));
    return nativePath(run4D(cmd::get4DFolder, a).toText() + p);
}
Result<Bytes> SdkHost::readFile(const std::string& p) { return cli::readFile(fullPath(p)); }
Err SdkHost::writeFile(const std::string& p, const Bytes& b) { return cli::writeFile(fullPath(p), b); }
bool SdkHost::fileExists(const std::string& p) { std::error_code e; return std::filesystem::exists(cli::pathOf(fullPath(p)), e); }
// 4D Server keeps the documents of a plug-in beside its structure file, and gives them to its clients.
Result<Bytes> SdkHost::readTemplate(const std::string& name, bool onServer) {
    if (!onServer || !PA_Is4DClient()) return Host::readTemplate(name, onServer);
    std::u16string n = toUtf16(name);
    if (n.size() > 255) return {{}, Err::notFound};
    PA_long32 size = PA_ReceiveDocumentFromServer(unichars(n), nullptr);
    if (failed() || size <= 0) return {{}, Err::notFound};
    Bytes b;
    b.resize(std::size_t(size));
    if (PA_ReceiveDocumentFromServer(unichars(n), b.data()) != size || failed()) return {{}, Err::notFound};
    return {std::move(b), Err::ok};
}
Err SdkHost::writeTemplate(const std::string& name, const Bytes& b, bool onServer) {
    if (!onServer || !PA_Is4DClient()) return Host::writeTemplate(name, b, onServer);
    std::u16string n = toUtf16(name);
    if (n.size() > 255 || b.empty()) return Err::notSaved;
    Bytes copy = b;
    PA_SendDocumentToServer(unichars(n), copy.data(), PA_long32(copy.size()), 0, 0);
    if (failed()) return Err::notSaved;
    auto now = readTemplate(name, true);          // 4D does not say whether the server could write it
    return now && now.value == b ? Err::ok : Err::notSaved;
}
std::function<bool(const std::uint8_t*, std::size_t)> SdkHost::openFile(const std::string& p) {
    auto f = std::make_shared<std::ofstream>(cli::pathOf(fullPath(p)), std::ios::binary | std::ios::trunc);
    if (!*f) return {};
    return [f](const std::uint8_t* d, std::size_t n) { f->write(reinterpret_cast<const char*>(d), std::streamsize(n)); f->flush(); return bool(*f); };
}
Result<std::string> SdkHost::chooseFile(bool save, const std::string& suggestion, Format& format) {
    std::string answer, ext = format == Format::unknown ? ".4ww" : extensionOf(format);
    if (std::getenv("WR_FILE")) {                                                // unattended tests: paths separated by |
        static std::atomic<std::size_t> next{0};
        std::string s = environment("WR_FILE");
        for (std::size_t i = 0, at = 0, which = next++;; ++i) {
            std::size_t bar = s.find('|', at);
            if (i == which) answer = s.substr(at, bar == std::string::npos ? bar : bar - at);
            if (bar == std::string::npos) break;
            at = bar + 1;
        }
    } else {
        if (!interactive()) return {{}, Err::unavailable};
        std::string l = language(), name = suggestion;
        if (auto sep = name.find_last_of("/\\:"); sep != std::string::npos) name.erase(0, sep + 1);
        if (save && formatOfExtension(name) == Format::unknown) name = (name.empty() ? std::string(tr(l, "untitled")) : name) + ext;
        std::vector<Var> a;
        a.push_back(Var::text(save ? name : std::string()));
        a.push_back(Var::text(!save ? ".4ww;.4wwt;.docx;.rtf;.html;.htm;.txt" : format == Format::pdf ? ".pdf" : ".4ww;.4wwt;.docx;.rtf;.html;.txt;.pdf"));
        a.push_back(Var::text(tr(l, save ? "file.save" : "file.open")));
        a.push_back(Var::number(save ? 8 : 0));                                  // 8: file name entry
        a.push_back(Var::of(eVK_ArrayUnicode));
        run4D(cmd::selectDocument, a);
        if (PA_GetArrayNbElements(a[4].raw()) >= 1) { PA_Unistring u = PA_GetStringInArray(a[4].raw(), 1); answer = utf8(u); }
    }
    if (answer.empty()) return {{}, Err::cancelled};
    if (Format f = formatOfExtension(answer); f != Format::unknown) format = f;
    else if (save) answer += ext;
    return {answer, Err::ok};
}

// ---- the rest of 4D ------------------------------------------------------------------------------------------------------

std::string SdkHost::language() {
    static std::mutex m;
    static std::string name;
    { std::lock_guard g(m); if (!name.empty()) return name; }
    std::vector<Var> a;
    a.push_back(Var::number(1));                                                 // current localization
    std::string s = lower(run4D(cmd::databaseLocalization, a).toText()).substr(0, 2), found = "en";
    for (const auto& l : languages()) if (s == l) found = l;
    std::lock_guard g(m);
    return name = found;
}
void SdkHost::setOk(bool ok) { std::u16string n = u"OK"; PA_SetVariable(unichars(n), Var::number(ok ? 1 : 0).release(), 0); }
static bool okVariable() { std::u16string n = u"OK"; PA_Variable v = PA_GetVariable(unichars(n)); return !failed() && PA_GetVariableKind(v) != eVK_Undefined && PA_GetLongintVariable(v) == 1; }
void SdkHost::openUrl(const std::string& url) { std::vector<Var> a; a.push_back(Var::text(url)); run4D(cmd::openUrl, a); }
void SdkHost::alert(const std::string& s) { if (!interactive()) return; std::vector<Var> a; a.push_back(Var::text(s)); run4D(cmd::alert, a); }
void SdkHost::beep() { if (interactive()) run4D(cmd::beep); }
bool SdkHost::confirm(const std::string& message, const std::string& ok, const std::string& cancel) {
    if (!interactive()) return false;
    std::vector<Var> a;
    for (const auto& s : {message, ok, cancel}) a.push_back(Var::text(s));
    run4D(cmd::confirm, a);
    return okVariable();
}

// ---- printing --------------------------------------------------------------------------------------------------------------

static std::vector<double> numbers(PA_long32 command, std::initializer_list<std::int32_t> in) {
    std::vector<Var> a;
    for (std::int32_t d : in) a.push_back(Var::number(d));
    run4D(command, a);
    std::vector<double> out;
    for (auto& v : a) out.push_back(v.toNumber());
    return out;
}
std::string SdkHost::printer() { return run4D(cmd::currentPrinter).toText(); }
std::vector<Host::Paper> SdkHost::papers() {
    std::vector<Var> a;
    a.push_back(Var::number(1));                                                 // Paper option: names, heights, widths
    a.push_back(Var::of(eVK_ArrayUnicode));
    a.push_back(Var::of(eVK_ArrayLongint));
    a.push_back(Var::of(eVK_ArrayLongint));
    run4D(cmd::printOptionValues, a);
    std::vector<Paper> out;
    if (!failed() && a[1].kind() == eVK_ArrayUnicode && a[2].kind() == eVK_ArrayLongint && a[3].kind() == eVK_ArrayLongint) {
        PA_long32 n = std::min({PA_GetArrayNbElements(a[1].raw()), PA_GetArrayNbElements(a[2].raw()), PA_GetArrayNbElements(a[3].raw())});
        for (PA_long32 i = 1; i <= n; ++i) {
            PA_Unistring u = PA_GetStringInArray(a[1].raw(), i);
            Paper p{utf8(u), double(PA_GetLongintInArray(a[3].raw(), i)), double(PA_GetLongintInArray(a[2].raw(), i)), {}};
            if (p.width > 0 && p.height > 0) out.push_back(std::move(p));
        }
    }
    return out.empty() ? Host::papers() : out;
}
Err SdkHost::pageSetup(PrintSettings&, double& width, double& height) {
    if (!std::getenv("WR_PAGE_SETUP")) {                                         // unattended tests: accepted as it is
        if (!interactive()) return Err::unavailable;
        numbers(cmd::setPrintOption, {2, width > height ? 2 : 1});
        numbers(cmd::printSettings, {1});
        if (!okVariable()) return Err::cancelled;
    }
    auto m = numbers(cmd::printableMargin, {0, 0, 0, 0}), s = numbers(cmd::printableArea, {0, 0});
    if (!(s[0] > 1) || !(s[1] > 1)) return Err::noPrinter;                        // height, width; margins left top right bottom
    width = s[1] + m[0] + m[2];
    height = s[0] + m[1] + m[3];
    return Err::ok;
}
Result<std::unique_ptr<Printer>> SdkHost::openPrinter(PrintSettings& s, double width, double height, const std::string& title, bool dialog) {
    if (!cooperative()) return {nullptr, Err::cooperative};
    PrintJob job;
    job.settings = s;
    job.paperWidth = width;
    job.paperHeight = height;
    job.title = title;
    job.printer = s.printer.empty() ? printer() : s.printer;
    job.dialog = dialog && interactive();
    // 4D's own destination is honoured: 2 file, 3 PDF file (PRN-3).
    std::vector<Var> a;
    a.push_back(Var::number(9));
    a.push_back(Var::number(0));
    a.push_back(Var::text(""));
    run4D(cmd::getPrintOption, a);
    if (int d = int(a[1].toNumber()); (d == 2 || d == 3) && !a[2].toText().empty()) {
        std::string path = a[2].toText();
        if (d == 2) { job.settings.destination = 2; job.settings.path = nativePath(path); }
        else if (auto file = openFile(path)) return {filePrinter(std::move(file), s), Err::ok};
        else return {nullptr, Err::notSaved};
    }
    return startPrinting(job);
}

}  // namespace wr::plugin
