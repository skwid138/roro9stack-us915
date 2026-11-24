#pragma once

#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "memory_room.h"
#include "app.h"
#include "apps/file_viewer.h"
#include "apps/maintenance_page.h"
#include "apps/note_editor.h"
#include "question.h"
#include "event_bus.h"
#include "file_list.h"
#include "line_editor.h"
#include "list_model.h"
#include "notice.h"
#include "services/clock_service.h"
#include "services/file_ops.h"
#include "services/storage_service.h"
#include "services/web_share.h"
#include "storage_mode.h"
#include "ui/theme.h"

namespace roro {

// The Storage App (docs/milestones/F1.md): the SD card's folders and files, one item at a time
// with a clipboard (Q131). Enter opens a folder, or a file in its viewer (Q134); Back goes up;
// c copy, x cut, v paste here, r rename, d delete, n new folder, i details, s sort. At the top of the card, the last row is Maintenance:
// usage, Storage Clean-up and erasing the card, behind a warning (Q128).
class StorageApp : public App {
   public:
    StorageApp(FileOps& ops, StorageService& storage, ClockService& clock, UpdateService& update, PowerService& power, EventBus& bus, WebShare& share)
        : ops_(ops), storage_(storage), bus_(bus), share_(share), maintenance_(ops, storage, clock, bus), viewer_(storage, update), noteEditor_(storage, clock, power) {}
    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return view_ == View::Name || view_ == View::Editor; }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    bool retainsContent() const override { return view_ == View::Viewer && viewer_.retains(); }
    void contentLost() override { viewer_.lost(); }
    void help(std::vector<KeyHelp>& out) const override;
    // A Sound File chosen: played by the Player (main.cpp sets it). "" or why not.
    std::function<std::string(const std::string& path)> openSound;
    // A gemini:// link on a .gmi page: the Gemini App opens it (set in main).
    void setOpenGemini(std::function<void(const std::string&)> f) { viewer_.openGemini = std::move(f); }
    const char* helpTitle() const override;

   private:
    using View = storage::View;  // lib/storage_model: and which of them is on top, layer()
    enum class Ask { Delete, Replace, Maintenance };
    enum class Wait { None, List, CountToDelete, CountForDetails, Work };  // what the running operation is for
    static constexpr int kRows = 8;
    static constexpr size_t kStartFloor = memory::floorFor(memory::cost::kFileApp);  // 16 KB (memory_room.h; was 55, Q136)

    struct Item {
        std::string path;
        bool folder = false;
        explicit operator bool() const { return !path.empty(); }
    };

    void open(const std::string& folder, const std::string& select = "");
    void onFinished(const FileOps::Status& s);
    bool onBrowseKey(const KeyEvent& e);
    bool onNameKey(const KeyEvent& e);
    bool onViewerKey(const KeyEvent& e);
    void onAnswer(const Question<Ask>::Answer& answer);
    storage::Layer layer() const;
    Item selected() const;  // empty on the Maintenance row or in an empty folder
    bool onMaintenanceRow() const { return cwd_ == "/" && rows_.selected() == static_cast<int>(list_.count()); }
    void paste(bool replace);
    void askDelete(const Item& item, uint32_t files, uint32_t bytes);
    void showDetails(const Item& item);
    bool work(const std::string& why, const std::string& selectAfter);  // an operation was asked for: did it start?
    void say(const std::string& text);
    void drawBrowse(Canvas& c);
    void drawProgress(Canvas& c);
    void drawShare(Canvas& c);  // `w`: the card in a browser on the same network (issue #88)

    FileOps& ops_;
    StorageService& storage_;
    EventBus& bus_;
    WebShare& share_;
    MaintenancePage maintenance_;
    FileViewer viewer_;
    NoteEditor noteEditor_;  // `e` in the text viewer (Q146)

    View view_ = View::Browse;
    std::string cwd_ = "/", want_ = "/";  // the folder on screen; the one being read
    files::FileList list_;
    files::FileSort sort_ = files::FileSort::Name;
    ListModel rows_{kRows};
    bool wantList_ = false, loaded_ = false, cardPresent_ = false;
    std::string selectAfter_;  // after the next listing: the name to select, or else the row
    int selectIndex_ = 0;

    Wait wait_ = Wait::None;
    uint32_t ticket_ = 0;  // the FileOps operation waited for
    uint32_t waitSinceMs_ = 0, lastDrawMs_ = 0;
    Item clip_, target_;  // the clipboard; what a dialog, the editor or the details are about
    bool cut_ = false;
    Question<Ask> ask_;
    std::string question_;  // what ask_ says
    LineEditor editor_{60};
    bool renaming_ = false;  // Name view: renaming target_, or else a new folder
    bool pasting_ = false;   // the operation running came from v: it may ask to replace
    std::vector<std::string> details_;
    int detailsTop_ = 0;
    Notice notice_;
};

}  // namespace roro
