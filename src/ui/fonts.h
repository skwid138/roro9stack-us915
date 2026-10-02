#pragma once

#include <M5GFX.h>

namespace roro {

namespace fontdata {
extern const uint8_t _6x13_tf[];
extern const uint8_t _6x13B_tf[];
extern const uint8_t _5x8_tf[];
}  // namespace fontdata

// Latin-1 bitmap fonts (accented letters included).
namespace fonts {
inline const lgfx::U8g2font body(fontdata::_6x13_tf);   // 6x13
inline const lgfx::U8g2font bold(fontdata::_6x13B_tf);  // 6x13 bold
inline const lgfx::U8g2font small(fontdata::_5x8_tf);   // 5x8, Status Bar
}  // namespace fonts

}  // namespace roro
