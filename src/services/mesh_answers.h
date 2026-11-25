#pragma once

#include <string>
#include <string_view>

#include "cayenne_lpp.h"
#include "cli.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/gnss_service.h"
#include "services/radio_service.h"
#include "settings.h"

namespace roro {

class MeshService;

// What the device tells about itself when asked (M7, Q424-Q431): its answers to CLI commands, from a node
// allowed them or from the owner's phone, and its telemetry. One place for both callers: the Mesh Service
// answers nodes with Bluetooth off too, and the Companion Service answers the phone. Holds nothing of its own.
class MeshAnswers : public companion::CliDevice {
   public:
    MeshAnswers(const MeshService& mesh, Settings& settings, BatteryService& battery, RadioService& radio,
                GnssService& gnss, ClockService& clock)
        : mesh_(mesh), settings_(settings), battery_(battery), radio_(radio), gnss_(gnss), clock_(clock) {}

    static constexpr const char* kBoard = "M5Stack Cardputer ADV (roro9stack)";
    static std::string date();  // the build's, as upstream writes it: "13 Nov 2026"

    // Now: the battery and the chip's temperature, and the position only while the GNSS has a current fix
    // (Q424): never Settings' mesh position, never a last fix.
    companion::Telemetry telemetry() const;
    uint32_t upSeconds() const;

    // companion::CliDevice
    std::string version() override;
    std::string buildDate() override { return date(); }
    std::string board() override { return kBoard; }
    std::string meshName() override;
    companion::CliRadio radio() override;
    int txPowerDbm() override { return RadioService::kTxPowerDbm; }
    companion::CliStatus status() override;
    std::string setMeshName(std::string_view name) override;
    int utcOffsetMinutes() override;
    std::string setTimeZone(std::string_view posixRule) override;

   private:
    const MeshService& mesh_;
    Settings& settings_;
    BatteryService& battery_;
    RadioService& radio_;
    GnssService& gnss_;
    ClockService& clock_;
};

}  // namespace roro
