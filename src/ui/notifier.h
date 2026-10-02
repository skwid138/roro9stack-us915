#pragma once

#include "event_bus.h"
#include "settings.h"
#include "toast_queue.h"

namespace roro {

// Presents Notifications: a Toast, plus a short beep and LED flash (when Sound is on).
class Notifier {
   public:
    Notifier(EventBus& bus, const Settings& settings);
    void update(uint32_t nowMs);  // turns the LED off after the flash
    ToastQueue& toasts() { return toasts_; }

   private:
    void present(const Event& e);

    const Settings& settings_;
    ToastQueue toasts_{3000};
    uint32_t ledOffAtMs_ = 0;
    bool ledOn_ = false;
};

}  // namespace roro
