#pragma once

#include <functional>

#include "event_bus.h"
#include "settings.h"
#include "toast_queue.h"
#include "ui/status_led.h"

namespace roro {

// Presents Notifications as Toasts. Each Toast gets a short beep and an LED flash (when Sound is on)
// as it appears, so a burst of Notifications alerts once per Toast, not all at once.
class Notifier {
   public:
    Notifier(EventBus& bus, const Settings& settings, StatusLed& led);
    void update(uint32_t nowMs);  // alerts for a newly shown Toast
    ToastQueue& toasts() { return toasts_; }

    // Called when a Toast appears, with the time it will disappear (e.g. to light the screen).
    std::function<void(uint32_t nowMs, uint32_t untilMs)> onShow;

   private:
    void alert(NotificationLevel level, uint32_t nowMs);

    const Settings& settings_;
    StatusLed& led_;
    static constexpr uint32_t kToastMs = 3000;
    ToastQueue toasts_{kToastMs, 8};
    uint32_t alertedId_ = 0;
};

}  // namespace roro
