#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "memory_room.h"
#include "app.h"
#include "apps/note_editor.h"
#include "apps/page_file.h"
#include "question.h"
#include "file_list.h"
#include "line_editor.h"
#include "list_model.h"
#include "notice.h"
#include "services/file_ops.h"
#include "ui/gemtext_view.h"
#include "ui/theme.h"

namespace roro {

// Notes (docs/milestones/F1.md, Q141-Q150): Gemtext (.gmi) and plain text (.txt) files in /notes,
// listed by their first line, newest first. Enter opens one in view mode, drawn as a page (CONTEXT.md:
// Gemtext), e edits it as raw text in the editor, which saves by itself, and Back from it returns to
// the page. n starts one (a .gmi); r renames the file, d deletes it after asking, s sorts.
class NotesApp : public App {
   public:
    NotesApp(FileOps& ops, StorageService& storage, ClockService& clock, PowerService& power)
        : ops_(ops), storage_(storage), editor_(storage, clock, power), page_(storage) {}
    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return view_ == View::Edit || view_ == View::Name; }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;

    // A gemini:// link followed in a Note: the Gemini App opens it (set in main).
    std::function<void(const std::string& url)> openGemini;

   private:
    enum class View { List, Read, Edit, Name, NoMemory };
    enum class Wait { None, List, Work };
    static constexpr int kRows = 8;
    static constexpr size_t kStartFloor = memory::floorFor(memory::cost::kFileApp);  // 16 KB (memory_room.h; was 55, Q144)
    static constexpr const char* kFolder = "/notes";

    void reload(const std::string& select = "");
    void onFinished(const FileOps::Status& s);
    bool onListKey(const KeyEvent& e);
    bool onNameKey(const KeyEvent& e);
    void leaveEditor();
    void openRead(const std::string& path, uint32_t at = UINT32_MAX);
    bool onReadKey(const KeyEvent& e);
    void follow(const std::string& link);
    void edit(std::string path, uint32_t at);  // a copy: closing the page empties its path
    std::string selectedPath() const;  // "" in an empty list
    std::string titleOf(int row);
    void readTitles();
    void say(const std::string& text);

    FileOps& ops_;
    StorageService& storage_;
    NoteEditor editor_;
    PageFile page_;          // the Note in view mode
    GemtextView view_page_;
    std::vector<std::string> trail_;  // Notes followed to from links: Back goes to the one before

    View view_ = View::List;
    files::FileList list_;
    std::vector<uint16_t> notes_;  // the entries of list_ that are notes
    files::FileSort sort_ = files::FileSort::Date;
    ListModel rows_{kRows};
    bool wantList_ = false, loaded_ = false, cardPresent_ = false, mended_ = false;
    std::string selectAfter_;
    int selectIndex_ = 0;
    Wait wait_ = Wait::None;
    uint32_t ticket_ = 0;  // the FileOps operation waited for
    std::vector<std::string> titles_;  // of the rows on screen
    int titlesFrom_ = -1;
    Question<> ask_;  // deleting target_
    std::string target_, question_;
    LineEditor name_{40};
    Notice notice_;
    uint32_t lastDrawMs_ = 0;
};

}  // namespace roro
