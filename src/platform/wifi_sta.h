#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace roro::wifi {

// The Wi-Fi station on ESP-IDF (esp_wifi, esp_netif): what WifiService drives, in the shape Arduino's
// WiFi had for it (a status to poll, a scan to start and collect). Addresses are IPv4 in network
// order, as lwIP keeps them.
enum class Status : uint8_t { Off, Disconnected, Connecting, Connected, NoNetwork, Refused };

bool powerOn();   // the radio up, in station mode; false if ESP-IDF refused
void powerOff();  // the radio off and Wi-Fi's memory given back (esp_wifi_deinit)
bool poweredOn();

struct FixedIp {
    uint32_t address = 0, gateway = 0, mask = 0, dns1 = 0, dns2 = 0;
};
// Joins `ssid`: through DHCP, or with `fixed` if given. Status() follows.
void connect(const std::string& ssid, const std::string& password, const FixedIp* fixed);
void disconnect();
Status status();

uint32_t address();
uint32_t mask();
uint32_t gateway();
uint32_t dns(int i);  // 0 or 1
void setDns(uint32_t dns1, uint32_t dns2);
int rssi();
std::string ssid();
std::string text(uint32_t address);  // "192.168.1.2"

struct ScanEntry {
    std::string ssid, bssid;
    int channel = 0, rssi = 0;
    int auth = 0;  // wifi_auth_mode_t
};
// A scan in the background, hidden networks included: on one channel, or all. False if it couldn't start.
bool startScan(int channel, uint32_t msPerChannel);
bool scanDone();
std::vector<ScanEntry> scanResults();  // and forgets them

}  // namespace roro::wifi
