#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace roro::lora {

// What the LoRa Scanner shows of one packet (M3, Q96).
struct PacketSummary {
    const uint8_t* data;
    size_t len;
    float rssi, snr;
    bool crcOk;
    bool meshtastic;  // received on Meshtastic settings (sync word 0x2B): read its clear header
};

// One list row, at most about 36 characters: "21:45:07 -97 6.2 5678>all 1/3". Nodes by their default
// short name (the last 4 hex digits); headerLines() has the full numbers.
std::string row(const PacketSummary& p, const std::string& time);

// Eight bytes a line, with the printable ones: "0000 ff ff ff ff 78 56 34 12 ....xV4.".
std::vector<std::string> hexDump(const uint8_t* data, size_t len);

// The Meshtastic header, one field a line; empty when the packet is too short to have one.
std::vector<std::string> headerLines(const uint8_t* data, size_t len);

}  // namespace roro::lora
