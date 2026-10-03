#pragma once

#include <vector>

#include "event_bus.h"
#include "saved_networks.h"
#include "service.h"
#include "services/clock_service.h"
#include "settings.h"
#include "wifi_controller.h"

namespace roro {

struct ScanEntry {
    std::string ssid;  // empty for a hidden network
    std::string bssid;
    int channel;
    int rssi;
    bool open;
    std::string security;  // "open", "WPA2", "WPA3"...
};

// Owns the Wi-Fi radio: carries out the WifiController's decisions with the ESP32 Wi-Fi stack,
// syncs the clock over NTP once Connected, and runs scans for the Settings network list.
class WifiService : public Service {
   public:
    WifiService(Settings& settings, SavedNetworks& saved, ClockService& clock)
        : settings_(settings), saved_(saved), clock_(clock), controller_(saved) {}
    const char* name() const override { return "wifi"; }
    uint32_t tickIntervalMs() const override { return 250; }
    void tick(uint32_t nowMs) override;

    WifiController::State state() const { return controller_.state(); }
    const std::string& ssid() const { return controller_.ssid(); }
    int rssi() const;

    // Scans for a list of nearby networks (all channels, or just one for a quick refresh); results
    // arrive in listScan() when listScanDone(), and listScanSeq() counts completed scans.
    void startListScan(int channel = 0);
    bool listScanDone() const { return !listScanPending_; }
    const std::vector<ScanEntry>& listScan() const { return listScan_; }
    uint32_t listScanSeq() const { return listScanSeq_; }
    // Done with list scans: switch the radio back off if Wi-Fi itself is off.
    void endListScans();

    // A Saved Network was added: try it now rather than after the retry delay.
    void savedNetworksChanged() { controller_.retryNow(millis()); }

    void requestMonitor() { apply(controller_.requestMonitor()); }
    void releaseMonitor() { apply(controller_.releaseMonitor(settings_.getBool(Setting::WifiEnabled))); }

   private:
    void apply(const WifiController::Step& step);
    void startScan(int channel = 0);
    void finishScan(uint32_t nowMs);
    void startNtp();

    Settings& settings_;
    SavedNetworks& saved_;
    ClockService& clock_;
    WifiController controller_;
    bool scanRunning_ = false;
    bool listScanPending_ = false;
    std::vector<ScanEntry> listScan_;
    uint32_t listScanSeq_ = 0;
    bool ntpWaiting_ = false;
    bool radioInitialised_ = false;
};

}  // namespace roro
