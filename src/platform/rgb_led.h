#pragma once

#include <cstdint>

namespace roro {

// The WS2812 LED (GPIO 21, powered with the backlight), as Arduino's rgbLedWrite() drove it: one colour,
// sent through ESP-IDF's RMT driver.
void rgbLed(int pin, uint8_t red, uint8_t green, uint8_t blue);

}  // namespace roro
