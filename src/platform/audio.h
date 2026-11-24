#pragma once

#include <cstdint>

namespace roro::audio {

// The speaker mixes eight channels. These two are kept for the device's own sounds, so a Game's tune,
// whose channel is turned down under its beeps, never lends one of them its volume.
constexpr int kAlertChannel = 7;  // a Notification's tone
constexpr int kClickChannel = 6;  // the Volume keys' click
constexpr int kPlayerChannel = 2;  // the Player's Sound Files

// A tone (a beep, a Toast's, the Volume's click) is a full-scale square wave, about 10 dB louder than music at the
// same setting: tones' channels are turned 10 dB down (counted squared: 145 of 255), the Player's stays whole, and
// the Volume's usual level is two steps up, so a tone sounds as it did and music 10 dB louder (issue: the Player
// was "way too low compared to the beeps").
constexpr uint8_t kToneVolume = 145;

// Every channel at its level, then the Volume: at the start, before any sound.
void begin(int level);

// The Volume (0 to 10) as the speaker's master volume: every channel, every sound, follows it.
void setVolume(int level);

// The click a Volume key makes, at the level just set: none when muted.
void click();

}  // namespace roro::audio
