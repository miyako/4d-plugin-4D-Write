#include "Xml.h"
#include "core/Text.h"
#include <cstdlib>

namespace wr {

static bool space(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
static std::string decode(std::string_view s) {
    if (s.find('&') == std::string_view::npos) return std::string(s);
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        std::size_t e = s[i] == '&' ? s.find(';', i) : std::string_view::npos;
        if (e == std::string_view::npos || e - i > 12) { o += s[i]; continue; }
        std::string_view n = s.substr(i + 1, e - i - 1);
        if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "amp") o += '&'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\'';
        else if (n.size() > 1 && n[0] == '#') { unsigned long c = n[1] == 'x' ? std::strtoul(std::string(n.substr(2)).c_str(), nullptr, 16) : std::strtoul(std::string(n.substr(1)).c_str(), nullptr, 10); appendUtf8(o, c > 0x10FFFF || (c >= 0xD800 && c < 0xE000) || !c ? 0xFFFD : std::uint32_t(c)); }
        else { o += s[i]; continue; }
        i = e;
    }
    return o;
}
XmlReader::Event XmlReader::next() {
    if (closing_) { closing_ = false; --depth_; return Event::close; }
    text_.clear();
    for (;;) {
        if (i_ >= s_.size()) return depth_ ? Event::error : Event::end;
        if (s_[i_] != '<') {
            std::size_t e = s_.find('<', i_);
            if (e == std::string_view::npos) e = s_.size();
            text_ = decode(s_.substr(i_, e - i_));
            i_ = e;
            if (depth_) return Event::text;
            continue;
        }
        if (s_.compare(i_, 4, "<!--") == 0) { std::size_t e = s_.find("-->", i_ + 4); if (e == std::string_view::npos) return Event::error; i_ = e + 3; continue; }
        if (s_.compare(i_, 9, "<![CDATA[") == 0) { std::size_t e = s_.find("]]>", i_ + 9); if (e == std::string_view::npos) return Event::error; text_ = s_.substr(i_ + 9, e - i_ - 9); i_ = e + 3; return Event::text; }
        if (s_.compare(i_, 2, "<?") == 0) { std::size_t e = s_.find("?>", i_); if (e == std::string_view::npos) return Event::error; i_ = e + 2; continue; }
        if (s_.compare(i_, 2, "<!") == 0) return Event::error;                       // a DTD
        bool close = i_ + 1 < s_.size() && s_[i_ + 1] == '/';
        std::size_t k = i_ + 1 + close, from = k;
        while (k < s_.size() && !space(s_[k]) && s_[k] != '>' && s_[k] != '/') ++k;
        std::string_view n = s_.substr(from, k - from);
        if (std::size_t c = n.find(':'); c != std::string_view::npos) n = n.substr(c + 1);
        name_ = n;
        if (n.empty()) return Event::error;
        if (close) {
            k = s_.find('>', k);
            if (k == std::string_view::npos || !depth_) return Event::error;
            i_ = k + 1;
            --depth_;
            return Event::close;
        }
        attributes_.clear();
        for (;;) {
            while (k < s_.size() && space(s_[k])) ++k;
            if (k >= s_.size()) return Event::error;
            if (s_[k] == '>') { ++k; break; }
            if (s_[k] == '/') { if (k + 1 >= s_.size() || s_[k + 1] != '>') return Event::error; k += 2; closing_ = true; break; }
            std::size_t a = k;
            while (k < s_.size() && s_[k] != '=' && !space(s_[k]) && s_[k] != '>') ++k;
            std::string_view key = s_.substr(a, k - a);
            while (k < s_.size() && space(s_[k])) ++k;
            if (k >= s_.size() || s_[k] != '=') return Event::error;
            ++k;
            while (k < s_.size() && space(s_[k])) ++k;
            if (k >= s_.size() || (s_[k] != '"' && s_[k] != '\'')) return Event::error;
            std::size_t e = s_.find(s_[k], k + 1);
            if (e == std::string_view::npos) return Event::error;
            attributes_.push_back({std::string(key), decode(s_.substr(k + 1, e - k - 1))});
            k = e + 1;
        }
        i_ = k;
        if (++depth_ > 256) return Event::error;
        return Event::open;
    }
}
std::string XmlReader::attribute(std::string_view n, const char* other) const { for (const auto& a : attributes_) if (a.first == n) return a.second; return other; }
bool XmlReader::has(std::string_view n) const { for (const auto& a : attributes_) if (a.first == n) return true; return false; }
void XmlReader::skip() { int d = depth_ - 1; for (;;) { Event e = next(); if (e == Event::end || e == Event::error || (e == Event::close && depth_ == d)) return; } }
std::string XmlReader::content() { std::string t; int d = depth_ - 1; for (;;) { Event e = next(); if (e == Event::text) t += text_; if (e == Event::end || e == Event::error || (e == Event::close && depth_ == d)) return t; } }

std::string xmlEscape(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;";
        else if (c == '\r') o += "&#13;"; else if (c == '\n') o += "&#10;"; else if (c == '\t') o += "&#9;";
        else if (c < 32) continue;
        else if (c == 0xEF && s.compare(i, 2, "\xEF\xBF") == 0 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 2]) >= 0xBE) i += 2;    // U+FFFE, U+FFFF
        else o += char(c);
    }
    return o;
}

}  // namespace wr
