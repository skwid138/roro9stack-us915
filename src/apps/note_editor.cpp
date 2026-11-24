#include "platform/memory_holders.h"
#include "app_keys.h"
#include "note_editor.h"


#include <ctime>

#include "cleanup_plan.h"
#include "file_list.h"
#include "file_names.h"
#include "platform/console.h"
#include "ui/fonts.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "platform/card.h"

namespace roro {

using notes::NoteDocument;
using notes::NoteText;

std::function<void(const std::string&, int)> NoteEditor::onProgress;

// The SD card for a NoteDocument. Every call is made on the storage task. The file being read and
// the file being appended to stay open between calls (a window is read in a few pieces, a rewrite
// appends some five hundred blocks to the megabyte), until done().
class NoteEditor::Card : public notes::NoteCard {
   public:
    explicit Card(StorageService& storage) : storage_(storage) {}

    bool size(const std::string& path, uint32_t& size) override {
        close(path);
        File f = card::open(path.c_str(), "r");
        if (!f || f.isDirectory()) return false;
        size = static_cast<uint32_t>(f.size());
        f.close();
        return true;
    }
    size_t read(const std::string& path, uint32_t at, uint8_t* into, size_t len) override {
        if (appendPath_ == path) closeAppend();  // what was appended has to be there to read
        if (readPath_ != path || !read_) {
            closeRead();
            read_ = card::open(path.c_str(), "r");
            if (!read_) return 0;
            readPath_ = path;
        }
        if (!read_.seek(at)) return 0;
        int n = read_.read(into, len);
        return n > 0 ? static_cast<size_t>(n) : 0;
    }
    bool create(const std::string& path) override {
        close(path);
        File f = card::open(path.c_str(), "w");
        if (!f) return false;
        f.close();
        return true;
    }
    bool append(const std::string& path, const uint8_t* data, size_t len) override {
        if (readPath_ == path) closeRead();
        if (appendPath_ != path || !append_) {
            closeAppend();
            append_ = card::open(path.c_str(), "a");
            if (!append_) return false;
            appendPath_ = path;
        }
        return append_.write(data, len) == len;
    }
    bool remove(const std::string& path) override {
        close(path);
        return card::remove(path.c_str());
    }
    bool rename(const std::string& from, const std::string& to) override {
        done();
        return card::rename(from.c_str(), to.c_str());
    }
    uint64_t freeBytes() override {
        StorageState s = storage_.state();
        return s.totalBytes > s.usedBytes ? s.totalBytes - s.usedBytes : 0;
    }
    void done() override {
        closeRead();
        closeAppend();
    }

   private:
    void close(const std::string& path) {
        if (readPath_ == path) closeRead();
        if (appendPath_ == path) closeAppend();
    }
    void closeRead() {
        if (read_) read_.close();
        readPath_.clear();
    }
    void closeAppend() {
        if (append_) append_.close();
        appendPath_.clear();
    }

