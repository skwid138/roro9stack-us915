#include "ui/status_led.h"

#include <M5Unified.h>

#include "services/power_service.h"

namespace roro {

namespace {
// Told again this often while lit: what is sent in the few milliseconds before the backlight's switch has
// settled at 100% is lost.
constexpr uint32_t kResendMs = 100;
}  // namespace

void StatusLed::flash(uint8_t red, uint8_t green, uint8_t blue, uint32_t nowMs) {
    flashColour_ = {red, green, blue};
    flashing_ = true;
    flashEndMs_ = nowMs + kFlashMs;
    apply(nowMs);
}

void StatusLed::hold(uint8_t red, uint8_t green, uint8_t blue, int percent) {
    percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    holdColour_ = {static_cast<uint8_t>(red * percent / 100), static_cast<uint8_t>(green * percent / 100),
                   static_cast<uint8_t>(blue * percent / 100)};
    holding_ = true;
    dirty_ = true;
}

void StatusLed::release() {
    holding_ = false;
    dirty_ = true;
}

void StatusLed::update(uint32_t nowMs) {
    if (flashing_ && static_cast<int32_t>(nowMs - flashEndMs_) >= 0) {
        flashing_ = false;
        dirty_ = true;
    }
    if (dirty_ || (lit() && nowMs - sentMs_ >= kResendMs)) apply(nowMs);
}

void StatusLed::apply(uint32_t nowMs) {
    dirty_ = false;
    Rgb want = flashing_ ? flashColour_ : holding_ ? holdColour_ : Rgb{};
    bool on = lit();
    if (on) power_.holdFullBacklight(true);  // powered before it is told
    if (on || !(shown_ == want)) M5.Led.setAllColor(want.r, want.g, want.b);
    shown_ = want;
    sentMs_ = nowMs;
    if (!on) power_.holdFullBacklight(false);
}

}  // namespace roro
