#pragma once

#include <functional>

#include "power_policy.h"
#include "service.h"
#include "settings.h"

namespace roro {

// Screen dimming/off from user activity and G0 handling. A long G0 press powers off (deep sleep,
// woken by G0); Services stop with it.
class PowerService : public Service {
   public:
    explicit PowerService(const Settings& settings);
    const char* name() const override { return "power"; }
    uint32_t tickIntervalMs() const override { return 50; }
    void start() override;
    void tick(uint32_t nowMs) override;

    // Call for every key press before routing it. Returns true if the key must not reach the App.
    bool onKey(uint32_t nowMs) { return policy_.activity(nowMs); }

    // A Toast is showing until untilMs: light an Off screen (dimmed) so it can be read.
    void onNotification(uint32_t nowMs, uint32_t untilMs) { policy_.notify(nowMs, untilMs); }

    ScreenState screen() const { return applied_; }

    // The Cardputer ADV's LED takes its power through the backlight's switch (G38): dimmed, the backlight
    // is that switch turned on and off 256 times a second, and the LED loses what it was told at each
    // cut. While held, the backlight is at 100% whenever the screen is lit (src/ui/status_led.h).
    void holdFullBacklight(bool hold);

    // Run before the device powers off: the last chance to put on the card what's only in memory.
    std::function<void()> beforePowerOff;
    bool poweringOff() const { return poweringOff_; }  // from beforePowerOff on: no time for long work

   private:
    void applyScreen(ScreenState state);
    void powerOff();

    const Settings& settings_;
    PowerPolicy policy_;
    PowerButton button_{2000};
    ScreenState applied_ = ScreenState::On;
    int appliedLevel_ = -1;  // what the backlight was set to, 0-255
    bool fullHold_ = false;
    bool poweringOff_ = false;
};

}  // namespace roro
