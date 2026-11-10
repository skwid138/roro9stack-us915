#pragma once

// rweather/Crypto's AES128, as upstream MeshCore calls it, on our own AES-128 (lib/meshcore).
// Output first, input second, as rweather has it.

#include <aes128.h>

#include <cstddef>
#include <cstdint>

class AES128 {
   public:
    bool setKey(const uint8_t* key, size_t len) {
        if (len != 16) return false;
        aes_.setKey(key);
        return true;
    }
    void encryptBlock(uint8_t* output, const uint8_t* input) { aes_.encryptBlock(input, output); }
    void decryptBlock(uint8_t* output, const uint8_t* input) { aes_.decryptBlock(input, output); }

   private:
    roro::meshcore::Aes128 aes_;
};
