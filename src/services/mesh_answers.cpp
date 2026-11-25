#include "services/mesh_answers.h"

#include <esp_timer.h>

#include "airtime.h"
#include "radio_plan.h"
#include "services/mesh_service.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "version.h"

namespace roro {

// "Nov 13 2026" (__DATE__) as upstream writes its build date: "13 Nov 2026".
std::string MeshAnswers::date() {
    const char* d = __DATE__;
    std::string day(d + 4, 2);
    if (day[0] == ' ') day.erase(0, 1);
    return day + " " + std::string(d, 3) + " " + std::string(d + 7, 4);
}

uint32_t MeshAnswers::upSeconds() const { return static_cast<uint32_t>(esp_timer_get_time() / 1000000); }

companion::Telemetry MeshAnswers::telemetry() const {
    companion::Telemetry t;
    const BatteryEstimator& b = battery_.estimator();
    if (b.hasReading() && b.millivolts() > 0) t.batteryMv = static_cast<uint16_t>(b.millivolts());
    t.chipTempC = sys::chipCelsius();
    // A current fix only: the receiver on and still talking, and its last sentence with a position.
    const gnss::GnssState& g = gnss_.state();
    if (gnss_.receiving(nowMs()) && g.positionValid && g.fix != gnss::FixType::None)
        t.fix = companion::GnssPosition{g.latitude, g.longitude, g.altitudeValid ? g.altitudeM : 0.0f};
    return t;
}

std::string MeshAnswers::version() { return versionString(); }

std::string MeshAnswers::meshName() { return settings_.getString(Setting::LongName); }

companion::CliRadio MeshAnswers::radio() {
    lora::RadioSettings m = lora::meshSettings();
    return {m.frequencyHz / 1000, lora::bandwidthHz(m.bwKHz), m.sf, m.cr};
}

companion::CliStatus MeshAnswers::status() {
    companion::CliStatus s;
    s.upSeconds = upSeconds();
    const BatteryEstimator& b = battery_.estimator();
    if (b.hasReading() && b.millivolts() > 0) {
        s.batteryPercent = b.percent();
        s.batteryMv = static_cast<uint16_t>(b.millivolts());
    }
    s.sending = mesh_.sending();
    s.airtimeUsedMs = radio_.airtimeUsedMs();
    s.airtimeShareMs = lora::kAirtimeBudgetMs;
    return s;
}

// By Settings' rules, as its Name row takes it (SettingsMenu::setText): it goes out in the next advert.
std::string MeshAnswers::setMeshName(std::string_view name) {
    if (settings_.setString(Setting::LongName, std::string(name))) return "";
    return "Must be 1 to " + std::to_string(Settings::maxLength(Setting::LongName)) + " bytes";
}

// The zone's offset now, by the device's clock (standard time while the clock isn't set).
int MeshAnswers::utcOffsetMinutes() {
    int64_t now = clock_.utcNow();
    return ClockModel::utcOffsetMinutes(now > 0 ? now : 0);
}

// Kept as Settings keeps the Timezone; the Clock Service applies it on the change, as for the Settings row.
std::string MeshAnswers::setTimeZone(std::string_view posixRule) {
    return settings_.setString(Setting::Timezone, std::string(posixRule)) ? "" : "Error, the zone can't be kept";
}

}  // namespace roro
