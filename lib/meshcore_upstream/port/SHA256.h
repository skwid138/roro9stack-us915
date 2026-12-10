#pragma once

// rweather/Crypto's SHA256, as upstream MeshCore calls it, on our own SHA-256 (lib/ota). Only what
// upstream uses: hashing with a truncated result, and HMAC-SHA256 with a truncated result.

#include <roro_sha256.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

class SHA256 {
   public:
    void reset() { sha_ = roro::Sha256(); }
    void update(const void* data, size_t len) { sha_.update(static_cast<const uint8_t*>(data), len); }

    void finalize(void* hash, size_t len) {
        uint8_t full[32];
        sha_.finish(full);
        std::memcpy(hash, full, len < 32 ? len : 32);
    }

    void resetHMAC(const void* key, size_t keyLen) {
        uint8_t pad[64];
        padKey(key, keyLen, 0x36, pad);
        sha_ = roro::Sha256();
        sha_.update(pad, sizeof pad);
    }

    void finalizeHMAC(const void* key, size_t keyLen, void* hash, size_t hashLen) {
        uint8_t inner[32], pad[64];
        sha_.finish(inner);
        padKey(key, keyLen, 0x5c, pad);
        sha_ = roro::Sha256();
        sha_.update(pad, sizeof pad);
        sha_.update(inner, sizeof inner);
        finalize(hash, hashLen);
    }

   private:
    static void padKey(const void* key, size_t keyLen, uint8_t with, uint8_t out[64]) {
        uint8_t k[64] = {};
        if (keyLen > 64) {
            roro::Sha256::hash(static_cast<const uint8_t*>(key), keyLen, k);
        } else {
            std::memcpy(k, key, keyLen);
        }
        for (int i = 0; i < 64; ++i) out[i] = k[i] ^ with;
    }

    roro::Sha256 sha_;
};
