#pragma once

namespace roro::audio {

// The speaker mixes eight channels. These two are kept for the device's own sounds, so a Game's tune,
// whose channel is turned down under its beeps, never lends one of them its volume.
constexpr int kAlertChannel = 7;  // a Notification's tone
constexpr int kClickChannel = 6;  // the Volume keys' click
constexpr int kPlayerChannel = 2;  // the Player's Sound Files

// The Volume (0 to 10) as the speaker's master volume: every channel, every sound, follows it.
void setVolume(int level);

// The click a Volume key makes, at the level just set: none when muted.
void click();

}  // namespace roro::audio
