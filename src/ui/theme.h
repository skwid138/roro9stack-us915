#pragma once

#include <cstdint>

namespace roro::theme {

// The website's palette (site/static/css/site.css, its dark side), as RGB565. Every one is a colour
// the 8-bit frame buffer (RGB332) holds exactly, so what is asked for is what is shown.
constexpr uint16_t kBackground = 0x0000;
constexpr uint16_t kText = 0xFFFF;
constexpr uint16_t kAccent = 0x06DF;     // cyan, #00dbff: what is chosen, what is live
constexpr uint16_t kOnAccent = 0x000A;   // dark blue, #000055: text and pictures on a cyan fill
constexpr uint16_t kSelection = kAccent; // behind a selected row, whose text is kOnAccent
constexpr uint16_t kMuted = 0x9495;      // grey, #9292aa: between the website's two
constexpr uint16_t kFaint = 0x4A4A;      // slate, #494955: grid lines, what stays behind
constexpr uint16_t kBar = kFaint;        // Status Bar background
constexpr uint16_t kBarMuted = 0xB5B5;   // light grey, #b6b6aa: what is idle, on the bar
constexpr uint16_t kWarning = 0xFC80;    // orange, #ff9200
constexpr uint16_t kMessage = 0xFC9F;    // pink, #ff92ff: someone wrote
constexpr uint16_t kGood = 0x4ECA;       // green, #49db55: a Fix, the best of a set (not on the website)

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
