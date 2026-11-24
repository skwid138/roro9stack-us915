#include "notifier.h"

#include <M5Unified.h>

#include "platform/audio.h"
#include "platform/clock.h"

namespace roro {

Notifier::Notifier(EventBus& bus, const Settings& settings, StatusLed& led) : settings_(settings), led_(led) {
    bus.subscribe(EventType::Notification, [this](const Event& e) {
        toasts_.push(e.text, static_cast<NotificationLevel>(e.a), nowMs());
    });
}

void Notifier::alert(NotificationLevel level, uint32_t nowMs) {
    if (!settings_.getBool(Setting::Sound) || level == NotificationLevel::Quiet) return;
    M5.Speaker.tone(level == NotificationLevel::Warning ? 880 : 1760, 60, audio::kAlertChannel);
    switch (level) {
        case NotificationLevel::Warning: led_.flash(40, 16, 0, nowMs); break;
        case NotificationLevel::Message: led_.flash(0, 40, 0, nowMs); break;
        default: led_.flash(0, 16, 40, nowMs); break;
    }
}

void Notifier::update(uint32_t nowMs) {
    const Toast* shown = toasts_.current(nowMs);
    if (shown && shown->id != alertedId_) {
        alertedId_ = shown->id;
        if (onShow) onShow(nowMs, nowMs + kToastMs);  // first: an Off screen is lit, which the LED needs
        alert(shown->level, nowMs);
    }
}

}  // namespace roro
