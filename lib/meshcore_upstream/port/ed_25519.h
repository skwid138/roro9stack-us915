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

static inline void ed25519_sign(unsigned char* signature, const unsigned char* message, size_t message_len,
                                const unsigned char* public_key, const unsigned char* private_key) {
    if (sodium_init() < 0) return;
    uint8_t hash[64], r[32], k[32];
    crypto_hash_sha512_state h;

    // r = H(prefix || M) mod L, and R = rB.
    crypto_hash_sha512_init(&h);
    crypto_hash_sha512_update(&h, private_key + 32, 32);
    crypto_hash_sha512_update(&h, message, message_len);
    crypto_hash_sha512_final(&h, hash);
    meshcore_port::reduce(r, hash);
    crypto_scalarmult_ed25519_base_noclamp(signature, r);

    // k = H(R || A || M) mod L, and S = r + k a mod L.
    crypto_hash_sha512_init(&h);
    crypto_hash_sha512_update(&h, signature, 32);
    crypto_hash_sha512_update(&h, public_key, 32);
    crypto_hash_sha512_update(&h, message, message_len);
    crypto_hash_sha512_final(&h, hash);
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
