#pragma once

#include <string>
#include <vector>

#include "ipv4.h"
#include "key_value_store.h"

namespace roro {

struct SavedNetwork {
    std::string ssid;
    std::string password;  // empty for an open network
    bool hidden = false;   // doesn't broadcast its name, so never shows up in scans
    bool fixed = false;    // S1, Q105: Fixed address (`ip`), or Automatic (DHCP)
    net::FixedIp ip;
};

// The Saved Networks the Wi-Fi Service may join (see CONTEXT.md), persisted in internal flash.
class SavedNetworks {
   public:
    static constexpr int kMax = 8;

    explicit SavedNetworks(KeyValueStore& store) : store_(store) {}

    void load();
    int count() const { return static_cast<int>(networks_.size()); }
    const SavedNetwork& at(int i) const { return networks_[i]; }
    const SavedNetwork* find(const std::string& ssid) const;

    // Adds, or updates the password of an existing SSID. Empty on success, otherwise why not.
    std::string add(const std::string& ssid, const std::string& password, bool hidden = false);
    void forget(const std::string& ssid);
    // The IP setting: Fixed with these values, or Automatic (DHCP) for nullptr. Empty, or why not.
    std::string setIp(const std::string& ssid, const net::FixedIp* fixed);

   private:
    void save();

    KeyValueStore& store_;
    std::vector<SavedNetwork> networks_;
};

}  // namespace roro
