#pragma once

#include <cstdint>

namespace roro::meshcore {

// AES-128 (FIPS 197), one block at a time: decryption reads a MeshCore message, encryption is what
// upstream MeshCore's own code also asks for (lib/meshcore_upstream). Small and dependency-free, so
// the same code runs in the PC tests and on the device.
class Aes128 {
   public:
    Aes128() = default;  // no key yet: setKey before use
    explicit Aes128(const uint8_t key[16]) { setKey(key); }
    void setKey(const uint8_t key[16]);
    void encryptBlock(const uint8_t in[16], uint8_t out[16]) const;
    void decryptBlock(const uint8_t in[16], uint8_t out[16]) const;

   private:
    uint8_t roundKeys_[176] = {};
};

}  // namespace roro::meshcore
