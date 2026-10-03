#pragma once

#include <string>

namespace roro {

// One access point an ordinary Wi-Fi scan reported (a network announcing itself). No client or
// monitor-mode data: just what a beacon broadcasts.
struct ScanEntry {
    std::string ssid;   // empty for a hidden network
    std::string bssid;  // the access point's own address, from its beacon
    int channel;
    int rssi;
    bool open;
    std::string security;  // "open", "WPA2", "WPA3"...
};

}  // namespace roro
