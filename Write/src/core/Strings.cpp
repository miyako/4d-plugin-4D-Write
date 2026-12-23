#include "Strings.h"
#include "Json.h"
#include <map>

namespace wr {
namespace {
const char* const kData[] = {
#include "StringsData.inc"
};
using Table = std::map<std::string, std::string, std::less<>>;
const std::vector<Table>& tables() {
    static const auto t = [] {
        std::vector<Table> v;
        for (const char* text : kData) {
            json::Value j;
            json::parse(text, j);
            Table m;
            for (const auto& [k, x] : j.members()) m[k] = x.string();
            v.push_back(std::move(m));
        }
        return v;
    }();
    return t;
}
std::size_t indexOf(const std::string& language) {
    for (std::size_t i = 0; i < languages().size(); ++i) if (language.compare(0, 2, languages()[i]) == 0) return i;
    return 0;
}
}  // namespace
const std::vector<std::string>& languages() { static const std::vector<std::string> l{"en", "ja", "fr", "de", "es"}; return l; }
const char* tr(const std::string& language, const char* key) {
    const auto& t = tables();
    const auto& m = t[indexOf(language)];
    if (auto i = m.find(key); i != m.end()) return i->second.c_str();
    if (auto i = t[0].find(key); i != t[0].end()) return i->second.c_str();
    return key;
}
std::vector<std::string> untranslated(const std::string& language) {
    std::vector<std::string> v;
    const auto& t = tables();
    const auto& m = t[indexOf(language)];
    for (const auto& k : t[0]) if (!m.count(k.first)) v.push_back(k.first);
    for (const auto& k : m) if (!t[0].count(k.first)) v.push_back("+" + k.first);
    return v;
}
}  // namespace wr
