#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "service.h"
#include "storage_monitor.h"

namespace roro {

// Mounts the microSD card (retrying while absent) and feeds its usage to the StorageMonitor.
// Runs on its own task: a failed mount blocks for seconds and must never stall the UI.
class StorageService : public Service {
   public:
    explicit StorageService(EventBus& bus) : monitor_(bus) {}
    const char* name() const override { return "storage"; }
    void start() override;
    void stop() override;

    StorageState state() const;

   private:
    static constexpr uint32_t kPollMs = 15000;
    static void taskEntry(void* self);
    void poll();
    bool mount();

    StorageMonitor monitor_;
    bool mounted_ = false;
    TaskHandle_t task_ = nullptr;
    mutable SemaphoreHandle_t lock_ = nullptr;
};

}  // namespace roro
