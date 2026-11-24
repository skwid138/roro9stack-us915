#include "apps/todo_app.h"

#include <algorithm>

#include "app_keys.h"
#include "file_names.h"
#include "file_list.h"
#include "platform/card.h"
#include "platform/card_text.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "services/storage_service.h"
#include "ui/canvas.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

namespace {

bool endsWith(const std::string& s, const char* tail) {
    size_t n = std::char_traits<char>::length(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

// A list's file: .md, not a save cut short or an editor's side file.
bool isList(const std::string& name) { return endsWith(name, ".md"); }

size_t offsetOfLine(const std::string& text, size_t line) {
    size_t at = 0;
    for (size_t n = 0; n < line; n++) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) return text.size();
        at = nl + 1;
    }
    return at;
}

size_t lineOfOffset(const std::string& text, size_t offset) {
    return static_cast<size_t>(std::count(text.begin(), text.begin() + static_cast<long>(std::min(offset, text.size())), '\n'));
}

}  // namespace

TodoApp::TodoApp(StorageService& storage, ClockService& clock, PowerService& power) : storage_(storage), editor_(storage, clock, power) {
    editor_.newName = "New list";
    editor_.onEnter = [](const std::string& before, bool first) {
        todo::Enter e = todo::onEnter(before, first);
        NoteEditor::EnterRule r;
        r.erase = e.erase;
        r.insert = e.insert;
        return r;
    };
}

std::vector<TodoApp::Summary> TodoApp::readLists() {
    std::vector<Summary> out;
    File dir = card::open(kFolder, "r");
    if (!dir || !dir.isDirectory()) return out;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        std::string name = f.name();
        if (f.isDirectory() || !isList(name)) continue;
        Summary s;
        s.name = name;
        s.modified = static_cast<uint32_t>(f.getLastWrite());
        std::string text;
        size_t size = f.size();
        f.close();
        if (card::readText(std::string(kFolder) + "/" + name, text, kMaxList)) {
            todo::List l = todo::parse(text);
            s.title = l.title;
            s.done = l.done;
            s.total = l.total;
        } else if (size > kMaxList) s.title = name;
        out.push_back(s);
        if (out.size() >= 200) break;
    }
    dir.close();
    std::sort(out.begin(), out.end(), [](const Summary& a, const Summary& b) { return a.modified > b.modified; });
    return out;
}

void TodoApp::onEnter() {
    view_ = sys::freeHeap() < kStartFloor ? View::NoMemory : View::Lists;
    ask_.close();
    notice_.clear();
    if (view_ == View::Lists) reload();
    requestRedraw();
}

void TodoApp::onExit() {
    editor_.close();  // saves
    std::vector<Summary>().swap(lists_);
    std::string().swap(content_);
    list_ = todo::List();
    pending_.reset();
    loaded_ = false;
}

void TodoApp::say(const std::string& text) {
    notice_.say(text, nowMs());
    requestRedraw();
}

void TodoApp::reload(const std::string& select) {
    selectAfter_ = select;
    auto pending = std::make_shared<Pending>();
    pending_ = pending;
    storage_.runJob([pending]() {
        if (!card::exists(kFolder)) card::mkdir(kFolder);
        std::vector<Summary> lists = readLists();
        std::lock_guard<std::mutex> g(pending->lock);
        pending->lists = std::move(lists);
        pending->done = true;
    });
}

std::string TodoApp::selectedPath() const {
    int i = listRows_.selected();
    if (!loaded_ || i < 0 || i >= static_cast<int>(lists_.size())) return "";
    return std::string(kFolder) + "/" + lists_[i].name;
}

void TodoApp::update(uint32_t nowMs) {
    if (view_ == View::Edit) {
        if (editor_.update(nowMs)) requestRedraw();
        return;
    }
    if (pending_) {
        bool done;
        {
            std::lock_guard<std::mutex> g(pending_->lock);
            done = pending_->done;
            if (done) lists_ = std::move(pending_->lists);
        }
        if (done) {
            pending_.reset();
            loaded_ = true;
            listRows_.setCount(static_cast<int>(lists_.size()));
            for (size_t i = 0; i < lists_.size(); i++)
                if (lists_[i].name == selectAfter_) listRows_.select(static_cast<int>(i));
            requestRedraw();
        }
    }
    if (notice_.expired(nowMs)) requestRedraw();
}

