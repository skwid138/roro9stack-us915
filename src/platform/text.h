#pragma once

#include <cctype>
#include <cstdlib>
#include <string>

namespace roro::text {

// The few string operations the console's commands use, on std::string, each as Arduino's String did
// it (the commands were written against those): -1 when not found, a substring clamped to the text,
// a number read as atol() reads it.
inline int indexOf(const std::string& s, char c) {
    size_t i = s.find(c);
    return i == std::string::npos ? -1 : static_cast<int>(i);
}
inline int lastIndexOf(const std::string& s, char c) {
    size_t i = s.rfind(c);
    return i == std::string::npos ? -1 : static_cast<int>(i);
}
// From `from` up to (not including) `to`, as String::substring: unsigned, so -1 (not found) is "to
// the end"; the two swapped if `to` is before `from`; both clamped to the text.
inline std::string sub(const std::string& s, unsigned from, unsigned to) {
    if (from > to) std::swap(from, to);
    size_t n = s.size();
    if (from >= n) return "";
    if (to > n) to = static_cast<unsigned>(n);
    return s.substr(from, to - from);
}
inline std::string sub(const std::string& s, unsigned from) { return sub(s, from, static_cast<unsigned>(s.size())); }
inline long toInt(const std::string& s) { return std::atol(s.c_str()); }
inline void trim(std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    s = s.substr(a, b - a);
}
inline long clamp(long v, long lo, long hi) { return v < lo ? lo : v > hi ? hi : v; }

}  // namespace roro::text
