// Style sheets for the HTML reader: rules, selectors and values. Input is hostile: work is counted, nothing recurses on it.
#pragma once
#include "core/Types.h"
#include <map>
#include <string_view>
#include <unordered_map>

struct lxb_dom_node;

namespace wr::html {

struct Declaration { std::string name, value, low; bool important = false; };        // low: the value in lower case
std::vector<Declaration> declarations(std::string_view body);
std::vector<std::string> words(std::string_view value, char separator = ' ');        // outside quotes and parentheses
std::string unquoted(std::string_view);           // a string or an identifier, escapes resolved
std::string_view attribute(const lxb_dom_node*, const char* name, bool* has = nullptr);
std::string_view tagOf(const lxb_dom_node*);      // lower case; "" when it is not an element

struct Units { double em = 12, root = 12, percent = 0; };        // points; percent: what 100% is
bool number(std::string_view, double& out, std::string_view* unit = nullptr);
bool length(std::string_view, const Units&, double& points);
struct Color { std::int32_t rgb = -1; double alpha = 1; bool current = false; };     // rgb -1: automatic
bool color(std::string_view, Color&);

class Sheets {
public:
    enum Origin : std::uint64_t { agent, hints, author, inlined };
    void add(std::string_view css, Origin);
    struct Hit { std::uint64_t key; const Declaration* d; };
    static std::uint64_t key(Origin o, std::uint32_t weight, std::uint32_t order, bool important) { return std::uint64_t(important) << 62 | std::uint64_t(o) << 56 | std::uint64_t(std::min(weight, 0xFFFFFFu)) << 32 | order; }
    void match(const lxb_dom_node*, std::vector<Hit>&) const;    // in no order
    bool exhausted() const { return steps_ > 400'000'000; }      // rules times elements
    std::map<std::string, std::vector<Declaration>> pages, counters, lists;          // @page, @counter-style, @list of Word
    struct Named { std::string name; std::vector<Declaration> body; };
    std::vector<Named> named;                     // the rules of one class that carry the name of a document style
    std::vector<std::string> imports;
    std::int32_t link = -1, visited = -1;         // colours of the rules for "a"
    bool generated = false;                       // text made by ::before and ::after
private:
    struct Test { std::string name, value; char op = 0; };
    struct Part { char relation = 0; std::string tag, id; std::vector<std::string> classes; std::vector<Test> tests; bool link = false, first = false, last = false, root = false; };
    struct Rule { std::vector<Part> parts; std::shared_ptr<const std::vector<Declaration>> body; std::uint32_t weight = 0, order = 0; Origin origin = agent; };
    static bool parse(std::string_view selector, Rule&);
    bool fits(const Part&, const lxb_dom_node*) const;
    int fitsFrom(const Rule&, std::size_t part, const lxb_dom_node*) const;
    void block(std::string_view css, Origin, int depth);
    std::vector<Rule> rules_;
    std::unordered_map<std::string, std::vector<std::uint32_t>> by_;                 // "#id", ".class", "tag" or "*" of the last part
    mutable std::uint64_t steps_ = 0;
};

}  // namespace wr::html
