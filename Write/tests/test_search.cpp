// Regular expressions (FND-2), against std::regex too where both have the same rules.
#include "commands/Regex.h"
#include "core/Strings.h"
#include "host.h"
#include "test.h"
#include <chrono>
#include <random>
#include <regex>
using namespace wr;
namespace {
std::string found(const char* pattern, const char* text, bool matchCase = true, bool word = false, std::int32_t from = 0) {
    auto r = Regex::compile(toUtf16(pattern), matchCase, word);
    if (!r) return "bad";
    std::u16string t = toUtf16(text);
    auto m = r->find(Regex::Subject(t, matchCase), from);
    return m ? std::to_string(m->groups[0].first) + ":" + toUtf8(t.substr(std::size_t(m->groups[0].first), std::size_t(m->groups[0].length()))) : "none";
}
std::string replaced(const char* pattern, const char* with, const char* text, bool matchCase = true) {
    AreaPtr a = Registry::shared().create(true);
    std::string s;
    { std::lock_guard g(a->mutex); a->insertText(toUtf16(text)); a->select(0, 0); replaceText(*a, {toUtf16(pattern), toUtf16(with), false, matchCase, true, true}, true); s = toUtf8(a->flat().text({0, a->length()})); }
    Registry::shared().remove(a->id);
    return s;
}
}
TEST(regex_syntax) {
    CHECK_EQ(found("b+", "aabbbc"), std::string("2:bbb"));
    CHECK_EQ(found("b+?", "aabbbc"), std::string("2:b"));
    CHECK_EQ(found("a|ab", "ab"), std::string("0:a"));                                 // the first way counts, not the longest
    CHECK_EQ(found("(?:ab){2}", "xababab"), std::string("1:abab"));
    CHECK_EQ(found("a{2,}", "a aa aaa"), std::string("2:aa"));
    CHECK_EQ(found("a{x", "za{x"), std::string("1:a{x"));
    CHECK_EQ(found("[^a-c]+", "abcxyz"), std::string("3:xyz"));
    CHECK_EQ(found("[]a]+", "x]a"), std::string("1:]a"));
    CHECK_EQ(found("\\d{4}-\\d\\d", "on 2026-12-24"), std::string("3:2026-12"));
    CHECK_EQ(found("^b.*$", "abc\rbcd\rb"), std::string("4:bcd"));
    CHECK_EQ(found("\\bcat\\b", "concat cat"), std::string("7:cat"));
    CHECK_EQ(found("cat", "concat cat", true, true), std::string("7:cat"));
    CHECK_EQ(found("STRASSE|\\u00c9T\\u00c9", "un été", false), std::string("3:été"));
    CHECK_EQ(found("[A-Z]+", "abc", false), std::string("0:abc"));
    CHECK_EQ(found("a*", "bbaa"), std::string("2:aa"));                                // Find has nothing to select in an empty match
    CHECK_EQ(found("\\x{1F600}|.", "\xF0\x9F\x98\x80"), std::string("0:\xF0\x9F\x98\x80"));
    CHECK_EQ(found("第[０-９0-9]+条", "民法 第１２条"), std::string("3:第１２条"));
    CHECK_EQ(found("\\d+", "第１２条"), std::string("1:１２"));
    CHECK_EQ(found("co-?operate", "co\xC2\xADoperate"), std::string("0:co\xC2\xADoperate"));               // a soft hyphen is not there
    CHECK_EQ(found(".+", "\xEF\xBF\xBC" "ab"), std::string("1:ab"));                      // a picture is not a character
    for (const char* bad : {"(", ")", "a)", "[a", "*a", "a**", "\\", "\\q", "[z-a]", "a{3,2}", "\\x{110000}", "(?=a)", "\\1", "((a{1000}){1000}){9}"}) { if (found(bad, "a") != "bad") std::printf("  %s\n", bad); CHECK_EQ(found(bad, "a"), std::string("bad")); }
}
TEST(regex_replace) {
    CHECK_EQ(replaced("(\\w+), (\\w+)", "$2 $1", "Lovelace, Ada\rHopper, Grace"), std::string("Ada Lovelace\rGrace Hopper"));
    CHECK_EQ(replaced("^", "> ", "a\rb"), std::string("> a\r> b"));
    CHECK_EQ(replaced("x*", "-", "xa"), std::string("-a-"));
    CHECK_EQ(replaced(" *, *", "\\n", "a, b ,c"), std::string("a\rb\rc"));
    CHECK_EQ(replaced("\\n+", " ", "a\r\rb"), std::string("a b"));
    CHECK_EQ(replaced("a(b)?", "[$1$$$&$9]", "ab a"), std::string("[b$ab$9] [$a$9]"));
    CHECK_EQ(replaced("([a-z])\\w*", "$1", "One two", false), std::string("O t"));
}
TEST(regex_like_std) {
    std::mt19937 random(7);
    const char* pieces[] = {"a", "b", ".", "[ab]", "[^b]", "(a|b)", "(ab|a)", "(?:b|ab)", "a?", "b*", "a+", "b+?", "(a*)b", "a{1,2}", "\\b", "^", "$"};
    int same = 0;
    for (int i = 0; i < 4000; ++i) {
        std::string p, t;
        for (int k = 1 + int(random() % 5); k-- > 0;) { p += pieces[random() % std::size(pieces)]; if (random() % 9 == 0) p += "|"; }
        for (int k = int(random() % 10); k-- > 0;) t += "ab "[random() % 3];
        std::smatch m;
        std::regex e(p);
        bool have = std::regex_search(t, m, e);
        std::u16string u = toUtf16(t);
        auto r = Regex::compile(toUtf16(p), true);
        auto mine = r ? r->find(Regex::Subject(u, true), 0, true) : std::nullopt;
        bool ok = r && have == mine.has_value() && (!have || (mine->groups[0].first == m.position(0) && mine->groups[0].length() == m.length(0)));
        if (!ok && r && !have && mine && mine->groups[0].last == std::int32_t(t.size()) && p.find("\\b") != std::string::npos) ok = true;       // libc++ finds no \b at the end of a text
        if (!ok && r && have && t.empty() && p.find("\\b") != std::string::npos) ok = true;       // that of Microsoft finds \b in an empty text
        if (!ok) std::printf("  /%s/ on '%s'\n", p.c_str(), t.c_str());
        CHECK(ok);
        same += ok;
    }
    CHECK_EQ(same, 4000);
}
TEST(regex_time) {                                // what takes others for ever
    std::u16string t(100000, u'a');
    auto r = Regex::compile(u"(a*)*(a|aa)+b", true);
    CHECK(r.has_value());
    auto start = std::chrono::steady_clock::now();
    if (r) CHECK(!r->find(Regex::Subject(t, true), 0));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(20));
}
