#pragma once

#include <memory>

#include "app.h"
#include "dialog_model.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/power_service.h"
#include "services/storage_service.h"
#include "settings.h"

namespace roro {

// Live hardware values for bring-up; becomes the About screen in step 7.
class DiagnosticsApp : public App {
   public:
    DiagnosticsApp(Settings& settings, BatteryService& battery, StorageService& storage, ClockService& clock)
        : settings_(settings), battery_(battery), storage_(storage), clock_(clock) {}
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;

   private:
    Settings& settings_;
    BatteryService& battery_;
    StorageService& storage_;
    ClockService& clock_;
    std::unique_ptr<DialogModel> formatDialog_;
    uint32_t lastRefreshMs_ = 0;
};

}  // namespace roro
