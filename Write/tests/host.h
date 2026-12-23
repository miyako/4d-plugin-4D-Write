// A host without 4D for the tests: files in memory, a small database, a printer that counts pages.
#pragma once
#include "commands/Commands.h"
#include "core/Text.h"
#include <map>

namespace wr {
class TestHost : public Host {
public:
    std::map<std::string, Bytes> files;
    std::vector<std::pair<std::string, std::vector<Arg>>> calls;                        // methods that ran
    std::map<std::string, std::int32_t> answers;                                       // what methods return
    std::function<void(const std::string&, const std::vector<Arg>&)> onCall;
    std::vector<std::vector<std::string>> records{{"Ada", "1200"}, {"Grace", "800"}, {"Alan", "50"}};
    std::int32_t record = 0, printedPages = 0, printedDocuments = 0, computed = 0;
    bool ok = false, coop = true, dialogs = false, answer = true;
    std::string url;

    bool cooperative() override { return coop; }
    bool interactive() override { return dialogs; }
    bool callMethod(const std::string& m, const std::vector<Arg>& a, std::int32_t* r) override { calls.push_back({m, a}); if (onCall) onCall(m, a); if (r) *r = answers.count(m) ? answers[m] : 0; return true; }
    Result<Shown> compute(const Object& o) override {
        ++computed;
        if (o.kind == Object::Kind::field) return {{records[std::size_t(record)][std::size_t(o.field - 1)], {}}, Err::ok};
        if (o.kind == Object::Kind::dateTime) return {{o.dateFormat ? "23/12/2026" : "10:00", {}}, Err::ok};
        if (o.source == "bad") return {{}, Err::expression};
        return {{"<" + o.source + ">", {}}, Err::ok};
    }
    bool validExpression(const std::string& s) override { return s != "bad"; }
    Result<FieldInfo> fieldInfo(std::int32_t t, std::int32_t f) override { if (t != 1 || f < 1 || f > 3) return {{}, Err::field}; return {{"People", f == 1 ? "Name" : f == 2 ? "Total" : "Photo", f == 3 ? FieldInfo::Type::blob : FieldInfo::Type::text}, Err::ok}; }
    std::pair<std::int32_t, std::int32_t> findField(const std::string& t, const std::string& f) override { return sameName(t, "People") ? std::pair{1, sameName(f, "Name") ? 1 : 2} : std::pair{0, 0}; }
    std::int32_t tableCount() override { return 1; }
    Err eachRecord(std::int32_t, const std::function<bool(std::int32_t, std::int32_t)>& fn) override { for (record = 0; record < std::int32_t(records.size()); ++record) if (!fn(record, std::int32_t(records.size()))) break; record = 0; return Err::ok; }
    Result<Bytes> readFile(const std::string& p) override { auto i = files.find(p); return i == files.end() ? Result<Bytes>{{}, Err::notFound} : Result<Bytes>{i->second, Err::ok}; }
    Err writeFile(const std::string& p, const Bytes& b) override { files[p] = b; return Err::ok; }
    bool fileExists(const std::string& p) override { return files.count(p) != 0; }
    std::function<bool(const std::uint8_t*, std::size_t)> openFile(const std::string& p) override { files[p].clear(); return [this, p](const std::uint8_t* d, std::size_t n) { files[p].insert(files[p].end(), d, d + n); return true; }; }
    void setOk(bool b) override { ok = b; }
    bool confirm(const std::string&, const std::string&, const std::string&) override { return answer; }
    void openUrl(const std::string& u) override { url = u; }
    Result<std::unique_ptr<Printer>> openPrinter(PrintSettings&, double, double, const std::string&, bool) override {
        struct P : Printer { TestHost& h; explicit P(TestHost& x) : h(x) {} Err add(const LayoutPtr& l) override { h.printedPages += l->pages(); ++h.printedDocuments; return Err::ok; } Err finish() override { return Err::ok; } };
        return {std::make_unique<P>(*this), Err::ok};
    }
};

// Calls a command by its name.
struct Caller {
    TestHost& host;
    CallResult last;
    CallResult& operator()(const char* name, std::vector<Arg> a = {}) { const CommandInfo* c = findCommand(name); last = {}; if (!c) { last.error = Err::command; return last; } last = call(host, c->selector, a); return last; }
    Err error() const { return last.error; }
    double number() const { if (auto* i = std::get_if<std::int32_t>(&last.result.v)) return *i; if (auto* d = std::get_if<double>(&last.result.v)) return *d; return -12345; }
    std::string text() const { auto* s = std::get_if<std::string>(&last.result.v); return s ? *s : ""; }
    Bytes bytes() const { if (auto* b = std::get_if<Bytes>(&last.result.v)) return *b; if (auto* p = std::get_if<Picture>(&last.result.v)) return p->bytes; return {}; }
    const Arg* out(int k) const { for (auto& [i, v] : last.outputs) if (i == k) return &v; return nullptr; }
    double num(int k) const { const Arg* a = out(k); if (!a) return -12345; if (auto* i = std::get_if<std::int32_t>(&a->v)) return *i; if (auto* d = std::get_if<double>(&a->v)) return *d; return -12345; }
    std::string str(int k) const { const Arg* a = out(k); auto* s = a ? std::get_if<std::string>(&a->v) : nullptr; return s ? *s : ""; }
};
inline Arg S(const char* s) { return Arg{std::string(s)}; }
inline Arg I(std::int32_t i) { return Arg{i}; }
inline Arg D(double d) { return Arg{d}; }
}  // namespace wr
