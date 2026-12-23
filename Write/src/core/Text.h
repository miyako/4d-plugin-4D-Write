// Unicode helpers and hashing.
#pragma once
#include "Types.h"
#include <string_view>

namespace wr {

void appendUtf8(std::string&, std::uint32_t codePoint);
bool validUtf8(std::string_view);
std::u16string toUtf16(std::string_view utf8);           // invalid bytes become U+FFFD
std::string toUtf8(std::u16string_view);                 // unpaired surrogates become U+FFFD
std::string lower(std::string_view);                     // ASCII and Latin-1, Greek, Cyrillic
bool sameName(std::string_view, std::string_view);       // case-insensitive
std::string trim(std::string_view);
std::string base64(const Bytes&);
bool fromBase64(std::string_view, Bytes& out);
std::string sha256(const Bytes&);                        // lower-case hexadecimal

}  // namespace wr
