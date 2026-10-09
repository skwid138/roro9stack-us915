#pragma once

#include "app.h"
#include "app_keys.h"
#include "app_manager.h"
#include "grid_model.h"
#include "list_model.h"
#include "settings.h"
#include "ui/theme.h"

namespace roro {

// Home screen: the visible Apps as a grid of icons, with the selected one's name under it, or as
// a list of names (Settings > Display > Launcher). Select opens one. An App with something going on has a
// dot on its tile (App::badge, issue #9).
class LauncherApp : public App {
   public:
    void setManager(AppManager& manager) { manager_ = &manager; }
    void setSettings(const Settings& settings) { settings_ = &settings; }
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override { keys::add(out, keys::kLauncher); }

   private:
    static constexpr int kCols = 4, kRows = 3;
    static constexpr int kTileW = theme::kWidth / kCols, kTileH = 36;

    bool asList() const { return settings_ && settings_->getBool(Setting::LauncherList); }
    uint32_t badges() const;  // one bit a visible App
    void drawGrid(Canvas& c);

    AppManager* manager_ = nullptr;
    const Settings* settings_ = nullptr;
    // One selection, kept in both: the view can change in the Settings.
    ListModel list_{theme::kContent.h / theme::kLineHeight};
    GridModel grid_{kCols, kRows};
    uint32_t badges_ = 0;
};

}  // namespace roro
