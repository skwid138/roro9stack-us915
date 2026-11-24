#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "app.h"
#include "list_model.h"
#include "services/player_service.h"
#include "ui/theme.h"

namespace roro {

class StorageService;

// The Player (CONTEXT.md): a folder of Sound Files, from /music down, and Now Playing. Playing is the Player
// Service's: it goes on after the App is left. The folder is listed, and each file's title and length read,
// on the storage task, while the list is already shown.
class PlayerApp : public App {
   public:
    PlayerApp(PlayerService& player, StorageService& storage) : player_(player), storage_(storage) {}
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override { return view_ == View::Now ? "Now Playing" : "Player"; }
    bool badge() const override { return player_.active(); }

    // From the Storage App: a Sound File played, then the rest of its folder; the App shows it playing.
    std::string openFile(const std::string& path);

   private:
    enum class View : uint8_t { Folder, Now };
    struct FileInfo {
        bool read = false;
        std::string title;  // empty: the file's name
        uint32_t ms = 0;
        std::string why;  // "" when it plays
    };
    // What the storage task gives back: under its own lock, taken by the main loop.
    struct Pending {
        std::mutex lock;
        bool listed = false, listOk = false;
        std::vector<PlayerService::Entry> entries;
        std::string infoName;
        FileInfo info;
        bool infoDone = false;
    };

    void list(const std::string& folder, const std::string& select = "");
    void readNextInfo();
    bool onFolderKey(const KeyEvent& e);
    bool onNowKey(const KeyEvent& e);
    void drawFolder(Canvas& c);
    void drawNow(Canvas& c);
    int resumeRows() const { return showResume_ ? 1 : 0; }
    const PlayerService::Entry* entryAt(int row) const;  // nullptr for the Resume row

    PlayerService& player_;
    StorageService& storage_;
    View view_ = View::Folder;
    std::string cwd_ = PlayerService::kMusicFolder;
    std::string selectAfter_;  // the name to select once listed
    std::vector<PlayerService::Entry> entries_;
    std::map<std::string, FileInfo> info_;  // by name, in cwd_
    std::shared_ptr<Pending> pending_;
    bool listing_ = false, listOk_ = true, readingInfo_ = false, showResume_ = false;
    std::string message_;  // a refusal, shown under the list until the next key
    ListModel rows_{(theme::kContent.h - 12) / theme::kLineHeight};  // under the folder's path
    uint32_t lastDrawMs_ = 0;
    PlayerService::Mode lastMode_ = PlayerService::Mode::Stopped;
};

}  // namespace roro
