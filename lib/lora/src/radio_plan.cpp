#include "radio_plan.h"

namespace roro::lora {

RadioSettings settingsOf(const ScanPreset& p) { return {p.frequencyHz, p.bwKHz, p.sf, p.cr, p.syncWord, p.preamble}; }

bool sameSettings(const RadioSettings& a, const RadioSettings& b) {
    return a.frequencyHz == b.frequencyHz && a.bwKHz == b.bwKHz && a.sf == b.sf && a.cr == b.cr &&
           a.syncWord == b.syncWord && a.preamble == b.preamble;
}

RadioSettings meshSettings() {
    ScanPreset p;
    findScanPreset("MeshCore", p);
    return settingsOf(p);
}

RadioPlan planRadio(bool scannerWants, bool meshWants, bool sweep, const RadioSettings& scanner) {
    RadioPlan plan;
    if (sweep) {
        plan.meshPaused = meshWants;
        return plan;
    }
    if (scannerWants) {
        plan.listen = plan.onScanner = true;
        plan.meshPaused = meshWants && !sameSettings(scanner, meshSettings());
        plan.ring = kScannerRing;
    } else if (meshWants) {
        plan.listen = true;
        plan.ring = kMeshRing;
    }
    return plan;
}

}  // namespace roro::lora
