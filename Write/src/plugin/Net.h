// Which addresses pictures of a document may be fetched from.
#pragma once
#include <string>

namespace wr::plugin {
// https on a host whose addresses are all public: not this computer, not the local network.
// The name is resolved again when the connection opens, so this is a filter, not a firewall.
bool publicUrl(const std::string& url);
bool publicAddress(const unsigned char* bytes, int size);       // 4 or 16 bytes, network order
}
