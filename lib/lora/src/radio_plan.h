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

// A bandwidth as RadioLib 8 takes it: whole Hz, rounded. Our settings keep kHz (62.5, 41.7...), the SX1262's ten
// bandwidths each land on the value its setBandwidth() switch has (test_radio_plan). Frequencies are in Hz already.
constexpr uint32_t bandwidthHz(float kHz) { return static_cast<uint32_t>(kHz * 1000.0f + 0.5f); }
bool sameSettings(const RadioSettings& a, const RadioSettings& b);

// The Mesh Service's settings: MeshCore's preset in the active Region, chosen at start-up (region_plan.h). In
// EU868, MeshCore's EU/UK Narrow preset, as it has always been (M4, Q292).
RadioSettings meshSettings();

// Who has the radio, and on what (M4, Q291). The Scanner's users (its App, a Capture, `lora rx`)
// come first: on the mesh's settings both hear the same packets; on any others, or during a Sweep,
// the mesh is paused, visibly, until the Scanner is done with the radio.
struct RadioPlan {
    bool sweep = false;       // a Sweep has the radio: nothing listens, and the mesh is paused
    bool listen = false;      // receiving at all (a Sweep takes the radio instead)
    bool onScanner = false;   // tuned to the Scanner's settings, else to the mesh's
    bool meshPaused = false;  // the mesh wants the radio and doesn't get it
    size_t ring = 0;          // packets kept: the Scanner's list (Q103), or a few for the mesh alone
};

constexpr size_t kScannerRing = 32;  // M3, Q103
constexpr size_t kMeshRing = 4;      // the mesh reads each packet within a tick of the main loop (M4, Q313)

// `sweep`: someone wants a Sweep (RadioService's sweep owners): it comes first.
RadioPlan planRadio(bool scannerWants, bool meshWants, bool sweep, const RadioSettings& scanner);

// May a packet go on air now (M5, re-check of 2026-11-19 item 11): the one test, in this order, before the
// hour's airtime is taken. Only while the mesh has the radio and listens on its own settings: never during a
// Sweep, never while the Scanner holds the radio on other settings. Never without the time either (Q308): a
// node that thinks it is 1970 is ignored, then looks like a replay, whoever asked it to send.
struct TxState {
    bool present = false;     // an SX1262 answered
    bool allowed = false;     // Settings::canTransmit(): the Region confirmed
    bool clockSet = false;    // the Clock has the time
    bool meshClient = false;  // the Mesh Service is one of the radio's clients
    bool listening = false;
    bool sweeping = false;
    bool meshPaused = false;
    bool pending = false;     // one is already queued or going out
    RadioSettings tuned{};    // what the radio listens on
};
enum class TxVerdict : uint8_t { Ok, NoRadio, NotAllowed, NoClock, BadLength, NotOnMesh, Busy };
bool onMesh(const TxState& s);  // listening on the mesh's settings, for the mesh
TxVerdict admitTransmit(const TxState& s, size_t len, size_t maxLen);

// Issue #20: the GNSS receiver costs the radio 8 dB while it runs. With the setting on, it waits in standby
// while the radio listens or sweeps, never while a Track records (S1; what "listens" means since the mesh
// listens all the time is issue #23's open question).
bool gnssHoldsForLora(bool quietSetting, bool tracking, bool radioBusy);

}  // namespace roro::lora
