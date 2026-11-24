#include "tls_blocklist.h"

#include <cctype>

namespace roro::net {

namespace {
// Scanned 2026-11-20: each sends its handshake in 512-byte records.
const char* const kBlocked[] = {
    "eridu.eu.org",
    "jeffrey.cam",
    "koremoon.duckdns.org",
};
}  // namespace

bool tlsBlocked(const std::string& host) {
    std::string name;
    name.reserve(host.size());
    for (char c : host) name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!name.empty() && name.back() == '.') name.pop_back();
    for (const char* blocked : kBlocked)
        if (name == blocked) return true;
    return false;
}

std::string tlsBlockedReason(const std::string& host) {
    return host + " is blocked: it sends its TLS handshake in pieces this device can't put together";
}

}  // namespace roro::net
