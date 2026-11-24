#pragma once

#include "in_use.h"
#include <memory>
#include <string>
#include <vector>

#include "key_help.h"
#include "key_event.h"
#include <functional>

#include "note_document.h"
#include "question.h"
#include "notice.h"
#include "services/clock_service.h"
#include "services/power_service.h"
#include "services/storage_service.h"
#include "ui/canvas.h"

namespace roro {

// Edits one text file of any size (F1, Q143-Q145; issue #47, Q223-Q232): the Notes App's editor,
// and the Storage App's for `e`. The text is a notes::NoteDocument: a window of the file in
// memory, the rest on the card. It saves by itself: five seconds after the last key, when the
// screen turns off, and on close. Up to 64 KB a save writes `<file>.tmp` and puts it in the
// note's place; a bigger note's saves go to `<file>.edit`, and the file is rewritten on leaving.
// Either way the note on the card is always a whole one.
class NoteEditor {
   public:
    static constexpr int kCols = 38, kRows = 8;
    static constexpr uint32_t kSaveAfterMs = 5000;

    NoteEditor(StorageService& storage, ClockService& clock, PowerService& power)
        : storage_(storage), clock_(clock), power_(power) {}

    std::string open(const std::string& path);  // "" or why it can't be edited
    // The same; no file until there's something to save (Q142). `extension`: the new file's (".gmi", ToDo's
    // ".md"); `start`: text already there, which counts as nothing typed (ToDo's "# ").
    std::string openNew(const std::string& folder, const std::string& extension = ".gmi", const std::string& start = "");

    // What Enter does, when set (ToDo's lists: a new item after each line): given the text before the
    // cursor on its line and whether that's the first line, the characters to delete and the text to type.
    struct EnterRule {
        int erase = 0;
        std::string insert = "\n";
    };
    std::function<EnterRule(const std::string& beforeCursor, bool firstLine)> onEnter;
    std::string newName = "New note";  // on the top line until it has a file (ToDo: "New list")
    void close();                               // saves what isn't yet
    bool isOpen() const { return static_cast<bool>(doc_); }
    const std::string& path() const { return path_; }  // "" for a new note nothing was typed in
    // Where the cursor is, in bytes into the note; and putting it there (a Note's view mode opens the
    // editor where the page was, and goes back to the page where the cursor is).
    uint32_t cursor() const;
    void moveTo(uint32_t offset);

    // A long rewrite shows how far it is: the editor is waiting for the card meanwhile, so the
    // screen is drawn from here (set once, in main).
    static std::function<void(const std::string& name, int percent)> onProgress;

    bool onKey(const KeyEvent& e);  // false: done, and saved
    void help(std::vector<KeyHelp>& out) const;
    bool update(uint32_t nowMs);    // true: draw again
    void draw(Canvas& c);

   private:
    enum class Ask { Recover, LeaveUnsaved };

    class Card;
    bool dirty() const { return doc_ && doc_->dirty(); }
    bool owed() const { return doc_ && (doc_->dirty() || doc_->filePending()); }  // the file isn't the note yet
    // True if the card has it now (or there was nothing to save). `whole`: the file itself is
    // rewritten; otherwise a note over 64 KB only gets its side file written, which is quick.
    bool save(bool whole);
    void settle();  // after a key: moves the window if the cursor is near an end of it
    bool jump(bool toEnd);
    void say(const std::string& text);

    StorageService& storage_;
    ClockService& clock_;
    PowerService& power_;
    std::shared_ptr<Card> card_;
    std::unique_ptr<notes::NoteDocument> doc_;
    std::string path_, folder_, extension_ = ".gmi";
    files::InUse::Hold hold_;
    uint32_t lastKeyMs_ = 0, lastTryMs_ = 0;
    bool givenUp_ = false;  // "Leave" after a save that failed
    std::string recovered_;  // what a temporary file left behind holds, until the user has chosen
    Question<Ask> ask_;
    std::string problem_;
    Notice notice_;
    bool redraw_ = false;
};

}  // namespace roro
