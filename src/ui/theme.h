#pragma once

#include <cstdint>

#include "palette.h"

namespace roro::theme {

// The colours every screen draws with: the theme chosen in the Settings (issue #10, lib/ui's
// palette.h), set at boot and whenever it changes. They read as constants, and are references into
// the palette in use, so a draw after apply() is in the new colours.
inline ui::Palette current = ui::palette(0, false);
inline void apply(const ui::Palette& p) { current = p; }

inline const uint16_t& kBackground = current.background;
inline const uint16_t& kText = current.text;
inline const uint16_t& kAccent = current.accent;       // what is chosen, what is live
inline const uint16_t& kOnAccent = current.onAccent;   // text and pictures on an accent fill
inline const uint16_t& kSelection = current.accent;    // behind a selected row, whose text is kOnAccent
inline const uint16_t& kMuted = current.muted;
inline const uint16_t& kFaint = current.faint;         // grid lines, what stays behind
inline const uint16_t& kBar = current.bar;             // Status Bar background
inline const uint16_t& kBarMuted = current.barMuted;   // what is idle, on the bar
inline const uint16_t& kWarning = current.warning;
inline const uint16_t& kMessage = current.message;     // someone wrote
inline const uint16_t& kGood = current.good;           // a Fix, the best of a set
inline const uint16_t& kRed = current.red;             // these three: to tell things apart
inline const uint16_t& kYellow = current.yellow;
inline const uint16_t& kViolet = current.violet;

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
