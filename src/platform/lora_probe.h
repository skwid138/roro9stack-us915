#pragma once

#include <Print.h>

namespace roro {

// `lora probe` (M3 step 1, Q91): finds the SX1262 on the Cap and how its oscillator and antenna
// switch are wired, by measuring. Receive only; leaves the radio asleep.
void loraProbe(Print& out);

}  // namespace roro
