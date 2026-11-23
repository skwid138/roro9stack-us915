#pragma once

#include <cstdint>
#include <vector>

#include "app.h"
#include "event_bus.h"
#include "key_value_store.h"
#include "list_model.h"
#include "ui/status_led.h"
#include "ui/theme.h"

namespace roro {

// The LED: a colour (presets, or red, green and blue) and a brightness, lit while the App is open. The
// backlight is at 100% meanwhile, the LED being powered through its switch (ui/status_led.h). What was
// chosen is kept for next time.
class LedApp : public App {
   public:
    LedApp(StatusLed& led, KeyValueStore& store, EventBus& bus) : led_(led), store_(store), bus_(bus) {}
    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    bool keepsScreenOn() const override { return on_; }  // an Off screen would cut the LED's power

   private:
    enum Row { Light, Colour, Red, Green, Blue, Brightness, Test, RowCount };
    void adjust(int direction);
    void show();
    void save();
    int preset() const;  // the preset the colour is, or -1

    StatusLed& led_;
    KeyValueStore& store_;
    EventBus& bus_;
    ListModel rows_{theme::kContent.h / theme::kLineHeight};
    bool on_ = true;
    int rgb_[3] = {255, 255, 255};
    int percent_ = 50;
};

}  // namespace roro
