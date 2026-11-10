#pragma once

// densaugeo/base64's decode_base64, which upstream MeshCore reads a channel's secret with.
// Returns the number of bytes written; stops at '=' or the first character that isn't base64.

#include <cstddef>
#include <cstdint>

static inline unsigned int decode_base64(const unsigned char* input, unsigned int input_length, unsigned char* output) {
    auto value = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    uint32_t bits = 0;
    int count = 0;
    unsigned int out = 0;
    for (unsigned int i = 0; i < input_length; ++i) {
        int v = value(input[i]);
        if (v < 0) break;
        bits = bits << 6 | static_cast<uint32_t>(v);
        count += 6;
        if (count >= 8) {
            count -= 8;
            output[out++] = static_cast<unsigned char>(bits >> count);
        }
    }
    return out;
}
