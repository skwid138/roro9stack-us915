#pragma once

#include "service.h"
#include "storage_monitor.h"

namespace roro {

// Mounts the microSD card (retrying while absent) and feeds its usage to the StorageMonitor.
class StorageService : public Service {
   public:
    explicit StorageService(EventBus& bus) : monitor_(bus) {}
    const char* name() const override { return "storage"; }
    uint32_t tickIntervalMs() const override { return 15000; }
    void tick(uint32_t nowMs) override;
    void stop() override;

    const StorageState& state() const { return monitor_.state(); }

   private:
    bool mount();
    StorageMonitor monitor_;
    bool mounted_ = false;
};

}  // namespace roro
