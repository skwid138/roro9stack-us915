#include "repeater_pages.h"

#include <cstdio>

#include "cayenne_lpp.h"

namespace roro::rpt {

bool traceRoute(const uint8_t* path, uint8_t encodedLen, const uint8_t* repeaterKey, std::vector<uint8_t>& hashes,
                uint8_t& flags) {
    hashes.clear();
    size_t count = 0, size = 1;
    if (encodedLen != 0xFF) {  // none known: the repeater is taken for a neighbour
        count = encodedLen & 63;
        size = static_cast<size_t>(encodedLen >> 6) + 1;
    }
    // A trace's hashes are 1, 2 or 4 bytes (1 << flags); a route's 1, 2 or 3. Two bytes of a 3-byte hash are
    // still that node's key's start, which is what a repeater on the way compares.
    size_t each = size >= 2 ? 2 : 1;
    flags = each == 2 ? 1 : 0;
    if ((2 * count + 1) * each > 64) return false;
    for (size_t i = 0; i < count; i++) hashes.insert(hashes.end(), path + i * size, path + i * size + each);
    hashes.insert(hashes.end(), repeaterKey, repeaterKey + each);
    for (size_t i = count; i-- > 0;) hashes.insert(hashes.end(), path + i * size, path + i * size + each);
    return true;
}

std::vector<std::string> traceLines(const uint8_t* hashes, size_t hashLen, uint8_t flags, const int8_t* snrs,
                                    size_t snrCount, float lastSnr) {
    std::vector<std::string> out;
    size_t each = size_t{1} << (flags & 3);
    size_t hops = hashLen / each;
    out.push_back(std::to_string(hops) + (hops == 1 ? " hop, out and back" : " hops, out and back"));
    for (size_t i = 0; i < hops; i++) {
        std::string line = std::to_string(i + 1) + ". " + toHex(hashes + i * each, each) + " heard it at ";
        line += i < snrCount ? formatSnr(snrs[i]) : std::string("?");
        out.push_back(line);
    }
    out.push_back("This device heard it back at " + formatSnr(static_cast<int>(lastSnr * 4)));
    return out;
}

std::vector<std::string> telemetryLines(const uint8_t* lpp, size_t len) {
    while (len && lpp[len - 1] == 0) len--;  // the cipher's padding: no record ends in a zero type
    std::vector<std::string> out;
    std::vector<companion::LppRecord> records;
    bool whole = companion::decodeLpp(lpp, len, records);
    char buf[64];
    for (const companion::LppRecord& r : records) {
        bool self = r.channel == companion::kLppChannelSelf;
        std::string ch = " (channel " + std::to_string(r.channel) + ")";
        if (r.type == companion::kLppVoltage) {
            std::snprintf(buf, sizeof buf, "%.2f V", r.value);
            out.push_back((self ? std::string("Battery") : "Voltage" + ch) + ": " + buf);
        } else if (r.type == companion::kLppTemperature) {
            std::snprintf(buf, sizeof buf, "%.1f C", r.value);
            out.push_back((self ? std::string("Chip temperature") : "Temperature" + ch) + ": " + buf);
        } else if (r.type == companion::kLppGps) {
            std::snprintf(buf, sizeof buf, "%.4f, %.4f", r.latitude, r.longitude);
            out.push_back("Position" + (self ? std::string() : ch) + ": " + buf);
        }
    }
    if (!whole) out.push_back("Other sensors: not read here");
    if (out.empty()) out.push_back("Nothing in the answer");
    return out;
}

std::vector<std::string> neighbourLines(const Neighbours& n) {
    std::vector<std::string> out;
    out.push_back(std::to_string(n.list.size()) + " of " + std::to_string(n.total) + " heard directly");
    for (const Neighbour& e : n.list) out.push_back(e.key() + "  " + e.snr() + "  " + e.heard());
    return out;
}

std::vector<std::string> accessLines(const std::vector<AccessEntry>& list, const std::string& ownKeyHex) {
    std::vector<std::string> out;
    out.push_back(std::to_string(list.size()) + (list.size() == 1 ? " node" : " nodes") + ", guests left out");
    for (const AccessEntry& e : list) {
        std::string key = e.key();
        out.push_back(key + "  " + e.roleName() + (ownKeyHex.starts_with(key) ? "  (this device)" : ""));
    }
    return out;
}

std::vector<std::string> ownerLines(const OwnerInfo& o) {
    std::vector<std::string> out{"Firmware: " + o.firmware, "Name: " + o.name, "Owner:"};
    if (o.owner.empty()) out.push_back("  (none)");
    size_t at = 0;
    while (!o.owner.empty() && at <= o.owner.size()) {
        size_t end = o.owner.find('\n', at);
        if (end == std::string::npos) end = o.owner.size();
        out.push_back("  " + o.owner.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

std::vector<std::string> replyLines(const std::string& reply) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= reply.size()) {
        size_t end = reply.find('\n', start);
        if (end == std::string::npos) end = reply.size();
        std::string line = reply.substr(start, end - start);
        std::erase(line, '\r');
        if (line.find_first_not_of(' ') != std::string::npos) out.push_back(std::move(line));
        start = end + 1;
    }
    return out;
}

std::string rowSummary(const std::string& reply) {
    std::vector<std::string> lines = replyLines(reply);
    if (lines.size() <= 1) return lines.empty() ? std::string() : lines[0];
    return std::to_string(lines.size()) + " lines, i";
}

}  // namespace roro::rpt
