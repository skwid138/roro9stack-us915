#pragma once

// orlp/ed25519's functions, which upstream MeshCore makes and uses its keys with, on libsodium
// (ADR 0011). The private key keeps orlp's form, so keys move between this device and upstream's
// nodes unchanged: 64 bytes, SHA-512 of the seed with its first half clamped, the scalar a, then the
// prefix used to make each signature's nonce. libsodium signs from the seed instead, so signing is
// built here from its lower-level operations, as RFC 8032 section 5.1.6 describes it.
//
// Functions are static inline: libssh links its own ed25519 under other names, and nothing here
// should become a symbol of its own.

#include <sodium.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

namespace meshcore_port {

inline void clamp(uint8_t a[32]) {
    a[0] &= 248;
    a[31] &= 63;
    a[31] |= 64;
}

// x mod L, from a 64-byte hash.
inline void reduce(uint8_t out[32], const uint8_t hash[64]) {
    uint8_t wide[64];
    std::memcpy(wide, hash, 64);
    crypto_core_ed25519_scalar_reduce(out, wide);
}

}  // namespace meshcore_port

static inline void ed25519_derive_pub(unsigned char* public_key, const unsigned char* private_key) {
    if (sodium_init() < 0) return;
    crypto_scalarmult_ed25519_base_noclamp(public_key, private_key);
}

static inline void ed25519_create_keypair(unsigned char* public_key, unsigned char* private_key,
                                          const unsigned char* seed) {
    if (sodium_init() < 0) return;
    crypto_hash_sha512(private_key, seed, 32);
    meshcore_port::clamp(private_key);
    ed25519_derive_pub(public_key, private_key);
}

// Hashed in one go, never with crypto_hash_sha512_state: the firmware links two libsodiums, and
// ESP-IDF's, whose SHA-512 is mbedTLS's, keeps a larger state than the header declares. A state on
// this stack was overrun (M5 step 3: "stack smashing protect failure" making the first advert).
static inline bool ed25519_sign_hash(uint8_t out[64], const uint8_t* a, const uint8_t* b, const unsigned char* message,
                                     size_t message_len) {
    size_t len = (b ? 64 : 32) + message_len;
    uint8_t* buf = new (std::nothrow) uint8_t[len];
    if (!buf) return false;
    std::memcpy(buf, a, 32);
    if (b) std::memcpy(buf + 32, b, 32);
    std::memcpy(buf + (b ? 64 : 32), message, message_len);
    crypto_hash_sha512(out, buf, len);
    sodium_memzero(buf, len);  // the private key's prefix was in it
    delete[] buf;
    return true;
}

static inline void ed25519_sign(unsigned char* signature, const unsigned char* message, size_t message_len,
                                const unsigned char* public_key, const unsigned char* private_key) {
    if (sodium_init() < 0) return;
    uint8_t hash[64], r[32], k[32];

    // r = H(prefix || M) mod L, and R = rB.
    if (!ed25519_sign_hash(hash, private_key + 32, nullptr, message, message_len)) return;
    meshcore_port::reduce(r, hash);
    crypto_scalarmult_ed25519_base_noclamp(signature, r);

    // k = H(R || A || M) mod L, and S = r + k a mod L.
    if (!ed25519_sign_hash(hash, signature, public_key, message, message_len)) return;
    meshcore_port::reduce(k, hash);
    uint8_t ka[32];
    crypto_core_ed25519_scalar_mul(ka, k, private_key);
    crypto_core_ed25519_scalar_add(signature + 32, r, ka);
    sodium_memzero(r, sizeof r);
    sodium_memzero(hash, sizeof hash);
}

static inline int ed25519_verify(const unsigned char* signature, const unsigned char* message, size_t message_len,
                                 const unsigned char* public_key) {
    return sodium_init() >= 0 &&
           crypto_sign_ed25519_verify_detached(signature, message, message_len, public_key) == 0;
}

// X25519 between our scalar and the other side's Ed25519 key, moved to Curve25519, as orlp does it.
// A key libsodium refuses to convert (small order, not on the curve) gives an all-zero secret, which
// upstream's checks already treat as unusable.
static inline void ed25519_key_exchange(unsigned char* shared_secret, const unsigned char* public_key,
                                        const unsigned char* private_key) {
    std::memset(shared_secret, 0, 32);
    if (sodium_init() < 0) return;
    uint8_t x_pub[32], e[32];
    if (crypto_sign_ed25519_pk_to_curve25519(x_pub, public_key) != 0) return;
    std::memcpy(e, private_key, 32);
    meshcore_port::clamp(e);
    if (crypto_scalarmult_curve25519(shared_secret, e, x_pub) != 0) std::memset(shared_secret, 0, 32);
    sodium_memzero(e, sizeof e);
}