void TodoApp::openCheck(const std::string& path, size_t selectLine) {
    std::string text;
    bool read = false;
    storage_.runAndWait([&]() { read = card::readText(path, text, kMaxList); });
    if (!read) {
        view_ = View::Lists;
        reload(files::baseName(path));
        say("Too long to check here: e edits it");
        return;
    }
    path_ = path;
    content_ = std::move(text);
    list_ = todo::parse(content_);
    checkRows_.setCount(static_cast<int>(list_.lines.size()));
    int pick = -1;
    for (size_t i = 0; i < list_.lines.size(); i++)
        if (list_.lines[i].index >= selectLine && pick < 0) pick = static_cast<int>(i);
    if (pick < 0)  // the first item not checked yet
        for (size_t i = 0; i < list_.lines.size() && pick < 0; i++)
            if (list_.lines[i].kind == todo::Kind::Item && !list_.lines[i].checked) pick = static_cast<int>(i);
    checkRows_.select(std::max(0, pick));
    view_ = View::Check;
}

void TodoApp::edit(std::string path, size_t line) {
    std::string why = editor_.open(path);
    if (!why.empty()) return say(why);
    editor_.moveTo(static_cast<uint32_t>(offsetOfLine(content_, line)));
    view_ = View::Edit;
}

// Back from the editor: saved, to check mode on the line the cursor was on (nothing typed in a new list:
// the lists).
void TodoApp::leaveEditor() {
    std::string path = editor_.path();
    uint32_t at = editor_.cursor();
    editor_.close();
    if (path.empty()) {
        view_ = View::Lists;
        reload();
        return;
    }
    std::string text;
    storage_.runAndWait([&]() { card::readText(path, text, kMaxList); });
    openCheck(path, lineOfOffset(text, at));
}

bool TodoApp::save() {
    bool ok = false;
    std::string path = path_, text = content_;
    if (!storage_.runAndWait([&]() { ok = card::writeText(path, text); })) ok = false;
    if (!ok) say("Not saved: the card refused");
    return ok;
}

void TodoApp::help(std::vector<KeyHelp>& out) const {
    if (view_ == View::Edit) return editor_.help(out);
    if (ask_.open()) return keys::add(out, keys::kDialog);
    if (view_ == View::Name) return keys::add(out, keys::kNotesName);
    if (view_ == View::Check) return keys::add(out, keys::kTodoCheck);
    if (view_ == View::Lists) keys::add(out, keys::kTodo);
}

const char* TodoApp::helpTitle() const {
    return view_ == View::Edit ? "ToDo: the editor" : view_ == View::Check ? "ToDo: a list" : view_ == View::Name ? "ToDo: a file name" : nullptr;
}

bool TodoApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (view_ == View::NoMemory) return false;
    if (view_ == View::Edit) {
        if (!editor_.onKey(e)) leaveEditor();
        return true;
    }
    if (ask_.onKey(e)) {
        auto a = ask_.answer();
        if (a && a->confirmed() && a->what == Ask::Delete) {
            std::string target = target_;
            bool ok = false;
            storage_.runAndWait([&]() {
                ok = card::remove(target.c_str());
                card::remove((target + ".edit").c_str());  // a long list's unsaved edits go with it
            });
            say(ok ? "Deleted" : "Not deleted: the card refused");
            reload();
        }
        if (a && a->confirmed() && a->what == Ask::ClearChecked) {
            size_t gone = todo::removeChecked(content_);
            if (gone && save()) say(std::to_string(gone) + (gone == 1 ? " item cleared" : " items cleared"));
            openCheck(path_);
        }
        return true;
    }
    if (view_ == View::Name) return onNameKey(e);
    if (view_ == View::Check) return onCheckKey(e);
    return onListsKey(e);
}

