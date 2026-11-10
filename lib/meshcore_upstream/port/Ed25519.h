#pragma once

// rweather/Crypto's Ed25519::verify, which upstream MeshCore verifies with, on libsodium.
// libsodium is stricter: it refuses non-canonical signatures and small-order keys, which no honest
// node sends.

#include <sodium.h>

#include <cstddef>
#include <cstdint>

class Ed25519 {
   public:
    static bool verify(const uint8_t* signature, const uint8_t* publicKey, const void* message, size_t len) {
        return sodium_init() >= 0 &&
               crypto_sign_ed25519_verify_detached(signature, static_cast<const unsigned char*>(message), len,
                                                   publicKey) == 0;
    }
};
