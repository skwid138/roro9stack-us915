#include "meshcore_key.h"

#include <algorithm>
#include <cstring>

namespace roro::meshcore {

namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

PublicKey PublicKey::fromBytes(const uint8_t* data) {
    PublicKey k;
    std::memcpy(k.bytes, data, kSize);
    return k;
}

bool PublicKey::fromHex(const std::string& hex, PublicKey& out) {
    if (hex.size() != 2 * kSize) return false;
    PublicKey k;
    for (size_t i = 0; i < kSize; ++i) {
        int hi = hexValue(hex[2 * i]), lo = hexValue(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        k.bytes[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    out = k;
    return true;
}

bool PublicKey::startsWith(const uint8_t* prefix, size_t len) const {
    return len <= kSize && std::memcmp(bytes, prefix, len) == 0;
}

std::string PublicKey::hex(size_t len) const {
    static const char* digits = "0123456789abcdef";
    std::string out;
    len = std::min(len, kSize);
    out.reserve(2 * len);
    for (size_t i = 0; i < len; ++i) {
        out += digits[bytes[i] >> 4];
        out += digits[bytes[i] & 15];
    }
    return out;
}

}  // namespace roro::meshcore
