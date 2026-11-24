#pragma once

#include <cstdint>

namespace roro {

// Logical keys, already translated from the physical keyboard (Fn combos, Esc position, etc.).
enum class Key : uint8_t {
    Char,  // a printable character in `ch` (Unicode code point, accents already composed)
    Up,
    Down,
    Left,
    Right,
    Select,
    Back,
    Home,
    Tab,
    Delete,
    Help,  // Fn+h anywhere, or ? outside Text Entry: the keys of this screen (issue #69)
    Screenshot,  // Fn+p anywhere: the screen as a PNG on the card (issue #83). Never reaches an App
    VolumeDown,  // Fn+- anywhere, the screen off too: the Volume a step quieter. Never reaches an App
    VolumeUp,    // Fn+= anywhere: a step louder
    PlayPause,   // Fn+space anywhere, the screen off too: the Player paused, or playing on. Never reaches an App
    Notifications,  // Fn+n anywhere: the Notifications App, or back from it. Never reaches an App
};

struct KeyEvent {
    Key key = Key::Char;
    uint32_t ch = 0;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;

    static KeyEvent of(Key key) {
        KeyEvent e;
        e.key = key;
        return e;
    }

    static KeyEvent character(uint32_t codePoint) {
        KeyEvent e;
        e.ch = codePoint;
        return e;
    }
};

}  // namespace roro
