// Regular expressions for Find (FND-2). The time is linear in the text whatever the pattern: all ways to match advance
// together, one character at a time (Thompson, Pike), and nothing is tried twice. So there are no references to groups
// inside a pattern and no look-around.
#pragma once
#include "core/Text.h"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wr {

class Regex {
public:
    // Syntax: . [] [^] | () (?:) * + ? {n,m} and lazy forms, ^ $ at paragraphs and line breaks, \b \B \d \w \s and their
    // opposites, \t \n \r \xHH \uHHHH \x{H...}. A dot is any character but the end of a line, a picture or a reference.
    static std::optional<Regex> compile(std::u16string_view pattern, bool matchCase, bool wholeWord = false);           // nothing: not a valid pattern
    struct Subject {                              // a text made ready: without soft hyphens, in both cases
        Subject(const std::u16string&, bool matchCase);
        std::u16string text, lower, upper;
        std::vector<std::int32_t> at;             // where each unit is in the source; one more for the end
    };
    struct Match { std::vector<Range> groups; };  // [0] all of it; {-1, -1}: did not take part
    std::optional<Match> find(const Subject&, std::int32_t from, bool allowEmpty = false) const;
    // $1 to $99, $0 and $& all of it, $$ a dollar, \n a new paragraph, \t a tab, \\ a backslash.
    static std::u16string expand(std::u16string_view with, const std::u16string& source, const Match&);

    struct Program;
private:
    std::shared_ptr<const Program> p_;
};

}  // namespace wr
