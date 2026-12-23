// Where words may be divided: Liang's method, with the patterns of resources/hyphenation.
// A file: lines with # are comments; "min 2 3" how many letters stay before and come after; "=ta-ble" an exception; the rest are patterns.
#include "Typography.h"
#include "core/Text.h"
#include <algorithm>
#include <mutex>

namespace wr {

namespace {
struct Patterns {
    std::unordered_map<std::u16string, std::vector<std::uint8_t>> values, exceptions;                      // before each letter, and after the last
    std::size_t before = 2, after = 3, longest = 0;
};
struct Data { const char* name; std::vector<std::string_view> parts; };
const std::vector<Data>& files() {
    static const std::vector<Data> all{
#include "HyphenData.inc"
    };
    return all;
}
Patterns read(const Data& d) {
    Patterns p;
    std::string all;
    for (std::string_view s : d.parts) all += s;
    for (std::size_t i = 0; i < all.size();) {
        std::size_t e = std::min(all.find('\n', i), all.size());
        std::string line = all.substr(i, e - i);
        i = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("min ", 0) == 0) { int a = 2, b = 3; if (std::sscanf(line.c_str() + 4, "%d %d", &a, &b) == 2) { p.before = std::size_t(std::max(1, a)); p.after = std::size_t(std::max(1, b)); } continue; }
        const bool exception = line[0] == '=';
        std::u16string key;
        std::vector<std::uint8_t> v{0};
        for (char16_t c : toUtf16(exception ? line.substr(1) : line)) {
            if (exception ? c == '-' : c >= '0' && c <= '9') v.back() = exception ? std::uint8_t(1) : std::uint8_t(c - '0');
            else { key += c; v.push_back(0); }
        }
        if (!exception) p.longest = std::max(p.longest, key.size());
        (exception ? p.exceptions : p.values)[key] = std::move(v);
    }
    return p;
}
const Patterns* patternsFor(const std::string& language) {
    static std::mutex lock;
    static std::unordered_map<std::string, std::unique_ptr<Patterns>> kept;
    std::lock_guard g(lock);
    auto i = kept.find(language);
    if (i == kept.end()) {
        const Data* best = nullptr;               // en-GB, else the first of en
        std::string head = language.substr(0, language.find('-'));
        for (const Data& d : files()) { if (language == d.name) { best = &d; break; } if (!best && head == std::string(d.name).substr(0, head.size() ? std::string(d.name).find('-') : 0)) best = &d; }
        i = kept.emplace(language, best ? std::make_unique<Patterns>(read(*best)) : nullptr).first;
    }
    return i->second.get();
}
}  // namespace

std::vector<std::int32_t> hyphenPoints(std::u16string_view word, const std::string& language) {
    std::vector<std::int32_t> at;
    const Patterns* p = word.size() > 100 ? nullptr : patternsFor(language);
    if (!p || word.size() < p->before + p->after) return at;
    std::vector<std::uint8_t> v(word.size() + 1, 0);
    if (auto e = p->exceptions.find(std::u16string(word)); e != p->exceptions.end()) v = e->second;
    else {
        const std::u16string w = u"." + std::u16string(word) + u".";
        std::vector<std::uint8_t> all(w.size() + 1, 0);
        for (std::size_t i = 0; i < w.size(); ++i) for (std::size_t n = 1; n <= p->longest && i + n <= w.size(); ++n)
            if (auto f = p->values.find(w.substr(i, n)); f != p->values.end()) for (std::size_t k = 0; k <= n; ++k) all[i + k] = std::max(all[i + k], f->second[k]);
        for (std::size_t i = 0; i <= word.size(); ++i) v[i] = all[i + 1];
    }
    for (std::size_t i = p->before; i + p->after <= word.size(); ++i) if (v[i] & 1) at.push_back(std::int32_t(i));
    return at;
}

}  // namespace wr
