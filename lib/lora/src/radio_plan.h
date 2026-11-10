#pragma once

#include <cstddef>
#include <cstdint>

#include "scan_presets.h"

namespace roro::lora {

// What the radio is tuned to: a preset's settings without its name.
struct RadioSettings {
    uint32_t frequencyHz;
    float bwKHz;
    uint8_t sf, cr, syncWord;
    uint16_t preamble;
};

RadioSettings settingsOf(const ScanPreset& p);
bool sameSettings(const RadioSettings& a, const RadioSettings& b);

// The Mesh Service's settings: always MeshCore's EU/UK Narrow preset, a constant (M4, Q292).
RadioSettings meshSettings();

// Who has the radio, and on what (M4, Q291). The Scanner's users (its App, a Capture, `lora rx`)
// come first: on the mesh's settings both hear the same packets; on any others, or during a Sweep,
// the mesh is paused, visibly, until the Scanner is done with the radio.
struct RadioPlan {
    bool listen = false;      // receiving at all (a Sweep takes the radio instead)
    bool onScanner = false;   // tuned to the Scanner's settings, else to the mesh's
    bool meshPaused = false;  // the mesh wants the radio and doesn't get it
    size_t ring = 0;          // packets kept: the Scanner's list (Q103), or a few for the mesh alone
};

constexpr size_t kScannerRing = 32;  // M3, Q103
constexpr size_t kMeshRing = 4;      // the mesh reads each packet within a tick of the main loop (M4, Q313)

RadioPlan planRadio(bool scannerWants, bool meshWants, bool sweep, const RadioSettings& scanner);

}  // namespace roro::lora
