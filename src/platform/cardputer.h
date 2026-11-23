#pragma once

#include <M5Unified.h>

#include "platform/keyboard/Keyboard.h"

namespace roro::cardputer {

// The board, as M5Cardputer's begin() and update() handled it: M5Unified for the display, speaker, IMU
// and I2C, and the keyboard (platform/keyboard/, M5Cardputer's own code).
Keyboard_Class& keyboard();
void begin(m5::M5Unified::config_t config);
void update();

}  // namespace roro::cardputer
