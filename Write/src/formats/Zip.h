// ZIP archives and the DEFLATE compression they use (APPNOTE 6.3, RFC 1951).
#pragma once
#include "core/Types.h"
#include <map>
#include <string_view>

namespace wr {

std::uint32_t crc32(const std::uint8_t*, std::size_t);
Bytes deflate(const std::uint8_t*, std::size_t);
bool inflate(const std::uint8_t*, std::size_t, std::size_t expected, Bytes& out);    // false: damaged, or longer than expected

struct ZipLimits { std::size_t entries = 10000, total = std::size_t(1) << 30; };
class ZipReader {
public:
    enum class Status { ok, damaged, encrypted, notZip };
    Status open(const Bytes&, ZipLimits = {});             // keeps a reference to the bytes
    bool has(const std::string& name) const { return entries_.count(name) != 0; }
    bool read(const std::string& name, Bytes& out) const;
    std::string text(const std::string& name) const;       // "" when it is missing
    std::vector<std::string> names() const;
private:
    struct Entry { std::size_t at, packed, size; std::uint32_t crc; int method; };
    const Bytes* bytes_ = nullptr;
    std::map<std::string, Entry> entries_;
};
class ZipWriter {
public:
    void add(const std::string& name, std::string_view text) { add(name, reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), true); }
    void add(const std::string& name, const std::uint8_t*, std::size_t, bool compress);
    Bytes finish();
private:
    struct Entry { std::string name; std::uint32_t at, packed, size, crc; std::uint16_t method; };
    Bytes out_;
    std::vector<Entry> entries_;
};

}  // namespace wr
