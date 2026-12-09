#include "repeater_answers.h"

#include <cstdio>
#include <cstring>

namespace roro::rpt {

namespace {

// Little-endian, as the repeater's structs are laid out (no padding).
uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
int16_t i16(const uint8_t* p) { return static_cast<int16_t>(u16(p)); }
uint32_t u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

std::string dbm(int v) { return std::to_string(v) + " dBm"; }

}  // namespace

std::string formatDuration(uint32_t s) {
    char buf[24];
    if (s < 60) std::snprintf(buf, sizeof buf, "%lus", static_cast<unsigned long>(s));
    else if (s < 3600) std::snprintf(buf, sizeof buf, "%lum %02lus", static_cast<unsigned long>(s / 60), static_cast<unsigned long>(s % 60));
    else if (s < 86400)
        std::snprintf(buf, sizeof buf, "%luh %02lum", static_cast<unsigned long>(s / 3600), static_cast<unsigned long>(s / 60 % 60));
    else std::snprintf(buf, sizeof buf, "%lud %02luh", static_cast<unsigned long>(s / 86400), static_cast<unsigned long>(s / 3600 % 24));
    return buf;
}

std::string formatSnr(int snrX4) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.2f dB", snrX4 / 4.0);
    return buf;
}

std::string toHex(const uint8_t* bytes, size_t len) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < len; i++) {
        out += kDigits[bytes[i] >> 4];
        out += kDigits[bytes[i] & 15];
    }
    return out;
}

std::string Stats::battery() const {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%u.%02u V", battMilliVolts / 1000u, battMilliVolts % 1000u / 10u);
    return buf;
}

std::string Stats::uptime() const { return formatDuration(upTimeSecs); }

std::string Stats::airtime() const {
    std::string s = formatDuration(airTimeSecs);
    if (upTimeSecs) {
        char buf[16];
        std::snprintf(buf, sizeof buf, " (%.1f%%)", 100.0 * airTimeSecs / upTimeSecs);
        s += buf;
    }
    return s;
}

std::string Stats::rxAirtime() const { return hasRx ? formatDuration(rxAirTimeSecs) : ""; }
std::string Stats::noise() const { return dbm(noiseFloor); }
std::string Stats::rssi() const { return dbm(lastRssi); }
std::string Stats::snr() const { return formatSnr(lastSnrX4); }

std::string Stats::errors() const {
    static const struct {
        uint16_t bit;
        const char* name;
    } kFlags[] = {{0x01, "queue full"}, {0x02, "CAD timeout"}, {0x04, "RX start timeout"}, {0x100, "bad command text"}};
    std::string s;
    for (auto& f : kFlags)
        if (errEvents & f.bit) s += (s.empty() ? "" : ", ") + std::string(f.name);
    return s.empty() ? "none" : s;
}

std::vector<std::pair<std::string, std::string>> Stats::lines() const {
    std::vector<std::pair<std::string, std::string>> out = {
        {"Battery", battery()},
        {"Uptime", uptime()},
        {"Airtime", airtime()},
        {"Queue", std::to_string(txQueue)},
        {"Noise floor", noise()},
        {"Last RSSI", rssi()},
        {"Last SNR", snr()},
        {"Received", std::to_string(packetsRecv)},
        {"Sent", std::to_string(packetsSent)},
        {"Sent flood/direct", std::to_string(sentFlood) + " / " + std::to_string(sentDirect)},
        {"Heard flood/direct", std::to_string(recvFlood) + " / " + std::to_string(recvDirect)},
        {"Duplicates flood/direct", std::to_string(floodDups) + " / " + std::to_string(directDups)},
        {"Errors", errors()},
    };
    if (hasRx) {
        out.push_back({"RX airtime", rxAirtime()});
        out.push_back({"Receive errors", std::to_string(recvErrors)});
    }
    if (room) {
        out.push_back({"Posts", std::to_string(posted)});
        out.push_back({"Posts pushed", std::to_string(postPushes)});
    }
    return out;
}