bool TodoApp::onListsKey(const KeyEvent& e) {
    if (e.key == Key::Back) return false;
    if (!loaded_) return true;
    uint32_t ch = e.key == Key::Char ? (e.ch >= 'A' && e.ch <= 'Z' ? e.ch + 32 : e.ch) : 0;
    std::string path = selectedPath();
    switch (e.key) {
        case Key::Up: listRows_.up(); return true;
        case Key::Down: listRows_.down(); return true;
        case Key::Left: listRows_.pageUp(); return true;
        case Key::Right: listRows_.pageDown(); return true;
        case Key::Select:
            if (!path.empty()) openCheck(path);
            return true;
        case Key::Delete: ch = 'd'; break;
        default: break;
    }
    if (ch == 'n') {
        std::string why = editor_.openNew(kFolder, ".md", "# ");
        if (why.empty()) view_ = View::Edit;
        else say(why);
    } else if (path.empty()) {
        // the keys below need a list
    } else if (ch == 'd') {
        target_ = path;
        ask_.ask(Ask::Delete, {"Cancel", "Delete"});
    } else if (ch == 'r') {
        target_ = path;
        std::string name = files::baseName(path);
        name_.setText(name.substr(0, name.size() - 3));  // without .md
        view_ = View::Name;
    }
    return true;
}

bool TodoApp::onNameKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Char: name_.insert(e.ch); break;
        case Key::Delete: name_.backspace(); break;
        case Key::Left: name_.left(); break;
        case Key::Right: name_.right(); break;
        case Key::Back: view_ = View::Lists; break;
        case Key::Select: {
            std::string name = name_.text() + ".md", to = std::string(kFolder) + "/" + name, from = target_;
            std::string why = files::checkName(name);
            if (why.empty() && to != from) {
                bool ok = false, taken = false;
                storage_.runAndWait([&]() {
                    taken = card::exists(to.c_str());
                    if (!taken) ok = card::rename(from, to);
                    if (ok) card::rename(from + ".edit", to + ".edit");
                });
                why = taken ? "A list has that name" : ok ? "" : "The card refused";
            }
            if (!why.empty()) return say(why), true;
            view_ = View::Lists;
            reload(name);
            break;
        }
        default: break;
    }
    return true;
}

bool TodoApp::onCheckKey(const KeyEvent& e) {
    int sel = checkRows_.selected();
    const todo::Line* line = sel >= 0 && sel < static_cast<int>(list_.lines.size()) ? &list_.lines[sel] : nullptr;
    uint32_t ch = e.key == Key::Char ? (e.ch >= 'A' && e.ch <= 'Z' ? e.ch + 32 : e.ch) : 0;
    switch (e.key) {
        case Key::Back:
            view_ = View::Lists;
            reload(files::baseName(path_));
            return true;
        case Key::Up: checkRows_.up(); return true;
        case Key::Down: checkRows_.down(); return true;
        case Key::Left: checkRows_.pageUp(); return true;
        case Key::Right: checkRows_.pageDown(); return true;
        case Key::Select: ch = ' '; break;
        default: break;
    }
    if (ch == ' ') {
        if (!line || line->kind != todo::Kind::Item) return true;
        std::string before = content_;
        if (todo::toggle(content_, line->index) && save()) {
            list_ = todo::parse(content_);
        } else content_ = before;
    } else if (ch == 'e') {
        edit(path_, line ? line->index : 1);
    } else if (ch == 'c') {
        if (list_.done == 0) say("Nothing checked");
        else ask_.ask(Ask::ClearChecked, {"Cancel", "Clear"});
    }
    return true;
}

void TodoApp::draw(Canvas& c) {
    const auto& area = theme::kContent;
    c.setTextDatum(top_left);
    if (view_ == View::NoMemory) {
        c.setFont(&fonts::bold);
        c.setTextColor(theme::kWarning);
        c.drawString("Not enough memory", 4, area.y + 4);
        return;
    }
    if (view_ == View::Edit) return editor_.draw(c);
    if (view_ == View::Check) drawCheck(c);
    else drawLists(c);
    widgets::notice(c, notice_, area);
    if (view_ == View::Name) {
        theme::Rect box{16, 44, theme::kWidth - 32, 48};
        c.fillRect(box.x, box.y, box.w, box.h, theme::kBackground);
        c.drawRect(box.x, box.y, box.w, box.h, theme::kAccent);
        c.setFont(&fonts::bold);
        c.setTextColor(theme::kText);
        c.drawString("File name (.md)", box.x + 6, box.y + 4);
        widgets::lineEditor(c, name_, {box.x + 6, box.y + 22, box.w - 12, theme::kLineHeight + 4});
    }
    if (ask_.isAbout(Ask::Delete))
        widgets::dialog(c, "Delete", "Delete " + files::fitName(files::baseName(target_), 24) + "? It can't be undone.", ask_.dialog());
    if (ask_.isAbout(Ask::ClearChecked))
        widgets::dialog(c, "Clear the checked items?", std::to_string(list_.done) + " of " + std::to_string(list_.total) + " go from the list.",
                        ask_.dialog());
}

