#pragma once

#include <cstdint>

#include <string>
#include <vector>

#include "app.h"

namespace roro {

struct AppInfo {
    const char* id;
    const char* title;
    bool hidden;  // not listed in the Launcher, but can still be opened
    App* app;
    const uint8_t* icon = nullptr;  // the Launcher's picture of it (ui/icons.h); none: its first letter
    const char* folder = nullptr;   // the Launcher's folder it is in (docs/milestones/U2.md); none: the top level
};

// A folder of the Launcher (U2): a tile at the top level that opens on its Apps.
struct FolderInfo {
    const char* id;
    const char* title;
    const uint8_t* icon = nullptr;
};

// One tile of the Launcher: a folder, or an App.
struct LauncherEntry {
    const FolderInfo* folder;  // exactly one of the two
    const AppInfo* app;
    const char* title() const { return folder ? folder->title : app->title; }
    const uint8_t* icon() const { return folder ? folder->icon : app->icon; }
    bool badge() const;  // the App's dot; a folder's: any of its Apps'
    std::vector<const AppInfo*> apps;  // a folder's
};

// Owns which App is in the foreground and routes keys. Home always returns to the Launcher;
// Back is offered to the App first and returns to the Launcher if the App doesn't consume it.
class AppManager {
   public:
    explicit AppManager(App& launcher);

    void registerApp(const AppInfo& info);
    std::vector<const AppInfo*> visibleApps() const;

    // The folders (U2): the top level lists them and the Apps outside any, in the order they were
    // registered; a folder lists its visible Apps. Back leaves a folder, Home leaves any.
    void registerFolder(const FolderInfo& info);
    std::vector<LauncherEntry> entries() const;  // of the folder open, or the top level
    const FolderInfo* openFolder() const { return folder_ < 0 ? nullptr : &folders_[folder_]; }
    bool enterFolder(const char* id);
    void leaveFolder();
    // The App that Back just left, to be chosen in its folder; nullptr after the first call.
    const AppInfo* takeReturning();

    void begin();
    bool open(const char* id);  // refused while a modal App runs
    void home();  // the Launcher's top level
    void back();  // from an App to the Launcher, in the App's folder; from a visit, where it was made from

    // An App opened over the screen in front (the Notifications, Fn+n): Back, or the same visit again,
    // returns to that screen, an App or the Launcher's level, instead of the App's folder. Opening
    // another App, or Home, forgets where the visit came from. Refused while a modal App runs.
    bool visit(const char* id);

    // A modal App (e.g. the first-boot wizard) can't be left with Home or Back: those keys go to it,
    // and it ends itself with endModal(), which returns to the Launcher.
    bool openModal(const char* id);
    void endModal();

    void handleKey(const KeyEvent& event);
    void update(uint32_t nowMs) { foreground_->update(nowMs); }

    // The command that opens an App from the consoles and the Shell (issue #67): its id with a
    // capital letter, up to the first dash. "notes" is Notes, "wifi-tools" is Wifi. The capital says
    // "an App", where every command of the firmware is in small letters.
    static std::string commandFor(const char* id);
    // The App that command names, among the ones the Launcher lists; nullptr if there's none.
    const AppInfo* byCommand(const std::string& command) const;

    App& foreground() const { return *foreground_; }
    const char* foregroundTitle() const;  // nullptr for the Launcher's top level; a folder's name in it

    // The help panel (Fn+h): open, it takes every key, and the App sees none of them.
    const HelpModel& help() const { return help_; }

    // True once after the screen needs redrawing (App switch, or the App asked for it).
    bool takeRedraw();

   private:
    void switchTo(App& app);
    void levelChanged();  // the Launcher shows another level
    App* find(const char* id) const;
    int folderIndex(const char* id) const;  // -1: none

    App& launcher_;
    App* foreground_;
    std::vector<AppInfo> apps_;
    std::vector<FolderInfo> folders_;
    int folder_ = -1;            // the one open in the Launcher
    int returning_ = -1;         // the App Back just left, in apps_
    App* visiting_ = nullptr;    // the App a visit opened, while it is in front
    App* visitedFrom_ = nullptr;  // and the screen it was opened over
    int visitedFolder_ = -1;
    HelpModel help_;
    bool redraw_ = true;
    bool modal_ = false;
};

}  // namespace roro
