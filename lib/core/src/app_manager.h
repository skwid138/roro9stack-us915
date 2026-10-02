#pragma once

#include <vector>

#include "app.h"

namespace roro {

struct AppInfo {
    const char* id;
    const char* title;
    bool hidden;  // not listed in the Launcher, but can still be opened
    App* app;
};

// Owns which App is in the foreground and routes keys. Home always returns to the Launcher;
// Back is offered to the App first and returns to the Launcher if the App doesn't consume it.
class AppManager {
   public:
    explicit AppManager(App& launcher);

    void registerApp(const AppInfo& info);
    std::vector<const AppInfo*> visibleApps() const;

    void begin();
    bool open(const char* id);
    void home();

    void handleKey(const KeyEvent& event);
    void update(uint32_t nowMs) { foreground_->update(nowMs); }

    App& foreground() const { return *foreground_; }

    // True once after the screen needs redrawing (App switch, or the App asked for it).
    bool takeRedraw();

   private:
    void switchTo(App& app);

    App& launcher_;
    App* foreground_;
    std::vector<AppInfo> apps_;
    bool redraw_ = true;
};

}  // namespace roro
