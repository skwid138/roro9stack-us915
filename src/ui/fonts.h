#pragma once

#include <M5GFX.h>

namespace roro {

namespace fontdata {
extern const uint8_t _6x13_tf[];
extern const uint8_t _6x13B_tf[];
extern const uint8_t _5x8_tf[];
extern const uint8_t _4x6_tf[];
extern const uint8_t _6x10_tf[];
extern const uint8_t _9x15_tf[];
}  // namespace fontdata

// Latin-1 bitmap fonts (accented letters included).
namespace fonts {
inline const lgfx::U8g2font body(fontdata::_6x13_tf);   // 6x13
inline const lgfx::U8g2font bold(fontdata::_6x13B_tf);  // 6x13 bold
inline const lgfx::U8g2font small(fontdata::_5x8_tf);   // 5x8, Status Bar
inline const lgfx::U8g2font tiny(fontdata::_4x6_tf);    // 4x6: the terminal's smallest (issue #2)
inline const lgfx::U8g2font medium(fontdata::_6x10_tf); // 6x10
inline const lgfx::U8g2font large(fontdata::_9x15_tf);  // 9x15
}  // namespace fonts

}  // namespace roro
