#pragma once

#include "app_manager.h"
#include "canvas.h"
#include "widgets.h"

namespace roro {

// Composes the frame (Status Bar, foreground App, Toast) off-screen and pushes it to the display.
class Screen {
   public:
    bool begin();  // allocates the frame buffer (~32 KB at 8-bit colour)
    // A question the device itself asks, over whatever App is open (issue #52).
    struct Question {
        std::string title, message;
        const DialogModel* dialog;
        std::string big = {};  // under the message, large: a PIN to copy (Q322)
    };
    // volume: the Volume just set, shown over everything for a moment; -1 for none.
    void render(AppManager& apps, const StatusInfo& status, const Toast* toast, const Question* question = nullptr, int volume = -1);
    // Takes over the screen while a Firmware Update is received or about to restart.
    void renderUpdate(const std::string& title, const std::string& detail, int percent);
    Canvas& canvas() { return canvas_; }
    // The colours changed: an App that keeps what it drew has to draw it all again.
    void invalidate() { lost_ = true; }

   private:
    Canvas canvas_;
    const App* lastApp_ = nullptr;  // for an App that keeps what it drew (App::retainsContent)
    bool lost_ = true, overlayWas_ = false;
};

}  // namespace roro