void TodoApp::drawLists(Canvas& c) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString(kFolder, 4, area.y + 1);
    theme::Rect rows{area.x, area.y + 10, area.w, kRows * theme::kLineHeight};
    c.setFont(&fonts::body);
    if (!storage_.state().present) {
        c.setTextColor(theme::kWarning);
        c.drawString("No SD card", 4, rows.y + 4);
        c.setTextColor(theme::kMuted);
        c.drawString("Lists are kept on the card.", 4, rows.y + 4 + theme::kLineHeight);
        return;
    }
    if (!loaded_) return;
    if (lists_.empty()) {
        c.setTextColor(theme::kMuted);
        c.drawString("No lists yet.", 4, rows.y + 4);
        return;
    }
    widgets::list(
        c, listRows_, rows,
        [&](int i) { return files::fitName(lists_[i].title.empty() ? lists_[i].name : lists_[i].title, 28); },
        [&](int i) { return std::to_string(lists_[i].done) + "/" + std::to_string(lists_[i].total); });
}

void TodoApp::drawCheck(Canvas& c) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::bold);
    c.setTextColor(theme::kAccent);
    c.drawString(widgets::fitText(c, list_.title.empty() ? files::baseName(path_) : list_.title, area.w - 50).c_str(), 4, area.y + 1);
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.setTextDatum(top_right);
    c.drawString((std::to_string(list_.done) + "/" + std::to_string(list_.total)).c_str(), area.w - 4, area.y + 3);
    c.setTextDatum(top_left);
    int top = area.y + theme::kLineHeight + 1;
    if (list_.lines.empty()) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("Nothing yet: e to add items.", 4, top + 4);
        return;
    }
    for (int r = 0; r < checkRows_.visibleRows(); r++) {
        int i = checkRows_.firstVisible() + r;
        if (i >= static_cast<int>(list_.lines.size())) break;
        const todo::Line& l = list_.lines[i];
        int y = top + r * theme::kLineHeight;
        bool chosen = i == checkRows_.selected();
        if (chosen) c.fillRect(area.x, y, area.w - 4, theme::kLineHeight, theme::kSelection);
        uint16_t ink = chosen ? theme::kOnAccent : theme::kText;
        int x = 4;
        if (l.kind == todo::Kind::Item) {
            c.drawRect(x, y + 2, 9, 9, chosen ? theme::kOnAccent : theme::kMuted);
            if (l.checked) {  // a tick
                uint16_t tick = chosen ? theme::kOnAccent : theme::kGood;
                c.drawLine(x + 2, y + 6, x + 4, y + 8, tick);
                c.drawLine(x + 4, y + 8, x + 8, y + 3, tick);
                c.drawLine(x + 2, y + 7, x + 4, y + 9, tick);
            }
            x += 14;
            c.setFont(&fonts::body);
            c.setTextColor(l.checked && !chosen ? theme::kMuted : ink);
        } else if (l.kind == todo::Kind::Heading) {
            c.setFont(&fonts::bold);
            c.setTextColor(chosen ? ink : theme::kAccent);
        } else {
            c.setFont(&fonts::body);
            c.setTextColor(chosen ? ink : theme::kMuted);
        }
        std::string text = widgets::fitText(c, l.text, area.w - x - 6);
        c.drawString(text.c_str(), x, y + 1);
        if (l.kind == todo::Kind::Item && l.checked)  // struck through
            c.fillRect(x, y + 7, static_cast<int>(c.textWidth(text.c_str())), 1, chosen ? theme::kOnAccent : theme::kMuted);
    }
    if (checkRows_.count() > checkRows_.visibleRows()) {
        int h = checkRows_.visibleRows() * theme::kLineHeight;
        int barH = std::max(6, h * checkRows_.visibleRows() / checkRows_.count());
        int barY = top + (h - barH) * checkRows_.firstVisible() / std::max(1, checkRows_.count() - checkRows_.visibleRows());
        c.fillRect(area.w - 2, barY, 2, barH, theme::kMuted);
    }
}

}  // namespace roro
