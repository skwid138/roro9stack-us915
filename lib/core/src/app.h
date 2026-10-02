#pragma once

#include "key_event.h"

namespace roro {

class Canvas;  // provided by the widget kit

// A foreground, user-facing program (see CONTEXT.md). Exactly one App is on screen at a time.
class App {
   public:
    virtual ~App() = default;

    virtual void onEnter() {}
    virtual void onExit() {}

    // Return true if the key was consumed. An unconsumed Back leaves the App.
    virtual bool onKey(const KeyEvent& event) {
        (void)event;
        return false;
    }

    virtual void draw(Canvas& canvas) = 0;

    void requestRedraw() { redraw_ = true; }

    bool consumeRedraw() {
        bool r = redraw_;
        redraw_ = false;
        return r;
    }

   private:
    bool redraw_ = false;
};

}  // namespace roro
