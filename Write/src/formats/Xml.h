// A small XML reader for OOXML parts: elements, attributes and text. No DTD, so no entity expansion.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wr {

class XmlReader {
public:
    enum class Event { open, close, text, end, error };
    explicit XmlReader(std::string_view text) : s_(text) {}
    Event next();                                 // <a/> gives open, then close
    const std::string& name() const { return name_; }      // without its prefix
    const std::string& text() const { return text_; }
    std::string attribute(std::string_view name, const char* other = "") const;    // without prefix; "r:id" is asked for with its prefix
    bool has(std::string_view name) const;
    int depth() const { return depth_; }
    void skip();                                  // to the end of the element that was just opened
    std::string content();                        // the text inside it, elements left out
private:
    std::string_view s_;
    std::size_t i_ = 0;
    int depth_ = 0;
    bool closing_ = false;
    std::string name_, text_;
    std::vector<std::pair<std::string, std::string>> attributes_;
};
std::string xmlEscape(std::string_view);          // for text and attributes; control characters that XML refuses are left out

}  // namespace wr
