#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "radio_plan.h"

namespace roro::lora {

// A Region the radio is made for (CONTEXT.md: Region): where it may transmit, and MeshCore's preset there.
// The power (+22 dBm, M5 Q315) and the airtime cap (MESH_AIRTIME_CAP_PERMILLE, M5 Q305) are the same in every
// Region: each is inside what every Region here allows, and the cap stays a build-time constant.
struct RegionPlan {
    const char* id;          // as Settings keeps it ("EU868"): never renamed, or devices lose it
    uint32_t bandLowHz;      // the band the mesh's channel must lie in, whole: its centre +/- half its bandwidth
    uint32_t bandHighHz;
    RadioSettings mesh;      // MeshCore's preset there: what the Mesh Service listens and sends on
    // Known to every firmware, also those from before this table (EU868 alone): its confirmation is Settings'
    // RegionConfirmed (region_ok), which they read. Any other Region's is kept where they never look (Settings).
    bool legacy;
};

size_t regionCount();
const RegionPlan& regionAt(size_t i);  // i < regionCount(); EU868 first
const RegionPlan& defaultRegion();     // EU868, as Settings' default
const RegionPlan* findRegion(const std::string& id);  // exactly as stored; nullptr when there's none

// The Region the radio works in, chosen once at start-up from Settings, before the Radio Service starts: the mesh's
// settings (meshSettings()) and the Scanner's MeshCore preset are its. Read from any task. A Region chosen later
// in Settings takes effect at the next start: until then Settings::canTransmit() says no.
const RegionPlan& activeRegion();
bool selectRegion(const std::string& id);  // false, and nothing changes, for an unknown one

// Whether the whole channel (centre +/- half the bandwidth) lies inside the Region's band.
bool inBand(const RegionPlan& region, const RadioSettings& s);

}  // namespace roro::lora
