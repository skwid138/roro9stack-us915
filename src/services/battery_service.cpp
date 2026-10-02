#include "battery_service.h"

#include <Arduino.h>

#include "platform/pins.h"

namespace roro {

void BatteryService::tick(uint32_t) {
    lastRaw_ = analogReadMilliVolts(pins::kBatteryAdc) * 2;
    estimator_.addSample(lastRaw_);
    int percent = estimator_.percent();
    if (percent != reportedPercent_) {
        reportedPercent_ = percent;
        bus_.publish(Event::withValues(EventType::BatteryChanged, percent, estimator_.millivolts()));
    }
}

}  // namespace roro
