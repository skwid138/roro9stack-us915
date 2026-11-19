#include "console_lines.h"

namespace roro::debug {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

// As Arduino's String::trim leaves it, which is what runCommand runs.
std::string trimmed(const std::string& line) {
    size_t from = 0, to = line.size();
    while (from < to && isSpace(line[from])) from++;
    while (to > from && isSpace(line[to - 1])) to--;
    return line.substr(from, to - from);
}

bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// Where the secret starts in a trimmed line, or npos when there is none.
size_t secretAt(const std::string& l) {
    static const char kToken[] = "debug token ";
    static const char kImport[] = "mesh key import ";
    static const char kLogin[] = "mesh login ";
    static const char kChannel[] = "mesh channel add ";
    static const char kWifi[] = "wifi add ";
    if (startsWith(l, kToken)) return l == "debug token new" ? std::string::npos : sizeof kToken - 1;
    if (startsWith(l, kImport)) return sizeof kImport - 1;
    if (startsWith(l, kLogin)) {
        size_t space = l.find(' ', sizeof kLogin - 1);  // after <who>, as runCommand reads it
        return space == std::string::npos ? std::string::npos : space + 1;
    }
    if (startsWith(l, kChannel) || startsWith(l, kWifi)) {
        size_t tab = l.find('\t');
        return tab == std::string::npos ? std::string::npos : tab + 1;
    }
    return std::string::npos;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

bool carriesSecret(const std::string& line) { return secretAt(trimmed(line)) != std::string::npos; }

std::string withoutSecret(const std::string& line) {
    std::string l = trimmed(line);
    size_t at = secretAt(l);
    if (at == std::string::npos) return line;
    std::string shown = l.substr(0, at);
    if (!shown.empty() && shown.back() == '\t') shown.back() = ' ';  // a tab doesn't read on a screen
    return shown + "...";
}

bool parseHexBytes(const std::string& hex, uint8_t* out, size_t max, size_t& n) {
    n = 0;
    if (hex.empty() || hex.size() % 2 != 0 || hex.size() / 2 > max) return false;
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = hexDigit(hex[i]), lo = hexDigit(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            n = 0;
            return false;
        }
        out[n++] = static_cast<uint8_t>(hi << 4 | lo);
    }
    return true;
}

}  // namespace roro::debug
