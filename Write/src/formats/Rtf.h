// Shared by the RTF reader and writer: code pages and symbol fonts.
#pragma once
#include "Formats.h"
#include <map>
#include <string_view>

namespace wr::rtf {

int codePageOfCharset(int charset, int document);                // \fcharsetN; 2 (symbol) gives 42
bool leads(int codePage, std::uint8_t);           // the first byte of two
class Decoder {                                   // keeps the converters it opened
public:
    Decoder() = default;
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    ~Decoder();
    std::u16string decode(std::string_view bytes, int codePage);
    bool missing = false;                         // a code page was not there; its text was read as Western European
private:
    std::map<int, void*> open_;
};
char32_t symbolOf(const std::string& font, std::uint8_t code);  // what Symbol and Wingdings show for a code; 0: unknown
int westernByte(char16_t);                        // in code page 1252; -1: not there
inline constexpr const char* kGenerator = "4D Write";

}  // namespace wr::rtf