bool parseStats(const uint8_t* d, size_t len, Stats& out, bool room) {
    if (len < kOldStatsSize) return false;
    out = Stats{};
    out.battMilliVolts = u16(d);
    out.txQueue = u16(d + 2);
    out.noiseFloor = i16(d + 4);
    out.lastRssi = i16(d + 6);
    out.packetsRecv = u32(d + 8);
    out.packetsSent = u32(d + 12);
    out.airTimeSecs = u32(d + 16);
    out.upTimeSecs = u32(d + 20);
    out.sentFlood = u32(d + 24);
    out.sentDirect = u32(d + 28);
    out.recvFlood = u32(d + 32);
    out.recvDirect = u32(d + 36);
    out.errEvents = u16(d + 40);
    out.lastSnrX4 = i16(d + 42);
    out.directDups = u16(d + 44);
    out.floodDups = u16(d + 46);
    out.room = room;
    if (room) {
        if (len < kRoomStatsSize) return false;
        out.posted = u16(d + 48);
        out.postPushes = u16(d + 50);
    } else if (len >= kStatsSize) {
        out.hasRx = true;
        out.rxAirTimeSecs = u32(d + 48);
        out.recvErrors = u32(d + 52);
    }
    return true;
}

std::vector<uint8_t> neighboursRequest(const NeighboursQuery& q, uint32_t random) {
    return {kRequestNeighbours,
            0,  // the request's version
            q.count,
            static_cast<uint8_t>(q.offset),
            static_cast<uint8_t>(q.offset >> 8),
            static_cast<uint8_t>(q.order),
            q.prefixLength,
            static_cast<uint8_t>(random),
            static_cast<uint8_t>(random >> 8),
            static_cast<uint8_t>(random >> 16),
            static_cast<uint8_t>(random >> 24)};
}

std::string Neighbour::key() const { return toHex(prefix, prefixLength); }
std::string Neighbour::snr() const { return formatSnr(snrX4); }
std::string Neighbour::heard() const { return formatDuration(heardSecsAgo) + " ago"; }

bool parseNeighbours(const uint8_t* d, size_t len, uint8_t prefixLength, Neighbours& out) {
    out = Neighbours{};
    if (len < 4) return false;
    if (prefixLength > 32) prefixLength = 32;  // the repeater clamps it so
    out.total = i16(d);
    int returned = i16(d + 2);
    size_t entry = prefixLength + 5u;
    if (returned < 0 || len < 4 + returned * entry) return false;
    for (int i = 0; i < returned; i++) {
        const uint8_t* p = d + 4 + i * entry;
        Neighbour n;
        std::memcpy(n.prefix, p, prefixLength);
        n.prefixLength = prefixLength;
        n.heardSecsAgo = u32(p + prefixLength);
        n.snrX4 = static_cast<int8_t>(p[prefixLength + 4]);
        out.list.push_back(n);
    }
    return true;
}

std::vector<uint8_t> accessListRequest() { return {kRequestAccessList, 0, 0}; }  // both reserved bytes 0, or no answer

const char* AccessEntry::roleName() const {
    static const char* const kRoles[] = {"guest", "read-only", "read-write", "admin"};
    return kRoles[role()];
}

std::string AccessEntry::key() const { return toHex(prefix, sizeof prefix); }

bool parseAccessList(const uint8_t* d, size_t len, std::vector<AccessEntry>& out) {
    out.clear();
    // Entries with permissions 0 aren't sent: one is the zeros of the cipher's padding, and the end.
    for (size_t at = 0; at + 7 <= len; at += 7) {
        AccessEntry e;
        std::memcpy(e.prefix, d + at, 6);
        e.permissions = d[at + 6];
        if (e.permissions == 0) break;
        out.push_back(e);
    }
    return true;
}

std::vector<uint8_t> ownerRequest() { return {kRequestOwner}; }

bool parseOwner(const uint8_t* d, size_t len, OwnerInfo& out) {
    out = OwnerInfo{};
    std::string text(reinterpret_cast<const char*>(d), strnlen(reinterpret_cast<const char*>(d), len));
    size_t a = text.find('\n');
    if (a == std::string::npos) return false;
    size_t b = text.find('\n', a + 1);
    out.firmware = text.substr(0, a);
    if (b == std::string::npos) {
        out.name = text.substr(a + 1);
        return true;
    }
    out.name = text.substr(a + 1, b - a - 1);
    out.owner = text.substr(b + 1);
    return true;
}

}  // namespace roro::rpt