    StorageService& storage_;
    File read_, append_;
    std::string readPath_, appendPath_;
};

namespace {

// One block the size of the window, and something left: without it, nothing is opened. Free
// memory in total isn't the measure: with IRC connected the largest free block is about 31 KB.
constexpr size_t kRoomWanted = NoteText::kMaxBytes + 8 * 1024;
std::string noRoom() {
    std::string why = memory::advice(memory::holders());
    return "Not enough memory to edit" + (why.empty() ? std::string(": try again in a moment") : ": " + why);
}

// On the storage task. Reads a file of up to `limit` bytes into a string; false if it can't be
// read whole.
bool readWhole(const std::string& path, std::string& into, size_t limit) {
    File f = card::open(path.c_str(), "r");
    if (!f) return false;
    size_t size = f.size();
    if (size > limit) {
        f.close();
        return false;
    }
    into.resize(size);
    size_t got = size ? f.read(reinterpret_cast<uint8_t*>(&into[0]), size) : 0;
    f.close();
    return got == size;
}
}  // namespace

void NoteEditor::say(const std::string& text) {
    notice_.say(text, nowMs());
    redraw_ = true;
}

std::string NoteEditor::open(const std::string& path) {
    close();
    if (sys::largestBlock() < kRoomWanted) return noRoom();
    card_ = std::make_shared<Card>(storage_);
    doc_.reset(new NoteDocument(*card_, kCols, kRows));
    std::string left, why, told;
    bool ran = storage_.runAndWait([&]() {
        // A save of a small note that never finished: its temporary file is offered back (Q143),
        // if there's the memory to look at it now. A bigger note's unfinished saves are in its
        // side file, and the document picks them up by itself.
        std::string tmp = path + ".tmp";
        File t = card::open(tmp.c_str(), "r");
        size_t tmpSize = t ? t.size() : 0;
        bool hasTmp = static_cast<bool>(t);
        if (t) t.close();
        bool hasSide = card::exists((path + ".edit").c_str());
        if (hasTmp && !hasSide && tmpSize > 0 && tmpSize <= NoteText::kMaxBytes && sys::largestBlock() >= kRoomWanted + tmpSize) {
            left.reserve(tmpSize);
            if (!readWhole(tmp, left, NoteText::kMaxBytes)) std::string().swap(left);
        }
        why = doc_->open(path, &told);
        if (!why.empty()) return;
        if (hasTmp && !hasSide && (left.empty() || doc_->windowed() || left == doc_->text().text())) {
            std::string().swap(left);
            card::remove(tmp.c_str());
        }
    });
    if (!ran) why = "No SD card";
    if (!why.empty()) {
        doc_.reset();
        card_.reset();
        return why;
    }
    path_ = path;
    hold_ = files::inUse().hold(path_);  // open here: not deleted or replaced from elsewhere
    folder_ = files::parentOf(path);
    problem_.clear();
    notice_.clear();
    givenUp_ = false;
    lastKeyMs_ = nowMs();
    if (!told.empty()) say(told);
    if (!left.empty()) {
        recovered_ = std::move(left);
        ask_.ask(Ask::Recover, {"Keep the note", "Use the copy"});
    }
    return "";
}

std::string NoteEditor::openNew(const std::string& folder, const std::string& extension, const std::string& start) {
    close();
    if (sys::largestBlock() < kRoomWanted) return noRoom();
    card_ = std::make_shared<Card>(storage_);
    doc_.reset(new NoteDocument(*card_, kCols, kRows));
    path_.clear();
    folder_ = folder;
    extension_ = extension;
    problem_.clear();
    notice_.clear();
    givenUp_ = false;
    lastKeyMs_ = nowMs();
    if (!start.empty()) {
        doc_->text().insertText(start);
        doc_->markClean();
    }
    return "";
}

// Leaving rewrites the file, however long the note (Q225). Not when the device is powering off:
// then a long note's edits go to its side file, which is quick, and are picked up the next time.
void NoteEditor::close() {
    if (doc_ && !givenUp_ && owed()) save(!power_.poweringOff());
    hold_.release();
    doc_.reset();
    card_.reset();
    ask_.close();
    std::string().swap(recovered_);
}

// On the main loop, waiting for the storage task: no second copy of the text is made. A note of
// up to 64 KB is rewritten in a fraction of a second, when nobody has typed for five; a longer
// one takes a second for each 400 KB or so, and shows how far it is.
bool NoteEditor::save(bool whole) {
    if (!doc_) return true;
    lastTryMs_ = nowMs();
    if (path_.empty() && doc_->size() == 0) return true;  // a new note nothing was typed in: no file
    std::string path = path_, why;
    bool fresh = path_.empty();
    if (fresh) {
        char stamp[20] = "new";
        int64_t now = clock_.utcNow();
        if (now >= 0) {
            time_t t = static_cast<time_t>(now);
            struct tm local;
            localtime_r(&t, &local);
            std::snprintf(stamp, sizeof stamp, "%04d%02d%02d-%02d%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
                          local.tm_min);
        }
        path = files::joinPath(folder_, notes::nameFromFirstLine(doc_->text().firstLine(), stamp) + extension_);  // Gemtext, or the App's
    }
    bool rewrite = whole || fresh || doc_->wantsRewrite();
    int percent = 0;
    bool ran = storage_.runAndWait([&]() {
        if (!rewrite) {
            doc_->journal(why);
            return;
        }
        if (!card::exists(folder_.c_str()) && !card::mkdir(folder_.c_str())) {
            why = "the card refused to make " + folder_;
            return;
        }
        if (fresh) {  // a name nothing has yet: "list (2).txt"
            std::string name = files::baseName(path);
            for (int n = 2; n < 100 && card::exists(path.c_str()); n++) path = files::joinPath(folder_, files::copyName(name, n));
            doc_->setPath(path);
        }
        if (doc_->rewriteStart(why)) percent = doc_->rewriteStep(why);
        if (fresh && !why.empty()) doc_->setPath("");
    });
    bool show = doc_->size() > NoteDocument::kWholeLimit;
    uint32_t started = nowMs();
    while (ran && rewrite && why.empty() && percent >= 0 && percent < 100) {
        if (show && onProgress) onProgress(files::baseName(path), percent);
        ran = storage_.runAndWait([&]() { percent = doc_->rewriteStep(why); });
    }
    if (!ran) why = "no SD card";
    if (!why.empty()) {
        if (problem_ != why) say("Not saved: " + why);
        problem_ = why;
        redraw_ = true;
        return false;
    }
    if (rewrite && show) console.printf("notes: rewrote %s, %u bytes in %.1f s\n", path.c_str(), (unsigned)doc_->size(), (nowMs() - started) / 1000.0);
    path_ = path;
    hold_ = files::inUse().hold(path_);  // open here: not deleted or replaced from elsewhere
    problem_.clear();
    redraw_ = true;
    return true;
}

void NoteEditor::settle() {
    if (!doc_ || !doc_->wantsMove()) return;
    // A window that leaves memory needs a file to belong to: a new note is saved first.
    if (path_.empty() && !save(true)) return;
    std::string why;
    bool ran = storage_.runAndWait([&]() { doc_->move(why); });
    if (!ran) why = "no SD card";
    if (!why.empty() && problem_ != why) say("The card: " + why);
    if (!why.empty()) problem_ = why;
}

uint32_t NoteEditor::cursor() const { return doc_ ? doc_->cursor() : 0; }

void NoteEditor::moveTo(uint32_t offset) {
    if (!doc_ || offset == 0) return;
    std::string why;
    uint32_t to = std::min<uint32_t>(offset, static_cast<uint32_t>(doc_->size()));
    if (!storage_.runAndWait([&]() { doc_->jump(to, why); })) why = "no SD card";
    if (!why.empty()) say("The card: " + why);
}

bool NoteEditor::jump(bool toEnd) {
    std::string why;
    uint32_t to = toEnd ? doc_->size() : 0;
    bool ran = storage_.runAndWait([&]() { doc_->jump(to, why); });
    if (!ran) why = "no SD card";
    if (!why.empty()) say("The card: " + why);
    return why.empty();
}

void NoteEditor::help(std::vector<KeyHelp>& out) const {
    if (ask_.open()) return keys::add(out, keys::kDialog);
    keys::add(out, keys::kNotesEditor);
}

bool NoteEditor::onKey(const KeyEvent& e) {
    if (!doc_) return false;
    NoteText* text_ = &doc_->text();
    redraw_ = true;
    if (ask_.onKey(e)) {
        auto a = ask_.answer();
        if (!a) return true;
        if (a->what == Ask::Recover) {
            // Back: neither. The note isn't opened and the copy stays, to be asked about next time (the owner,
            // 2026-11-23). It couldn't stay with the note open: a save goes through that same .tmp file.
            if (a->cancelled) {
                std::string().swap(recovered_);
                givenUp_ = true;  // nothing saved on the way out
                return false;
            }
            if (a->confirmed()) {
                if (text_->setText(recovered_)) say("The unsaved copy is back");  // different from the card: saved in five seconds
                else say("That copy is too big to edit");
            } else {  // Keep the note: the copy goes
                std::string tmp = path_ + ".tmp";
                storage_.runJob([tmp]() { card::remove(tmp.c_str()); });
            }
            std::string().swap(recovered_);
            return true;
        }
        if (a->what == Ask::LeaveUnsaved && a->confirmed()) {
            givenUp_ = true;
            return false;
        }
        return true;
    }
    lastKeyMs_ = nowMs();
    bool page = e.shift || e.alt;
    switch (e.key) {
        case Key::Char: {
            uint32_t lower = e.ch >= 'A' && e.ch <= 'Z' ? e.ch + 32 : e.ch;
            if (e.ctrl) {
                if (lower == 'a') text_->lineStart();
                else if (lower == 'e') text_->lineEnd();
                break;
            }
            if (!text_->insert(e.ch)) say("Can't type: " + problem_);
            break;
        }
        case Key::Select: {
            EnterRule rule;
            if (onEnter) {
                size_t cur = text_->cursor(), start = text_->startOfLine(cur);
                bool first = doc_->cursor() - (cur - start) == 0;  // the note's own first line
                rule = onEnter(text_->text().substr(start, cur - start), first);
            }
            for (int i = 0; i < rule.erase; i++) text_->backspace();
            if (!rule.insert.empty() && !text_->insertText(rule.insert)) say("Can't type: " + problem_);
            break;
        }
        case Key::Tab:
            if (!text_->insertText("  ")) say("Can't type: " + problem_);
            break;
        case Key::Delete: text_->backspace(); break;
        case Key::Left: text_->left(); break;
        case Key::Right: text_->right(); break;
        case Key::Up: e.ctrl ? void(jump(false)) : page ? text_->pageUp() : text_->up(); break;
        case Key::Down: e.ctrl ? void(jump(true)) : page ? text_->pageDown() : text_->down(); break;
        case Key::Back:
            if (!owed() || save(true)) return false;
            ask_.ask(Ask::LeaveUnsaved, {"Stay", "Leave"});
            break;
        default: break;
    }
    settle();
    return true;
}

bool NoteEditor::update(uint32_t) {
    if (!doc_) return false;
    uint32_t now = nowMs();
    // A save that failed is tried again every five seconds, not at every pass.
    if (dirty() && !ask_.open() && now - lastTryMs_ >= kSaveAfterMs &&
        (now - lastKeyMs_ >= kSaveAfterMs || power_.screen() == ScreenState::Off))
        save(false);
    if (notice_.expired(now)) redraw_ = true;
    bool r = redraw_;
    redraw_ = false;
    return r;
}

void NoteEditor::draw(Canvas& c) {
    if (!doc_) return;
    NoteText* text_ = &doc_->text();
    const auto& area = theme::kContent;
    c.setTextDatum(top_left);

    // The name, and whether the card has what's on screen.
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    std::string name = path_.empty() ? newName : files::fitName(files::baseName(path_), 26);
    c.drawString(name.c_str(), 4, area.y + 1);
    std::string state = formatBytes(doc_->size()) + (dirty() ? (problem_.empty() ? ", typing" : ", NOT SAVED") : ", saved");
    if (path_.empty() && !dirty()) state = "empty";
    c.setTextDatum(top_right);
    c.setTextColor(dirty() && !problem_.empty() ? theme::kWarning : theme::kMuted);
    c.drawString(state.c_str(), area.w - 3, area.y + 1);
    c.setTextDatum(top_left);

    int top = area.y + 10;
    auto rows = text_->rows();
    c.setFont(&fonts::body);
    c.setTextColor(theme::kText);
    for (size_t i = 0; i < rows.size(); i++) c.drawString(rows[i].c_str(), 4, top + 1 + static_cast<int>(i) * theme::kLineHeight);
    c.fillRect(3 + text_->cursorCol() * 6, top + text_->cursorRow() * theme::kLineHeight, 1, theme::kLineHeight, theme::kAccent);
    if (doc_->size() > static_cast<uint32_t>(kCols * kRows)) {  // more than a screen: where we are in it
        int h = kRows * theme::kLineHeight, barH = 12;
        c.fillRect(area.w - 2, top + (h - barH) * doc_->percent() / 100, 2, barH, theme::kMuted);
    }

    widgets::notice(c, notice_, area);

    if (ask_.isAbout(Ask::Recover))
        widgets::dialog(c, "Unsaved copy", "A save of this note was cut short. Its copy has " + formatBytes(recovered_.size()) + ", the note " +
                                               formatBytes(text_->text().size()) + ".",
                        ask_.dialog());
    else if (ask_.open())
        widgets::dialog(c, "Not saved", "The note couldn't be saved: " + problem_ + ". Leave and lose what was typed?", ask_.dialog());
}

}  // namespace roro
