#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "app.h"
#include "apps/note_editor.h"
#include "line_editor.h"
#include "list_model.h"
#include "memory_room.h"
#include "notice.h"
#include "question.h"
#include "todo_list.h"
#include "ui/theme.h"

namespace roro {

class StorageService;

// ToDo (CONTEXT.md): lists in /todo, Markdown task lists, the first line the title. A list opens in check
// mode, where Enter or Space checks an item and saves at once; e edits the raw text in the Notes editor,
// which starts each line after the title with "- [ ] ". n starts a list, r renames, d deletes.
class TodoApp : public App {
   public:
    static constexpr const char* kFolder = "/todo";
    static constexpr size_t kMaxList = 32 * 1024;  // checked in memory; a longer one is only edited

    TodoApp(StorageService& storage, ClockService& clock, PowerService& power);
    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return view_ == View::Edit || view_ == View::Name; }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;

    struct Summary {
        std::string name, title;
        uint32_t modified = 0;
        int done = 0, total = 0;
    };
    // Every list's title and counts, on the storage task (the App's list, the console's `todo`).
    static std::vector<Summary> readLists();

   private:
    enum class View { Lists, Check, Edit, Name, NoMemory };
    enum class Ask { Delete, ClearChecked };
    struct Pending {
        std::mutex lock;
        bool done = false;
        std::vector<Summary> lists;
    };
    static constexpr int kRows = 8;
    static constexpr size_t kStartFloor = memory::floorFor(memory::cost::kFileApp);

    void reload(const std::string& select = "");
    bool onListsKey(const KeyEvent& e);
    bool onCheckKey(const KeyEvent& e);
    bool onNameKey(const KeyEvent& e);
    void openCheck(const std::string& path, size_t selectLine = 0);
    void edit(std::string path, size_t line);
    void leaveEditor();
    bool save();  // content_ to path_; says why not
    void say(const std::string& text);
    void drawLists(Canvas& c);
    void drawCheck(Canvas& c);
    std::string selectedPath() const;

    StorageService& storage_;
    NoteEditor editor_;
    View view_ = View::Lists;

    std::vector<Summary> lists_;
    std::shared_ptr<Pending> pending_;
    bool loaded_ = false;
    std::string selectAfter_;
    ListModel listRows_{kRows};

    std::string path_, content_;  // the list being checked
    todo::List list_;
    ListModel checkRows_{kRows - 1};  // under the title

    Question<Ask> ask_;
    std::string target_;
    LineEditor name_{40};
    Notice notice_;
};

}  // namespace roro
