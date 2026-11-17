#pragma once

#include "app.h"
#include "app_keys.h"
#include "app_manager.h"
#include "grid_model.h"
#include "list_model.h"
#include "settings.h"
#include "ui/theme.h"

#include <utility>
#include <vector>

namespace roro {

// Home screen: the folders as a grid of large icons, each with its name, or as a list
// of names (Settings > Display > Launcher); a folder shows its Apps the same way (docs/milestones/U2.md).
// Select opens one, Back leaves a folder. An App with something going on has a dot on its tile, and
// so has its folder (App::badge, issue #9). Each level remembers its choice while the device is on.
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
    // Four tiles a screen, each a large icon with its name beside it (docs/milestones/U2.md, Q365, Q366).
    static constexpr int kCols = 2, kRows = 2;
    static constexpr int kTileW = theme::kWidth / kCols, kTileH = theme::kContent.h / kRows;

    bool asList() const { return settings_ && settings_->getBool(Setting::LauncherList); }
    uint32_t badges() const;  // one bit a tile
    void drawGrid(Canvas& c);
    void choose(int index);  // in both views, remembered for the level shown

    AppManager* manager_ = nullptr;
    const Settings* settings_ = nullptr;
    // One selection, kept in both: the view can change in the Settings.
    ListModel list_{theme::kContent.h / theme::kLineHeight};
    GridModel grid_{kCols, kRows};
    std::vector<LauncherEntry> entries_;  // of the level shown
    std::vector<std::pair<const FolderInfo*, int>> chosen_;  // a level's last choice (nullptr: the top)
    uint32_t badges_ = 0;
};

}  // namespace roro
