#include "network_list_view.h"

#include <algorithm>
#include <cctype>

namespace roro {

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::vector<int> orderNetworks(const std::vector<ScanEntry>& entries, WifiSort sort, const NetworkFilter& filter) {
    std::vector<int> idx;
    for (int i = 0; i < static_cast<int>(entries.size()); i++) {
        const ScanEntry& e = entries[i];
        if (filter.openOnly && !e.open) continue;
        if (filter.hideHidden && e.ssid.empty()) continue;
        if (e.rssi < filter.minRssi) continue;
        idx.push_back(i);
    }
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
        const ScanEntry& x = entries[a];
        const ScanEntry& y = entries[b];
        switch (sort) {
            case WifiSort::Signal: return x.rssi > y.rssi;  // strongest first
            case WifiSort::Channel: return x.channel != y.channel ? x.channel < y.channel : x.rssi > y.rssi;
            case WifiSort::Name: {
                // Hidden networks (no name) sort to the end.
                if (x.ssid.empty() != y.ssid.empty()) return y.ssid.empty();
                return lower(x.ssid) < lower(y.ssid);
            }
        }
        return false;
    });
    return idx;
}

const char* sortName(WifiSort sort) {
    switch (sort) {
        case WifiSort::Signal: return "signal";
        case WifiSort::Channel: return "channel";
        case WifiSort::Name: return "name";
    }
    return "";
}

WifiSort nextSort(WifiSort sort) {
    switch (sort) {
        case WifiSort::Signal: return WifiSort::Channel;
        case WifiSort::Channel: return WifiSort::Name;
        case WifiSort::Name: return WifiSort::Signal;
    }
    return WifiSort::Signal;
}

}  // namespace roro
