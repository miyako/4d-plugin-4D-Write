// The entry point of every command, its arguments, errors and events.
#include "Internal.h"
#include <algorithm>
#include <cmath>

namespace wr {

const std::vector<CommandInfo>& commandTable() {
    static const std::vector<CommandInfo> t = {
#define WR_COMMANDS
#include "core/Tables.inc"
#undef WR_COMMANDS
    };
    return t;
}
const CommandInfo* findCommand(std::string_view name) {
    static const auto index = [] { std::map<std::string, const CommandInfo*> m; for (const auto& c : commandTable()) m[lower(c.name)] = &c; return m; }();
    auto i = index.find(lower(name));
    return i == index.end() ? nullptr : i->second;
}
std::string errorMessage(Err e, const std::string& language) {
    struct Row { std::int32_t code; const char* text[5]; };                            // en ja fr de es
    static const Row rows[] = {
#define WR_ERROR_TEXTS
#include "core/Tables.inc"
#undef WR_ERROR_TEXTS
    };
    std::size_t l = 0;
    for (std::size_t i = 0; i < languages().size() && i < 5; ++i) if (languages()[i] == language) l = i;
    for (const Row& r : rows) if (r.code == std::int32_t(e)) return r.text[l] && *r.text[l] ? r.text[l] : r.text[0];
    return "";
}
std::vector<Host::Paper> Host::papers() {
    return {{"A4", 595.28, 841.89}, {"A3", 841.89, 1190.55}, {"A5", 419.53, 595.28}, {"B4 (JIS)", 728.5, 1031.81}, {"B5 (JIS)", 515.91, 728.5}, {"US Letter", 612, 792}, {"US Legal", 612, 1008}, {"Tabloid", 792, 1224}, {"Postcard", 283.46, 419.53}};
}

namespace detail {

namespace {
std::mutex& globalMutex() { static std::mutex m; return m; }
struct Globals { std::string errorMethod, jobName; std::map<std::int32_t, std::pair<Err, std::string>> processErrors; };
Globals& globals() { static Globals* g = new Globals; return *g; }
}
std::string errorMethod() { std::lock_guard g(globalMutex()); return globals().errorMethod; }
void setErrorMethod(std::string s) { std::lock_guard g(globalMutex()); globals().errorMethod = std::move(s); }
std::string jobName() { std::lock_guard g(globalMutex()); return globals().jobName; }
void setJobName(std::string s) { std::lock_guard g(globalMutex()); globals().jobName = std::move(s); }

double Ctx::d(std::size_t k) const {
    if (k >= args.size()) return 0;
    if (auto* i = std::get_if<std::int32_t>(&args[k].v)) return *i;
    if (auto* x = std::get_if<double>(&args[k].v)) return std::isfinite(*x) ? *x : 0;
    return 0;
}
std::int32_t Ctx::i(std::size_t k) const { return std::int32_t(std::clamp(std::trunc(d(k)), -2147483648.0, 2147483647.0)); }
std::string Ctx::s(std::size_t k) const { if (k < args.size()) if (auto* s = std::get_if<std::string>(&args[k].v)) return *s; return ""; }
const Bytes& Ctx::blob(std::size_t k) const { static const Bytes none; if (k < args.size()) if (auto* b = std::get_if<Bytes>(&args[k].v)) return *b; return none; }
const Bytes& Ctx::picture(std::size_t k) const { static const Bytes none; if (k < args.size()) if (auto* p = std::get_if<Picture>(&args[k].v)) return p->bytes; return none; }
Area& Ctx::open() {
    area = Registry::shared().get(i(0));
    if (!area) fail(Err::area);
    lock = std::unique_lock(area->mutex);
    if (area->closed) { lock.unlock(); area = nullptr; fail(Err::area); }
    return *area;
}

static const std::vector<Handler>& handlers() {
    static const auto t = [] {
        std::vector<Handler> v(commandTable().size() + 2, nullptr);
        for (auto list : {areaHandlers(), textHandlers(), styleHandlers(), objectHandlers(), documentHandlers(), obsoleteHandlers(), extensionHandlers()})
            for (const Command& e : list) if (const CommandInfo* c = findCommand(e.name)) v[std::size_t(c->selector)] = e.run;
        return v;
    }();
    return t;
}
}  // namespace detail
using namespace detail;

static void remember(Host& host, const AreaPtr& area, Err e, const std::string& text) {
    if (area) { std::lock_guard g(area->mutex); area->lastError = e; area->lastErrorText = text; return; }
    std::int32_t p = host.process();
    std::lock_guard g(globalMutex());
    if (e == Err::ok) globals().processErrors.erase(p); else globals().processErrors[p] = {e, text};
}
static void tell(Host& host, AreaId id, Err e, const std::string& text) {              // after the command (ERR-4)
    std::string m = errorMethod();
    if (m.empty() || e == Err::ok || e == Err::cancelled) return;
    std::string t = errorMessage(e, host.language());
    if (!text.empty()) t += " (" + text + ")";
    host.callMethod(m, {Arg{id}, Arg{std::int32_t(e)}, Arg{t}});
}
void reportError(Host& host, const AreaPtr& area, Err e, const std::string& text) {
    if (e == Err::cancelled) return;
    remember(host, area, e, text);
    tell(host, area ? area->id : 0, e, text);
}

CallResult call(Host& host, int selector, std::span<const Arg> args) {
    CallResult r;
    const auto& table = commandTable();
    if (selector < 2 || std::size_t(selector - 2) >= table.size()) { r.error = Err::command; return r; }
    const CommandInfo& info = table[std::size_t(selector - 2)];
    Ctx c{host, info, args, r, nullptr, {}};
    AreaId first = !info.parameters.empty() && std::string_view(info.parameters[0].name) == "area" ? c.i(0) : 0;
    std::string name = info.name;
    if (name == "WR Error number") {              // these three leave the state as it is
        AreaPtr a = Registry::shared().get(first);
        Err e = Err::ok;
        if (a) { std::lock_guard g(a->mutex); e = a->lastError; }
        else { std::int32_t p = host.process(); std::lock_guard g(globalMutex()); auto i = globals().processErrors.find(p); if (i != globals().processErrors.end()) e = i->second.first; else if (first) e = Err::area; }
        r.result = Arg{std::int32_t(e)};
        return r;
    }
    if (name == "WR Error text") { r.result = Arg{errorMessage(Err(c.i(0)), host.language())}; return r; }
    if (name == "WR Get on error method") { r.result = Arg{errorMethod()}; return r; }
    std::string text;

    bool redraw = false;
    try {
        Handler h = handlers()[std::size_t(selector)];
        if (!h) fail(Err::command);
        h(c);
    }
    catch (const Fail& f) { r.error = f.code; text = f.text; }
    catch (const std::bad_alloc&) { r.error = Err::memory; }
    catch (const std::exception& e) { r.error = Err::memory; text = e.what(); }

    if (c.area) {
        if (!c.lock.owns_lock()) c.lock.lock();
        redraw = !c.looks && !c.area->offscreen && c.area->updates;
        c.lock.unlock();
    }
    if (c.setsOk) host.setOk(r.error == Err::ok);
    bool cancelled = r.error == Err::cancelled;
    if (cancelled) r.error = Err::ok;
    remember(host, c.area, r.error, text);
    if (redraw) host.redraw(*c.area);
    tell(host, first, r.error, text);
    return r;
}

// ---- events ------------------------------------------------------------------------------------------------------------------------------

static std::string methodFor(const AreaPtr& a, std::int32_t code) {
    { std::lock_guard g(a->mutex); auto i = a->options.onEvent.find(code); if (i != a->options.onEvent.end() && !i->second.empty()) return i->second; }
    AreaOptions d = Registry::shared().defaults();
    auto i = d.onEvent.find(code);
    return i == d.onEvent.end() ? "" : i->second;
}
bool hasMethod(const AreaPtr& a, std::int32_t code) { return !methodFor(a, code).empty(); }
json::Value eventInfo(const char* name, const char* target, std::int32_t position, std::int32_t modifiers) {
    json::Value v = json::Value::object(), m = json::Value::array();
    v.set("event", name); v.set("pointer", "mouse"); v.set("target", target); v.set("position", position);
    if (modifiers & withShift) m.push("shift");
    if (modifiers & withAlt) m.push("alt");
    if (modifiers & withCommand) m.push("command");
    if (modifiers & withControl) m.push("control");
    v.set("modifiers", std::move(m));
    return v;
}
bool fire(Host& host, const AreaPtr& area, std::int32_t code, std::int32_t detail, std::int32_t modifiers, json::Value info) {
    std::string m = methodFor(area, code);
    if (m.empty() || !host.cooperative()) return false;
    if (!info.isObject()) info = eventInfo("selection");
    json::Value old;
    { std::lock_guard g(area->mutex); old = std::move(area->eventInfo); if (!info.has("zoom")) info.set("zoom", area->options.get(areaProp::zoom)); area->eventInfo = std::move(info); }
    std::int32_t result = 0;
    auto bit = [&](std::int32_t b) { return Arg{std::int32_t((modifiers & b) != 0)}; };
    host.callMethod(m, {Arg{area->id}, bit(withShift), bit(withAlt), bit(withCommand), Arg{code}, Arg{detail}}, &result);
    { std::lock_guard g(area->mutex); area->eventInfo = std::move(old); }
    bool mayStop = event::original(code) || code == event::tap || code == event::longPress;         // the others tell only (EVT-3)
    return mayStop && result == 1;
}

}  // namespace wr
