#pragma once

#include <string>
#include <vector>

#include "scan_entry.h"

namespace roro {

enum class WifiSort { Signal, Channel, Name };

struct NetworkFilter {
    bool openOnly = false;
    bool hideHidden = false;
    int minRssi = -100;  // drop anything weaker
};

// The order and selection the network list shows: indices into `entries`, sorted and filtered.
// Stable, so equal rows keep their scan order.
std::vector<int> orderNetworks(const std::vector<ScanEntry>& entries, WifiSort sort, const NetworkFilter& filter);

const char* sortName(WifiSort sort);
WifiSort nextSort(WifiSort sort);

}  // namespace roro
