#include "mesh_log.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace roro::mesh {

namespace {

std::string tidy(const std::string& text) {
    std::string out = text;
    for (char& c : out)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return out;
}

// The fields of a tab-separated line; the last one keeps any tabs left (there are none once tidied).
std::vector<std::string> fields(const std::string& line, size_t count) {
    std::vector<std::string> out;
    size_t start = 0;
    while (out.size() + 1 < count) {
        size_t tab = line.find('\t', start);
        if (tab == std::string::npos) break;
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    out.push_back(line.substr(start));
    return out;
}

bool number(const std::string& s, long long& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtoll(s.c_str(), &end, 10);
    return *end == 0;
}

bool decimal(const std::string& s, float& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtof(s.c_str(), &end);
    return *end == 0;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

std::string NodeRecord::keyHex() const {
    std::string out;
    char hex[3];
    for (uint8_t b : key) {
        std::snprintf(hex, sizeof hex, "%02x", b);
        out += hex;
    }
    return out;
}

std::string NodeRecord::shortKey() const { return keyHex().substr(0, 8); }

const char* nodeTypeName(uint8_t type) {
    switch (type) {
        case 1: return "chat";
        case 2: return "repeater";
        case 3: return "room";
        case 4: return "sensor";
        default: return "?";
    }
}

// heardUtc  key  advertTimestamp  type  lat  lon  L|-  rssi  snr  hops  name
std::string formatNodeLine(const NodeRecord& n) {
    char head[200];
    std::snprintf(head, sizeof head, "%lu\t%s\t%lu\t%u\t%ld\t%ld\t%c\t%d\t%.1f\t%u\t", (unsigned long)n.heardUtc,
                  n.keyHex().c_str(), (unsigned long)n.advertTimestamp, n.type, (long)n.lat, (long)n.lon,
                  n.hasLocation ? 'L' : '-', n.rssi, n.snr, n.hops);
    return head + tidy(n.name);
}

bool parseNodeLine(const std::string& line, NodeRecord& out) {
    std::vector<std::string> f = fields(line, 11);
    if (f.size() != 11 || f[1].size() != 64 || f[6].size() != 1) return false;
    NodeRecord n;
    for (size_t i = 0; i < 32; ++i) {
        int hi = hexValue(f[1][2 * i]), lo = hexValue(f[1][2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        n.key[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    long long v[7];
    const int at[7] = {0, 2, 3, 4, 5, 7, 9};
    for (int i = 0; i < 7; ++i)
        if (!number(f[at[i]], v[i])) return false;
    if (!decimal(f[8], n.snr)) return false;
    n.heardUtc = static_cast<uint32_t>(v[0]);
    n.advertTimestamp = static_cast<uint32_t>(v[1]);
    n.type = static_cast<uint8_t>(v[2]);
    n.lat = static_cast<int32_t>(v[3]);
    n.lon = static_cast<int32_t>(v[4]);
    n.rssi = static_cast<int16_t>(v[5]);
    n.hops = static_cast<uint8_t>(v[6]);
    n.hasLocation = f[6] == "L";
    n.name = f[10];
    out = n;
    return true;
}

// heardUtc  senderTimestamp  rssi  snr  hops  text
std::string formatMessageLine(const ChannelMessage& m) {
    char head[80];
    std::snprintf(head, sizeof head, "%lu\t%lu\t%d\t%.1f\t%u\t", (unsigned long)m.heardUtc,
                  (unsigned long)m.senderTimestamp, m.rssi, m.snr, m.hops);
    return head + tidy(m.text);
}

bool parseMessageLine(const std::string& line, uint8_t channel, ChannelMessage& out) {
    std::vector<std::string> f = fields(line, 6);
    if (f.size() != 6) return false;
    long long heard, sent, rssi, hops;
    ChannelMessage m;
    if (!number(f[0], heard) || !number(f[1], sent) || !number(f[2], rssi) || !decimal(f[3], m.snr) ||
        !number(f[4], hops))
        return false;
    m.channel = channel;
    m.heardUtc = static_cast<uint32_t>(heard);
    m.senderTimestamp = static_cast<uint32_t>(sent);
    m.rssi = static_cast<int16_t>(rssi);
    m.hops = static_cast<uint8_t>(hops);
    m.text = f[5];
    out = m;
    return true;
}

MessageHistory::MessageHistory(size_t channels, size_t perChannel, size_t maxBytes)
    : perChannel_(perChannel), maxBytes_(maxBytes) {
    reset(channels);
}

void MessageHistory::reset(size_t channels) {
    lists_.assign(channels, {});
    serials_.assign(channels, {});
    bytes_ = 0;
}

void MessageHistory::remap(const std::vector<int>& from) {
    std::vector<std::deque<ChannelMessage>> lists(from.size());
    std::vector<std::deque<uint32_t>> serials(from.size());
    bytes_ = 0;
    for (size_t i = 0; i < from.size(); ++i) {
        int old = from[i];
        if (old < 0 || static_cast<size_t>(old) >= lists_.size()) continue;
        lists[i] = std::move(lists_[old]);
        serials[i] = std::move(serials_[old]);
        for (ChannelMessage& m : lists[i]) {
            m.channel = static_cast<uint8_t>(i);
            bytes_ += m.text.size();
        }
    }
    lists_ = std::move(lists);
    serials_ = std::move(serials);
}

void MessageHistory::add(const ChannelMessage& m) {
    if (m.channel >= lists_.size()) return;
    lists_[m.channel].push_back(m);
    serials_[m.channel].push_back(next_++);
    bytes_ += m.text.size();
    if (lists_[m.channel].size() > perChannel_) {
        bytes_ -= lists_[m.channel].front().text.size();
        lists_[m.channel].pop_front();
        serials_[m.channel].pop_front();
    }
    while (bytes_ > maxBytes_) dropOldest();
}

void MessageHistory::dropOldest() {
    size_t oldest = lists_.size();
    for (size_t c = 0; c < lists_.size(); ++c)
        if (!serials_[c].empty() && (oldest == lists_.size() || serials_[c].front() < serials_[oldest].front()))
            oldest = c;
    if (oldest == lists_.size()) {
        bytes_ = 0;
        return;
    }
    bytes_ -= lists_[oldest].front().text.size();
    lists_[oldest].pop_front();
    serials_[oldest].pop_front();
}

}  // namespace roro::mesh
