#include "power_service.h"

#include <M5Unified.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "platform/pins.h"
#include "platform/clock.h"

namespace roro {

PowerService::PowerService(const Settings& settings)
    : settings_(settings),
      policy_(settings.getInt(Setting::DimTimeoutS) * 1000, settings.getInt(Setting::OffTimeoutS) * 1000) {}

void PowerService::start() {
    gpio_config_t g0 = {};
    g0.pin_bit_mask = 1ULL << pins::kButtonG0;
    g0.mode = GPIO_MODE_INPUT;
    g0.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&g0);
    policy_.activity(nowMs());
    applyScreen(ScreenState::On);
}

void PowerService::tick(uint32_t nowMs) {
    policy_.setTimeouts(settings_.getInt(Setting::DimTimeoutS) * 1000,
                        settings_.getInt(Setting::OffTimeoutS) * 1000);
    applyScreen(policy_.update(nowMs));

    bool pressed = gpio_get_level(static_cast<gpio_num_t>(pins::kButtonG0)) == 0;
    if (button_.update(pressed, nowMs) == ButtonAction::LongPress) powerOff();
}

void PowerService::applyScreen(ScreenState state) {
    auto& display = M5.Display;
    int percent = settings_.getInt(Setting::Brightness);
    int target = state == ScreenState::On ? percent : state == ScreenState::Dimmed ? percent / 4 : 0;
    int level = fullHold_ && state != ScreenState::Off ? 255 : target * 255 / 100;
    if (state == applied_ && level == appliedLevel_) return;

    if (state == ScreenState::Off)
        display.sleep();
    else if (applied_ == ScreenState::Off)
        display.wakeup();
    display.setBrightness(level);
    applied_ = state;
    appliedLevel_ = level;
}

void PowerService::holdFullBacklight(bool hold) {
    if (hold == fullHold_) return;
    fullHold_ = hold;
    applyScreen(applied_);  // at once: the LED is told its colour right after
}

void PowerService::powerOff() {
    poweringOff_ = true;
    if (beforePowerOff) beforePowerOff();
    auto& display = M5.Display;
    display.wakeup();
    display.setBrightness(settings_.getInt(Setting::Brightness) * 255 / 100);
    display.fillScreen(TFT_BLACK);
    display.setTextColor(TFT_WHITE);
    display.drawCenterString("Powering off", display.width() / 2, display.height() / 2 - 8);
    // G0 wakes the device on a low level, so wait for release or it would wake immediately.
    while (gpio_get_level(static_cast<gpio_num_t>(pins::kButtonG0)) == 0) delayMs(10);
    delayMs(300);
    display.sleep();
    display.setBrightness(0);
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(pins::kButtonG0), 0);
    esp_deep_sleep_start();
}

}  // namespace roro
