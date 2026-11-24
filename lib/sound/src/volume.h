#pragma once

#include <cstdint>

namespace roro::sound {

// The Volume: how loud every sound of the device is, 0 (silent) to 10.
constexpr int kLoudest = 10;
constexpr int kUsualVolume = 6;  // the speaker's own default, as every sound had before there was a Volume

// The speaker's master volume for a level. M5Unified counts it squared, so the steps grow by a
// constant ratio: 5 dB each, from -49 dB at 1 to -4 dB at 10. The top is four fifths of the speaker's
// all, where the small speaker starts to distort; 6 is the 64 every sound had before.
uint8_t speakerVolume(int level);

// One step quieter (direction < 0) or louder, never past 0 or kLoudest.
int stepped(int level, int direction);

}  // namespace roro::sound
