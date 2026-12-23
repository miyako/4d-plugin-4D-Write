#include "Net.h"
#include <cstring>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace wr::plugin {

bool publicAddress(const unsigned char* a, int size) {
    if (size == 4) {
        if (a[0] == 0 || a[0] == 10 || a[0] == 127 || a[0] >= 224) return false;
        if (a[0] == 100 && (a[1] & 0xC0) == 64) return false;                    // carrier-grade NAT
        if (a[0] == 169 && a[1] == 254) return false;
        if (a[0] == 172 && (a[1] & 0xF0) == 16) return false;
        if (a[0] == 192 && (a[1] == 168 || (a[1] == 0 && a[2] == 0))) return false;
        if (a[0] == 198 && (a[1] & 0xFE) == 18) return false;
        return true;
    }
    if (size != 16) return false;
    static const unsigned char mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF}, nat64[12] = {0, 0x64, 0xFF, 0x9B};
    if (!std::memcmp(a, mapped, 12) || !std::memcmp(a, nat64, 12)) return publicAddress(a + 12, 4);
    if (a[0] == 0x20 && a[1] == 0x02) return publicAddress(a + 2, 4);            // 6to4
    return (a[0] & 0xE0) == 0x20;                                                // global unicast only
}
bool publicUrl(const std::string& url) {
    if (url.size() < 9) return false;
    std::string scheme = url.substr(0, 8);
    for (char& c : scheme) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    if (scheme != "https://") return false;
    std::string host = url.substr(8, url.find_first_of("/?#\\", 8) - 8);
    if (host.empty() || host.find('@') != std::string::npos) return false;
    if (host[0] == '[') { auto close = host.find(']'); if (close == std::string::npos) return false; host = host.substr(1, close - 1); }
    else if (auto colon = host.find(':'); colon != std::string::npos) host.resize(colon);
#if defined(_WIN32)
    static const bool ready = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    if (!ready) return false;
#endif
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (host.empty() || getaddrinfo(host.c_str(), "443", &hints, &list) != 0 || !list) return false;
    bool ok = true;
    for (addrinfo* i = list; i; i = i->ai_next) {
        if (i->ai_family == AF_INET) ok = ok && publicAddress(reinterpret_cast<const unsigned char*>(&reinterpret_cast<sockaddr_in*>(i->ai_addr)->sin_addr), 4);
        else if (i->ai_family == AF_INET6) ok = ok && publicAddress(reinterpret_cast<const unsigned char*>(&reinterpret_cast<sockaddr_in6*>(i->ai_addr)->sin6_addr), 16);
    }
    freeaddrinfo(list);
    return ok;
}

}  // namespace wr::plugin
