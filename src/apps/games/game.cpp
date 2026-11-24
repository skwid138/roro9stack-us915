#include "apps/games/game.h"

#include <cmath>
#include <M5Unified.h>

#include <algorithm>

#include "ui/fonts.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/audio.h"
#include "platform/clock.h"

namespace roro {

namespace {
constexpr float kLeanSeconds = 0.06f;  // how fast the reading follows the hand
constexpr float kImuEvery = 0.01f;     // seconds between two readings: the sensor gives 100 a second
}  // namespace

void drawBanner(Canvas& c, const std::string& title, const std::string& detail) {
    const auto& area = theme::kContent;
    const int w = 150, h = detail.empty() ? 24 : 40, x = (area.w - w) / 2, y = area.y + (area.h - h) / 2;
    c.fillRect(x, y, w, h, theme::kBackground);
    c.drawRect(x, y, w, h, theme::kAccent);
    c.setTextDatum(top_center);
    c.setFont(&fonts::bold);
    c.setTextColor(theme::kText);
    c.drawString(title.c_str(), area.w / 2, y + 5);
    if (!detail.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString(detail.c_str(), area.w / 2, y + 21);
    }
    c.setTextDatum(top_left);
}

void quietTune() {
    M5.Speaker.stop(kTuneChannel);
    M5.Speaker.setChannelVolume(kTuneChannel, audio::kToneVolume);  // a tone on any free channel is as the others
}

void Tilt::read() {
    if (!M5.Imu.update()) return;
    auto data = M5.Imu.getImuData();
    float g = std::sqrt(data.accel.x * data.accel.x + data.accel.y * data.accel.y + data.accel.z * data.accel.z);
    if (g < 0.5f || g > 1.5f) return;  // a shake, not a lean
    float k = std::min(1.0f, kImuEvery / kLeanSeconds);
    lean += k * (data.accel.x / g - lean);
    pitch += k * (data.accel.y / g - pitch);
}

void Tilt::setLevel() {
    for (int i = 0; i < 20 && !M5.Imu.update(); i++) delayMs(2);  // a fresh reading
    auto data = M5.Imu.getImuData();
    float g = std::sqrt(data.accel.x * data.accel.x + data.accel.y * data.accel.y + data.accel.z * data.accel.z);
    lean = level = g > 0.5f ? data.accel.x / g : 0;
    pitch = pitchLevel = g > 0.5f ? data.accel.y / g : 0;
}

}  // namespace roro
