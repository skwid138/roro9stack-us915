#pragma once

#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "app_manager.h"
#include "dialog_model.h"
#include "event_bus.h"
#include "line_editor.h"
#include "list_model.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/storage_service.h"
#include "settings_menu.h"
#include "ui/theme.h"

namespace roro {

struct SettingsAppDeps {
    Settings& settings;
    EventBus& bus;
    AppManager& apps;
    BatteryService& battery;
    StorageService& storage;
    ClockService& clock;
};

// Settings: every user-facing setting, plus the Storage and About pages.
class SettingsApp : public App {
   public:
    explicit SettingsApp(const SettingsAppDeps& deps) : d_(deps), menu_(deps.settings) {}
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    bool textEntryActive() const override { return page_ == Page::Text; }
    void draw(Canvas& c) override;

   private:
    enum class Page { Menu, Text, Choice, Storage, About };

    bool onMenuKey(const KeyEvent& e);
    bool onTextKey(const KeyEvent& e);
    bool onChoiceKey(const KeyEvent& e);
    bool onStorageKey(const KeyEvent& e);
    bool onAboutKey(const KeyEvent& e);
    void warn(const std::string& text);
    std::vector<std::string> storageLines() const;
    std::vector<std::string> aboutLines() const;

    SettingsAppDeps d_;
    SettingsMenu menu_;
    Page page_ = Page::Menu;
    ListModel list_{theme::kContent.h / theme::kLineHeight};
    ListModel choices_{theme::kContent.h / theme::kLineHeight};
    LineEditor editor_{39};
    std::unique_ptr<DialogModel> eraseDialog_;
    int editingRow_ = 0;
    uint32_t lastRefreshMs_ = 0;
};

}  // namespace roro
