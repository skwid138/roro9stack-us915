#include "region_plan.h"

#include <atomic>

#include "meshcore_packet.h"

namespace roro::lora {

namespace {

// EU868 first: the default, and the order Settings and the setup wizard offer them in (choices.h).
constexpr RegionPlan kRegions[] = {
    // ERC/REC 70-03 Annex 1, band h1.7: 869.40-869.65 MHz, 500 mW e.r.p., 10% duty cycle (M5). The cap is this
    // sub-band's, so the channel must stay in it, not only in 863-870 MHz.
    {"EU868", 869400000, 869650000,
     {meshcore::kEuNarrowHz, meshcore::kEuNarrowBwKHz, meshcore::kEuNarrowSf, meshcore::kEuNarrowCr, meshcore::kSyncWord,
      meshcore::kPreambleLength},
     true},
    // The 902-928 MHz ISM band (47 CFR 15.247). There the 10% cap is our own limit, not the law's.
    {"US915", 902000000, 928000000,
     {meshcore::kUsaHz, meshcore::kUsaBwKHz, meshcore::kUsaSf, meshcore::kUsaCr, meshcore::kSyncWord, meshcore::kPreambleLength},
     false},
};
constexpr size_t kRegionCount = sizeof kRegions / sizeof kRegions[0];

// An index, not a pointer: the radio task reads it while the main loop could write it.
std::atomic<size_t> active{0};

}  // namespace

size_t regionCount() { return kRegionCount; }
const RegionPlan& regionAt(size_t i) { return kRegions[i]; }
const RegionPlan& defaultRegion() { return kRegions[0]; }

const RegionPlan* findRegion(const std::string& id) {
    for (const RegionPlan& r : kRegions)
        if (id == r.id) return &r;
    return nullptr;
}

const RegionPlan& activeRegion() { return kRegions[active.load(std::memory_order_acquire)]; }

bool selectRegion(const std::string& id) {
    const RegionPlan* r = findRegion(id);
    if (!r) return false;
    active.store(static_cast<size_t>(r - kRegions), std::memory_order_release);
    return true;
}

bool inBand(const RegionPlan& region, const RadioSettings& s) {
    uint64_t half = bandwidthHz(s.bwKHz) / 2;
    return s.frequencyHz >= region.bandLowHz + half && s.frequencyHz + half <= region.bandHighHz;
}

}  // namespace roro::lora
