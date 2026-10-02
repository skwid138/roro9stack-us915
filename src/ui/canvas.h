#pragma once

#include <M5GFX.h>

namespace roro {

// The off-screen frame Apps draw into (full M5GFX drawing API). It's pushed to the display in one
// transfer, so the screen never shows a half-drawn frame.
class Canvas : public M5Canvas {
   public:
    using M5Canvas::M5Canvas;
};

}  // namespace roro
