#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace roro::meshcore {

// A Node's public key (Ed25519, 32 bytes): what names it on the mesh, in the companion app's frames and in
// the card's files, the same 32 bytes in all of them. A value, compared whole, so no caller counts bytes
// (the review of 2026-11-24, S7). Upstream's own structs keep theirs as bytes: fromBytes() and data() cross over.
struct PublicKey {
    static constexpr size_t kSize = 32;
    uint8_t bytes[kSize] = {};

    static PublicKey fromBytes(const uint8_t* data);  // kSize bytes
    // 64 hex digits, either case; false, and `out` as it was, for anything else.
    static bool fromHex(const std::string& hex, PublicKey& out);

    const uint8_t* data() const { return bytes; }
    uint8_t operator[](size_t i) const { return bytes[i]; }
    bool operator==(const PublicKey& other) const = default;
    // Its first `len` bytes are `prefix`'s: how upstream and the protocol name a Node in short.
    bool startsWith(const uint8_t* prefix, size_t len) const;
    // The first `len` bytes in lower-case hex (all of them by default): 8 bytes name a room's password, 4 a
    // conversation's file.
    std::string hex(size_t len = kSize) const;
};

}  // namespace roro::meshcore
