#pragma once

#include <cstdint>

namespace roro::theme {

// RGB565
constexpr uint16_t kBackground = 0x0000;
constexpr uint16_t kText = 0xFFFF;
constexpr uint16_t kMuted = 0x8410;      // grey
constexpr uint16_t kAccent = 0x2CBF;     // teal-blue
constexpr uint16_t kSelection = 0x1A6F;  // darker accent behind selected rows
constexpr uint16_t kBar = 0x2104;        // Status Bar background
constexpr uint16_t kWarning = 0xFC60;    // orange
constexpr uint16_t kMessage = 0x3666;    // green

constexpr int kWidth = 240;
constexpr int kHeight = 135;
constexpr int kStatusBarHeight = 11;
constexpr int kLineHeight = 13;  // body font

struct Rect {
    int x, y, w, h;
};

// Where Apps draw: everything below the Status Bar.
constexpr Rect kContent{0, kStatusBarHeight + 1, kWidth, kHeight - kStatusBarHeight - 1};

}  // namespace roro::theme
