// Damaged input for every reader: write_fuzz [seconds [seed]]. Reports the input that crashes in fuzz-last.bin.
// Build it with -fsanitize=address,undefined to see what an ordinary build hides.
#include "commands/Commands.h"
#include "formats/Zip.h"
#include "sample.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>

using namespace wr;
namespace {
std::mt19937 rng;
Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }
std::string text(const Bytes& b) { return {b.begin(), b.end()}; }

Bytes damage(Bytes b) {
    static const char* kNasty[] = {"\"", "<", ">", "&#x110000;", "&#0;", "\xff\xfe", "\xed\xa0\x80", "-1", "2147483648", "1e999", "NaN", "\r", "\0", "]]>", "<!DOCTYPE a [<!ENTITY b \"c\">]>", "((((((((", "XFD1048576", "{{{{", "[[[["};
    for (int n = 1 + int(rng() % 6); n--;) {
        if (b.empty()) b.push_back(1);
        std::size_t at = rng() % b.size(), len = std::min<std::size_t>(1 + rng() % 40, b.size() - at);
        switch (rng() % 7) {
            case 0: b[at] = std::uint8_t(rng()); break;
            case 1: b[at] ^= std::uint8_t(1u << (rng() % 8)); break;
            case 2: b.erase(b.begin() + long(at), b.begin() + long(at + len)); break;
            case 3: { Bytes c(b.begin() + long(at), b.begin() + long(at + len)); b.insert(b.begin() + long(rng() % (b.size() + 1)), c.begin(), c.end()); break; }
            case 4: { std::string s = kNasty[rng() % std::size(kNasty)]; b.insert(b.begin() + long(at), s.begin(), s.end()); break; }
            case 5: if (rng() % 4 == 0) b.resize(at); break;
            default: for (std::size_t k = at; k < at + len; ++k) if (b[k] >= '0' && b[k] <= '9') b[k] = std::uint8_t('0' + rng() % 10);
        }
    }
    return b;
}
void touch(const Loaded& l) {                      // whatever was read must lay out and be written again
    if (l.error != Err::ok) return;
    Report r;
    LayoutPtr p = Layout::of(l.document, false);
    if (p->pages()) pageImage(*p, 0, 0.25);
    writeNative(l.document);
    writeDocx(l.document, {}, r);
    writeHtml(l.document, {}, r);
    writeRtf(l.document, {}, r);
}
void damagePart(const Bytes& b, const std::function<void(const Bytes&)>& read) {       // a sound ZIP with one damaged part
    ZipReader r;
    r.open(b);
    ZipWriter w;
    auto names = r.names();
    std::size_t k = rng() % names.size(), i = 0;
    for (const auto& n : names) { std::string t = r.text(n); if (i++ == k) t = text(damage(bytes(t))); w.add(n, t); }
    read(w.finish());
}
}  // namespace

int main(int argc, char** argv) {
    double seconds = argc > 1 ? std::atof(argv[1]) : 1;
    unsigned seed = argc > 2 ? unsigned(std::atoi(argv[2])) : 1;
    rng.seed(seed);
    const Document d = sampleDocument();
    Report lost;
    const Bytes docx = writeDocx(d, {}, lost), native = writeNative(d);
    const std::string svg = R"~(<svg xmlns="http://www.w3.org/2000/svg" width="40" height="30"><rect width="9" height="9" fill="red"/><text x="1" y="9">a</text></svg>)~";
    auto openDocx = [](const Bytes& b) { Report r; touch(readDocx(b, {}, r)); };
    auto openNative = [](const Bytes& b) { touch(readNative(b)); };
    struct Target { const char* name; Bytes seed; std::function<void(const Bytes&)> run; bool whole = false; long count = 0; };
    std::vector<Target> targets{
        {"rtf", writeRtf(d, {}, lost), [](const Bytes& b) { Report r; touch(readRtf(b, {}, r)); }},
        {"html", writeHtml(d, {}, lost), [](const Bytes& b) { Report r; touch(readHtml(b, {}, r)); }},
        {"zip", docx, openDocx},
        {"docx", docx, [&](const Bytes& b) { damagePart(b, openDocx); }, true},
        {"native", native, [&](const Bytes& b) { damagePart(b, openNative); }, true},
        {"text", bytes("One\r\nTwo\t\xe6\x97\xa5"), [](const Bytes& b) { touch(readText(b, Format::unknown, {})); }},
        {"svg", bytes(svg), [](const Bytes& b) { makeAsset(b); }},
    };
    auto start = std::chrono::steady_clock::now();
    auto now = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    double worst = 0;
    const char* slow = "";
    while (now() < seconds) for (Target& t : targets) for (int i = 0; i < 4; ++i) {
        Bytes b = t.whole ? t.seed : damage(t.seed);
        { std::ofstream f("fuzz-last.bin", std::ios::binary); f.write(reinterpret_cast<const char*>(b.data()), long(b.size())); }
        double at = now();
        t.run(b);
        ++t.count;
        if (now() - at > worst) { worst = now() - at; slow = t.name; if (worst > 5) { std::printf("fuzz: %s took %.1f s\n", slow, worst); return 1; } }
    }
    std::remove("fuzz-last.bin");
    for (const Target& t : targets) std::printf("%s %ld  ", t.name, t.count);
    std::printf("\nfuzz: ok, seed %u, slowest %.0f ms (%s)\n", seed, worst * 1000, slow);
}
