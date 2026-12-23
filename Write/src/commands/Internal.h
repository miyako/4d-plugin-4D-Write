// Shared by the files of commands/.
#pragma once
#include "Commands.h"
#include "core/Strings.h"
#include "core/Text.h"

namespace wr::detail {

struct Fail { Err code; std::string text; };
[[noreturn]] inline void fail(Err e, std::string t = {}) { throw Fail{e, std::move(t)}; }
inline void check(Err e) { if (e != Err::ok) fail(e); }
inline void require(bool ok, Err e) { if (!ok) fail(e); }

// Arguments, results and the locked area of one call.
struct Ctx {
    Host& host;
    const CommandInfo& info;
    std::span<const Arg> args;
    CallResult& r;
    AreaPtr area;
    std::unique_lock<std::mutex> lock;
    bool looks = false;                           // the command only looks: nothing to redraw
    bool setsOk = false;

    bool given(std::size_t k) const { return k < args.size() && !std::holds_alternative<std::monostate>(args[k].v); }
    double d(std::size_t) const;
    std::int32_t i(std::size_t) const;
    std::string s(std::size_t) const;
    const Bytes& blob(std::size_t) const;
    const Bytes& picture(std::size_t) const;
    bool on(std::size_t k) const { return i(k) == 1; }                                  // anything else is off, as the manual says

    void out(int k, Arg v) { r.outputs.emplace_back(k, std::move(v)); }
    void out(int k, std::int32_t v) { out(k, Arg{v}); }
    void out(int k, double v) { out(k, Arg{v}); }
    void out(int k, std::string v) { out(k, Arg{std::move(v)}); }
    void result(Arg v) { r.result = std::move(v); }

    Area& open();                                 // the area of parameter 0, locked
    Area& look() { looks = true; return open(); } // the same, for a command that changes nothing
    template <class F> auto unlocked(F fn) {      // while 4D runs (THR-2)
        lock.unlock();
        struct Again { std::unique_lock<std::mutex>& l; ~Again() { l.lock(); } } again{lock};
        return fn();
    }
};
using Handler = void (*)(Ctx&);
struct Command { const char* name; Handler run; };
std::span<const Command> areaHandlers();
std::span<const Command> textHandlers();
std::span<const Command> styleHandlers();
std::span<const Command> objectHandlers();
std::span<const Command> documentHandlers();
std::span<const Command> obsoleteHandlers();
std::span<const Command> extensionHandlers();

std::string errorMethod();
void setErrorMethod(std::string);
std::string jobName();
void setJobName(std::string);
void eachStory(Document&, const std::function<void(const StoryRef&)>&);
void mapObjects(Document&, const std::function<ObjectPtr(const ObjectPtr&, const StoryRef&)>&);           // null keeps it
WriteOptions writeOptions(Area&, bool references);
double insertedWidth(Area&, Object&);             // the size of a new picture, at most the column
Bytes previewPng(Area&);                          // of the first page, small

}  // namespace wr::detail
