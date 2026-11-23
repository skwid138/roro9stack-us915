#pragma once

#include <cstdint>

namespace roro {

class PowerService;

// The LED (a WS2812 on GPIO 21, through M5Unified's M5.Led). On the Cardputer ADV it is powered through
// the backlight's switch, G38: it holds a colour only while the backlight is at 100%, so while it is lit
// the Power Service holds the backlight there (PowerService::holdFullBacklight), and lets it go after.
// A flash (a Notification) shows over a held colour, which comes back after it.
class StatusLed {
   public:
    explicit StatusLed(PowerService& power) : power_(power) {}

    static constexpr uint32_t kFlashMs = 750;
    void flash(uint8_t red, uint8_t green, uint8_t blue, uint32_t nowMs);
    // Lit until release(), `percent` of the colour (the LED App).
    void hold(uint8_t red, uint8_t green, uint8_t blue, int percent);
    void release();
    bool lit() const { return flashing_ || holding_; }

    void update(uint32_t nowMs);  // every loop pass: ends a flash, tells the LED again while lit

   private:
    struct Rgb {
        uint8_t r = 0, g = 0, b = 0;
        bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
    };
    void apply(uint32_t nowMs);

    PowerService& power_;
    Rgb flashColour_, holdColour_, shown_;
    bool flashing_ = false, holding_ = false, dirty_ = false;
    uint32_t flashEndMs_ = 0, sentMs_ = 0;
};

}  // namespace roro
