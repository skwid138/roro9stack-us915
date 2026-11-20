#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace roro {

// Where text goes: the console, a reply being collected, a file. What Arduino's Print was to this code,
// with only what it uses: write, print, println and printf.
class Out {
   public:
    virtual ~Out() = default;
    virtual size_t write(const uint8_t* data, size_t len) = 0;
    size_t write(uint8_t c) { return write(&c, 1); }

    size_t print(const char* s) { return write(reinterpret_cast<const uint8_t*>(s), std::char_traits<char>::length(s)); }
    size_t print(const std::string& s) { return write(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }
    size_t print(char c) { return write(static_cast<uint8_t>(c)); }
    size_t print(long n) { return printf("%ld", n); }
    size_t print(unsigned long n) { return printf("%lu", n); }
    size_t print(int n) { return print(static_cast<long>(n)); }
    size_t print(unsigned n) { return print(static_cast<unsigned long>(n)); }

    size_t println() { return print("\r\n"); }
    template <typename T>
    size_t println(const T& value) {
        size_t n = print(value);
        return n + println();
    }

    size_t printf(const char* format, ...) __attribute__((format(printf, 2, 3))) {
        va_list args;
        va_start(args, format);
        size_t n = vprintf(format, args);
        va_end(args);
        return n;
    }
    size_t vprintf(const char* format, va_list args) {
        char small[128];
        va_list copy;
        va_copy(copy, args);
        int len = vsnprintf(small, sizeof small, format, copy);
        va_end(copy);
        if (len < 0) return 0;
        if (static_cast<size_t>(len) < sizeof small) return write(reinterpret_cast<const uint8_t*>(small), len);
        std::string big(static_cast<size_t>(len) + 1, '\0');
        vsnprintf(big.data(), big.size(), format, args);
        return write(reinterpret_cast<const uint8_t*>(big.data()), len);
    }
};

}  // namespace roro
