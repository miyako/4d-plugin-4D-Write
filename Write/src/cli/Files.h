// UTF-8 paths, standard streams and atomic writes.
#pragma once
#include "../core/Types.h"
#include <filesystem>

namespace wr::cli {
std::filesystem::path pathOf(const std::string& utf8);
Result<Bytes> readFile(const std::string& path);          // "-": standard input
Err writeFile(const std::string& path, const Bytes&);     // "-": standard output; otherwise atomic
bool inside(const std::filesystem::path& root, const std::filesystem::path& file);
void binaryStreams();
}
