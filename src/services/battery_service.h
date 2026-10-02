#pragma once

#include "battery_estimator.h"
#include "event_bus.h"
#include "service.h"

namespace roro {

class BatteryService : public Service {
   public:
    explicit BatteryService(EventBus& bus) : bus_(bus) {}
    const char* name() const override { return "battery"; }
    uint32_t tickIntervalMs() const override { return 2000; }
    void tick(uint32_t nowMs) override;

    const BatteryEstimator& estimator() const { return estimator_; }
    int lastRawMillivolts() const { return lastRaw_; }

   private:
    EventBus& bus_;
    BatteryEstimator estimator_;
    int lastRaw_ = 0;
    int reportedPercent_ = -1;
};

}  // namespace roro
