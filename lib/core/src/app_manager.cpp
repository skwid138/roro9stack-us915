#include "app_manager.h"

#include "app_keys.h"

#include <cstring>

namespace roro {

AppManager::AppManager(App& launcher) : launcher_(launcher), foreground_(&launcher) {}

void AppManager::registerApp(const AppInfo& info) { apps_.push_back(info); }

std::vector<const AppInfo*> AppManager::visibleApps() const {
    std::vector<const AppInfo*> visible;
    for (auto& info : apps_)
        if (!info.hidden) visible.push_back(&info);
    return visible;
}

bool LauncherEntry::badge() const {
    if (app) return app->app->badge();
    for (auto* a : apps)
        if (a->app->badge()) return true;
    return false;
}

void AppManager::registerFolder(const FolderInfo& info) { folders_.push_back(info); }

int AppManager::folderIndex(const char* id) const {
    if (!id) return -1;
    for (size_t i = 0; i < folders_.size(); ++i)
        if (std::strcmp(folders_[i].id, id) == 0) return static_cast<int>(i);
    return -1;
}

// The top level: the folders, then the Apps outside any, each in the order they were registered.
std::vector<LauncherEntry> AppManager::entries() const {
    std::vector<LauncherEntry> out;
    if (folder_ >= 0) {
        for (auto& info : apps_)
            if (!info.hidden && folderIndex(info.folder) == folder_) out.push_back({nullptr, &info, {}});
        return out;
    }
    for (auto& f : folders_) {
        LauncherEntry e{&f, nullptr, {}};
        for (auto& info : apps_)
            if (!info.hidden && folderIndex(info.folder) == static_cast<int>(&f - folders_.data())) e.apps.push_back(&info);
        if (!e.apps.empty()) out.push_back(std::move(e));  // an empty folder isn't shown
    }
    for (auto& info : apps_)
        if (!info.hidden && folderIndex(info.folder) < 0) out.push_back({nullptr, &info, {}});
    return out;
}

bool AppManager::enterFolder(const char* id) {
    int i = folderIndex(id);
    if (i < 0 || modal_) return false;
    folder_ = i;
    levelChanged();
    return true;
}

void AppManager::leaveFolder() {
    if (folder_ < 0) return;
    folder_ = -1;
    levelChanged();
}

const AppInfo* AppManager::takeReturning() {
    const AppInfo* app = returning_ < 0 ? nullptr : &apps_[returning_];
    returning_ = -1;
    return app;
}

void AppManager::levelChanged() {
    help_.close();
    if (foreground_ == &launcher_) launcher_.onEnter();
    redraw_ = true;
}

void AppManager::begin() {
    foreground_ = &launcher_;
    launcher_.onEnter();
    redraw_ = true;
}

App* AppManager::find(const char* id) const {
    for (auto& info : apps_)
        if (std::strcmp(info.id, id) == 0) return info.app;
    return nullptr;
}

bool AppManager::open(const char* id) {
    App* app = find(id);
    if (!app || modal_) return false;
    visiting_ = nullptr;
    switchTo(*app);
    return true;
}

bool AppManager::visit(const char* id) {
    App* app = find(id);
    if (!app || modal_) return false;
    if (foreground_ == app) {
        if (visiting_ == app) back();  // the same visit again: back where it came from
        return true;
    }
    App* from = foreground_;
    int folder = folder_;
    switchTo(*app);
    visiting_ = app;
    visitedFrom_ = from;
    visitedFolder_ = folder;
    return true;
}

void AppManager::home() {
    if (modal_) return;
    visiting_ = nullptr;
    bool inFolder = folder_ >= 0;
    folder_ = -1;
    if (foreground_ == &launcher_) {
        if (inFolder) levelChanged();
    } else {
        switchTo(launcher_);
    }
}

void AppManager::back() {
    if (modal_ || foreground_ == &launcher_) return;
    if (visiting_ && foreground_ == visiting_) {
        visiting_ = nullptr;
        folder_ = visitedFolder_;
        switchTo(*visitedFrom_);
        return;
    }
    visiting_ = nullptr;
    for (size_t i = 0; i < apps_.size(); ++i)
        if (apps_[i].app == foreground_) {
            folder_ = folderIndex(apps_[i].folder);
            returning_ = static_cast<int>(i);
        }
    switchTo(launcher_);
}

bool AppManager::openModal(const char* id) {
    App* app = find(id);
    if (!app) return false;
    visiting_ = nullptr;
    switchTo(*app);
    modal_ = true;
    return true;
}

void AppManager::endModal() {
    modal_ = false;
    switchTo(launcher_);
}

void AppManager::handleKey(const KeyEvent& event) {
    if (help_.isOpen()) {  // scrolls or closes; nothing reaches the App, Home included
        help_.onKey(event);
        redraw_ = true;
        return;
    }
    if (event.key == Key::Help) {
        std::vector<KeyHelp> rows;
        foreground_->help(rows);
        rows.push_back({"Everywhere", nullptr});
        keys::add(rows, keys::kEverywhere);
        const char* scope = foreground_->helpTitle();
        const char* app = foregroundTitle();
        help_.open(scope ? scope : app ? app : "Launcher", std::move(rows));
        redraw_ = true;
        return;
    }
    if (modal_) {
        foreground_->onKey(event);
        return;
    }
    if (event.key == Key::Home) {
        home();
        return;
    }
    bool consumed = foreground_->onKey(event);
    if (!consumed && event.key == Key::Back) back();
}

std::string AppManager::commandFor(const char* id) {
    std::string command;
    for (const char* p = id; *p && *p != '-'; p++) command += *p;
    if (!command.empty() && command[0] >= 'a' && command[0] <= 'z') command[0] = static_cast<char>(command[0] - 'a' + 'A');
    return command;
}

const AppInfo* AppManager::byCommand(const std::string& command) const {
    for (auto& info : apps_)
        if (!info.hidden && commandFor(info.id) == command) return &info;
    return nullptr;
}

const char* AppManager::foregroundTitle() const {
    if (foreground_ == &launcher_) return folder_ < 0 ? nullptr : folders_[folder_].title;
    for (auto& info : apps_)
        if (info.app == foreground_) return info.title;
    return nullptr;
}

bool AppManager::takeRedraw() {
    bool r = redraw_ | foreground_->consumeRedraw();
    redraw_ = false;
    return r;
}

void AppManager::switchTo(App& app) {
    help_.close();  // an App opened from elsewhere (a Notification, a command): its keys, not the last one's
    if (&app == foreground_) return;
    foreground_->onExit();
    foreground_ = &app;
    foreground_->onEnter();
    redraw_ = true;
}

}  // namespace roro
