#pragma once


#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps/image_pane.h"
#include "apps/page_file.h"
#include "ui/gemtext_view.h"
#include "question.h"
#include "key_help.h"
#include "key_event.h"
#include "list_model.h"
#include "notice.h"
#include "services/storage_service.h"
#include "services/update_service.h"
#include "text_pager.h"
#include "ui/canvas.h"
#include "ui/theme.h"
#include "platform/card.h"

namespace roro {

// Looks inside a file for the Storage App (F1, Q134), by type: text read as it's scrolled, a hex
// dump, a Capture's packets, a Track's summary, an Update File's version and whether it's
// genuine; Gemtext (.gmi) drawn as a page (CONTEXT.md: Gemtext), v showing its source and its bytes.
// Tab switches to the text or the hex of the same file. Nothing here changes a file.
class FileViewer {
   public:
    FileViewer(StorageService& storage, UpdateService& update)
        : storage_(storage), update_(update), image_(storage), page_(storage) {}

    void open(const std::string& path, uint32_t size);
    void close();
    bool onKey(const KeyEvent& e);  // false: leave the viewer
    void help(std::vector<KeyHelp>& out) const;
    bool update(uint32_t nowMs);    // true: draw again
    void draw(Canvas& c);

    // For `e` in the Storage App: is this a text small enough to edit (Q146)? And a line to say why not.
    bool showingText() const { return mode_ == Mode::Text || mode_ == Mode::Page; }
    uint32_t editAt();  // where the screen is in the file, for the editor to open there
    const std::string& path() const { return path_; }
    uint32_t size() const { return size_; }
    void say(const std::string& text);
    // A picture is drawn once and kept on the screen (App::retainsContent).
    bool retains() const { return mode_ == Mode::Image; }
    void lost() { image_.lost(); }

    // A gemini:// link followed on a page: the Gemini App opens it (set by the Storage App, from main).
    std::function<void(const std::string& url)> openGemini;

   private:
    enum class Mode { Text, Hex, Gpx, Pcap, Packet, Ota, Image, Page };
    static constexpr int kRows = 8;
    static constexpr int kCols = 38;
    struct Scan;  // what a storage job reads through a whole file for: shared with that job

    size_t readAt(uint32_t offset, uint8_t* into, size_t len);
    void show(Mode mode);
    void startScan(Mode mode);
    void refresh();  // reads what the screen shows, when it has moved
    void openPacket(int index);
    void scroll(int lines);
    bool onPageKey(const KeyEvent& e);
    void follow(const std::string& link);
    std::string title() const;

    StorageService& storage_;
    UpdateService& update_;
    ImagePane image_;
    PageFile page_;  // a .gmi, as a page
    GemtextView pageView_;
    std::string path_;
    uint32_t size_ = 0;
    Mode mode_ = Mode::Text, base_ = Mode::Text;
    std::shared_ptr<File> file_;  // opened and read on the storage task only
    std::unique_ptr<files::TextPager> pager_;
    uint32_t hexTop_ = 0;  // in rows of eight bytes
    std::vector<std::string> shown_;  // the rows on screen
    bool stale_ = true;
    std::shared_ptr<Scan> scan_;
    bool scanShown_ = false;
    int shownPercent_ = -1;
    ListModel packets_{kRows};
    int rowsFrom_ = -1;
    std::vector<std::string> details_;
    int detailsTop_ = 0;
    Question<> confirm_;  // installing the Update File shown
    Notice notice_;
};

}  // namespace roro
