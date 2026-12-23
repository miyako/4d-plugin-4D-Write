// The times of section 21.3 of DESIGN.md: write_bench [factor]. Fails when one is over its budget times factor.
#include "commands/Commands.h"
#include "editor/Editor.h"
#include "host.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif
using namespace wr;
int gFailures = 0;
namespace {
double factor = 1;
bool failed = false;
double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void budget(const char* what, double value, double limit, const char* unit = "ms") {
    bool over = value > limit * factor;
    failed = failed || over;
    std::printf("%-52s %9.1f %s (budget %.0f)%s\n", what, value, unit, limit, over ? "  OVER" : "");
}
double memory() {                                 // MB in use by the process, 0 where it is not known
#if defined(__APPLE__)
    task_vm_info_data_t i;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&i), &n) == KERN_SUCCESS) return double(i.phys_footprint) / 1048576;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX c{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof c)) return double(c.PrivateUsage) / 1048576;
#endif
    return 0;
}
std::string paragraphs(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s += "Paragraph " + std::to_string(i) + " has some words in it, and \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E too, so that lines break now and then in the way they do in letters and reports.\r";
    return s;
}
}  // namespace
int main(int argc, char** argv) {
    if (argc > 1) factor = std::atof(argv[1]);
    TestHost host;
    Caller wr{host, {}};
    { double t = now(); for (int i = 0; i < 20; ++i) { wr("WR New offscreen area"); wr("WR DELETE OFFSCREEN AREA", {I(std::int32_t(wr.number()))}); } budget("empty offscreen area", (now() - t) / 20, 50); }
    AreaPtr big = Registry::shared().create(true);
    double t = now();
    wr("WR INSERT TEXT", {I(big->id), S(paragraphs(10000).c_str())});
    auto docx = exportBytes(host, big, Format::docx);
    budget("10,000 paragraphs, then DOCX", now() - t, 5000);
    AreaPtr a = Registry::shared().create(true);
    wr("WR INSERT TEXT", {I(a->id), S(paragraphs(2300).c_str())});
    auto hundred = exportBytes(host, a, Format::docx);
    t = now();
    openBytes(host, a, hundred.value, Format::docx, Origin::code);
    std::int32_t pages;
    { std::lock_guard g(a->mutex); pages = a->layout()->pages(); }
    std::printf("(%d pages)\n", pages);
    budget("open and paginate about 100 pages of DOCX", now() - t, 2000);
    t = now();
    { std::lock_guard g(a->mutex); pagePng(*a->layout(), 5, 2); }
    budget("draw a page at 2x", now() - t, 100);
    AreaPtr e = Registry::shared().create(false);
    wr("WR INSERT TEXT", {I(e->id), S(paragraphs(4600).c_str())});
    {
        ui::Editor editor(e);
        editor.setViewport(1000, 700, 2);
        std::vector<std::uint8_t> bits(2000 * 1400 * 4);
        { std::lock_guard g(e->mutex); e->select(300000, 300000); ++e->scrolls; pages = e->layout()->pages(); }
        editor.run(host);
        editor.render(bits.data(), 2000, 1400, 8000);
        std::vector<double> times;
        for (int i = 0; i < 300; ++i) {
            double k = now();
            ui::Input in{ui::Input::Type::text};
            in.text = i % 7 ? u"a" : u" ";
            editor.handle(in);
            editor.run(host);
            editor.render(bits.data(), 2000, 1400, 8000);
            times.push_back(now() - k);
        }
        std::sort(times.begin(), times.end());
        std::printf("(%d pages, 1000 x 700 points at 2x)\n", pages);
        budget("key press to repaint, median", times[150], 16);
        budget("key press to repaint, 99th percentile", times[297], 50);
    }
    std::string text = paragraphs(75).substr(0, 10000);
    t = now();
    wr("WR INSERT TEXT", {I(a->id), S(text.c_str())});
    { std::lock_guard g(a->mutex); a->layout(); }
    budget("insert 10,000 characters", now() - t, 100);
    if (memory() > 0) {
        AreaPtr m = Registry::shared().create(true);
        double before = memory();
        wr("WR INSERT TEXT", {I(m->id), S(paragraphs(10000).c_str())});
        double size;
        { std::lock_guard g(m->mutex); m->layout(); size = double(documentToJson(m->document).dump().size()) / 1048576; }
        budget("model and layout, times document.json", (memory() - before) / size, 4, "x ");
        auto many = [&](int n) { for (int i = 0; i < n; ++i) { wr("WR New offscreen area"); std::int32_t id = std::int32_t(wr.number()); wr("WR INSERT TEXT", {I(id), S("x")}); wr("WR DELETE OFFSCREEN AREA", {I(id)}); } };
        many(200);
        before = memory();
        many(10000);
        budget("growth after 10,000 offscreen areas", 100 * std::max(0.0, memory() / before - 1), 5, "% ");
    }
    return failed ? 1 : 0;
}
