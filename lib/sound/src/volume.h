#pragma once

#include <cstdint>

namespace roro::sound {

// The Volume: how loud every sound of the device is, 0 (silent) to 10.
constexpr int kLoudest = 10;
// Tones' channels are 10 dB down (platform/audio.h): at 8 a beep is as loud as every sound was before there was a
// Volume (the speaker's 64 at full channel), and music 10 dB louder.
constexpr int kUsualVolume = 8;

// The speaker's master volume for a level. M5Unified counts it squared, so the steps grow by a
// constant ratio: 5 dB each, from -49 dB at 1 to -4 dB at 10. The top is four fifths of the speaker's
// all, where the small speaker starts to distort.
uint8_t speakerVolume(int level);

// One step quieter (direction < 0) or louder, never past 0 or kLoudest.
int stepped(int level, int direction);

}  // namespace roro::sound
