#pragma once

// The stand-in for Arduino's Stream: what upstream MeshCore (lib/meshcore_upstream) can read and write keys
// through (the firmware uses its buffer calls instead). A byte buffer, read from the front.

#include <cstddef>
#include <cstdint>
#include <string>

class Stream {
   public:
    virtual ~Stream() = default;

    size_t write(uint8_t b) { return write(&b, 1); }
    size_t write(const uint8_t* data, size_t len) {
        buffer.append(reinterpret_cast<const char*>(data), len);
        return len;
    }
    size_t readBytes(uint8_t* out, size_t len) {
        size_t n = 0;
        for (; n < len && pos_ < buffer.size(); ++n) out[n] = static_cast<uint8_t>(buffer[pos_++]);
        return n;
    }
    size_t print(char c) { return write(static_cast<uint8_t>(c)); }
    size_t print(const char* s) {
        size_t n = 0;
        while (*s) n += print(*s++);
        return n;
    }
    size_t println() { return print('\n'); }

    std::string buffer;

   private:
    size_t pos_ = 0;
};
