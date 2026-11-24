#include "apps/player_app.h"

#include <algorithm>

#include "app_keys.h"
#include "file_names.h"
#include "platform/card.h"
#include "services/storage_service.h"
#include "sound_info.h"
#include "ui/fonts.h"
#include "ui/widgets.h"

namespace roro {

using namespace sound;

namespace {
constexpr int kHeader = 12;  // the folder's path, over the list

std::string withoutExtension(const std::string& name) {
    size_t dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}
}  // namespace

void PlayerApp::onEnter() {
    message_.clear();
    if (player_.active()) {
        view_ = View::Now;
        std::string path = player_.status().path;
        if (files::parentOf(path) != cwd_ || entries_.empty()) list(files::parentOf(path), files::baseName(path));
    } else {
        view_ = View::Folder;
        const PlayerService::Entry* e = entryAt(rows_.selected());
        list(cwd_, e ? e->name : "");
    }
    requestRedraw();
}

std::string PlayerApp::openFile(const std::string& path) {
    std::string why = player_.playFile(path);
    if (!why.empty()) return why;
    view_ = View::Now;
    list(files::parentOf(path), files::baseName(path));
    return "";
}

void PlayerApp::list(const std::string& folder, const std::string& select) {
    cwd_ = folder;
    selectAfter_ = select;
    entries_.clear();
    info_.clear();
    readingInfo_ = false;
    showResume_ = !player_.active() && player_.canResume();
    rows_.setCount(resumeRows());
    listOk_ = storage_.state().present;
    listing_ = listOk_;
    if (!listing_) return;
    pending_ = std::make_shared<Pending>();
    auto p = pending_;
    storage_.runJob([p, folder]() {
        if (folder == PlayerService::kMusicFolder && !card::exists(folder)) card::mkdir(folder.c_str());
        std::vector<PlayerService::Entry> out;
        bool ok = PlayerService::readFolder(folder, out);
        std::lock_guard<std::mutex> g(p->lock);
        p->entries = std::move(out);
        p->listOk = ok;
        p->listed = true;
    });
}

// One file at a time, those on the screen first: its title and length, read from its header.
void PlayerApp::readNextInfo() {
    int first = std::max(0, rows_.firstVisible() - resumeRows());
    int last = std::min<int>(int(entries_.size()), first + rows_.visibleRows());
    for (int i = first; i < last; i++) {
        const auto& e = entries_[i];
        if (e.folder || info_.count(e.name)) continue;
        readingInfo_ = true;
        auto p = pending_;
        std::string path = files::joinPath(cwd_, e.name), name = e.name;
        storage_.runJob([p, path, name]() {
            FileInfo fi;
            fi.read = true;
            card::File f = card::open(path.c_str());
            if (f && !f.isDirectory()) {
                SoundInfo si;
                auto readAt = [&f](uint64_t off, uint8_t* buf, size_t len) -> size_t { return f.seek(size_t(off)) ? f.read(buf, len) : 0; };
                fi.why = readSoundInfo(formatOf(path), readAt, f.size(), si);
                fi.title = si.title;
                fi.ms = si.durationMs();
            } else {
                fi.why = "it can't be opened";
            }
            std::lock_guard<std::mutex> g(p->lock);
            p->infoName = name;
            p->info = fi;
            p->infoDone = true;
        });
        return;
    }
}

void PlayerApp::update(uint32_t nowMs) {
    if (pending_) {
        std::lock_guard<std::mutex> g(pending_->lock);
        if (listing_ && pending_->listed) {
            listing_ = false;
            listOk_ = pending_->listOk;
            entries_ = std::move(pending_->entries);
            rows_.setCount(resumeRows() + int(entries_.size()));
            for (size_t i = 0; i < entries_.size(); i++)
                if (entries_[i].name == selectAfter_) rows_.select(resumeRows() + int(i));
            requestRedraw();
        }
        if (readingInfo_ && pending_->infoDone) {
            info_[pending_->infoName] = pending_->info;
            pending_->infoDone = false;
            readingInfo_ = false;
            requestRedraw();
        }
    }
    if (!listing_ && !readingInfo_ && storage_.state().present) readNextInfo();
    // Resume is offered while nothing plays: the rows shift when it comes or goes.
    bool want = !player_.active() && player_.canResume();
    if (want != showResume_) {
        int sel = rows_.selected();
        showResume_ = want;
        rows_.setCount(resumeRows() + int(entries_.size()));
        if (sel >= 0) rows_.select(std::max(0, sel + (want ? 1 : -1)));
        requestRedraw();
    }
    auto mode = player_.active() ? (player_.playing() ? PlayerService::Mode::Playing : PlayerService::Mode::Paused) : PlayerService::Mode::Stopped;
    if (mode != lastMode_) {
        lastMode_ = mode;
        requestRedraw();
    }
    if (view_ == View::Now && mode != PlayerService::Mode::Stopped && nowMs - lastDrawMs_ >= 500) {
        lastDrawMs_ = nowMs;
        requestRedraw();
    }
}

const PlayerService::Entry* PlayerApp::entryAt(int row) const {
    int i = row - resumeRows();
    return i >= 0 && i < int(entries_.size()) ? &entries_[i] : nullptr;
}

bool PlayerApp::onKey(const KeyEvent& e) {
    message_.clear();
    requestRedraw();
    return view_ == View::Now ? onNowKey(e) : onFolderKey(e);
}

bool PlayerApp::onFolderKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Up: rows_.up(); return true;
        case Key::Down: rows_.down(); return true;
        case Key::Left: rows_.pageUp(); return true;
        case Key::Right: rows_.pageDown(); return true;
        case Key::Tab:
            if (player_.active()) view_ = View::Now;
            return true;
        case Key::Back:
            if (cwd_ == PlayerService::kMusicFolder || cwd_ == "/") return false;  // leaves the App
            list(files::parentOf(cwd_), files::baseName(cwd_));
            return true;
        case Key::Select: {
            int row = rows_.selected();
            if (row < 0) return true;
            std::string why;
            if (showResume_ && row == 0) {
                why = player_.resume();
            } else if (const PlayerService::Entry* en = entryAt(row)) {
                if (en->folder) {
                    list(files::joinPath(cwd_, en->name));
                    return true;
                }
                std::vector<std::string> names;
                int start = 0;
                for (const auto& x : entries_) {
                    if (x.folder) continue;
                    if (x.name == en->name) start = int(names.size());
                    names.push_back(x.name);
                }
                why = player_.play(cwd_, std::move(names), start);
            }
            if (why.empty()) view_ = View::Now;
            else message_ = why;
            return true;
        }
        default: return true;
    }
}

bool PlayerApp::onNowKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Tab:
        case Key::Back: {
            view_ = View::Folder;
            std::string path = player_.status().path;
            if (!path.empty() && files::parentOf(path) != cwd_) list(files::parentOf(path), files::baseName(path));
            return true;
        }
        case Key::Left: player_.seekBy(-10000); return true;
        case Key::Right: player_.seekBy(10000); return true;
        case Key::Up: player_.previous(); return true;
        case Key::Down: player_.next(); return true;
        case Key::Char:
            if (e.ch == ' ') player_.togglePause();
            if (e.ch == 's' || e.ch == 'S') player_.setShuffle(!player_.shuffle());
            if (e.ch == 'r' || e.ch == 'R') player_.setRepeat(!player_.repeat());
            return true;
        default: return true;
    }
}

void PlayerApp::help(std::vector<KeyHelp>& out) const {
    if (view_ == View::Now) keys::add(out, keys::kPlayerNow);
    else keys::add(out, keys::kPlayerFolder);
}

void PlayerApp::draw(Canvas& c) {
    if (view_ == View::Now) drawNow(c);
    else drawFolder(c);
}

void PlayerApp::drawFolder(Canvas& c) {
    const auto& area = theme::kContent;
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.setTextDatum(top_left);
    c.drawString(widgets::fitText(c, cwd_, area.w - 8).c_str(), area.x + 4, area.y + 2);
    theme::Rect listArea{area.x, area.y + kHeader, area.w, area.h - kHeader};
    c.setFont(&fonts::body);
    auto say = [&](const char* first, const char* second) {
        c.setTextColor(theme::kMuted);
        c.drawString(first, listArea.x + 6, listArea.y + 16);
        if (second) c.drawString(second, listArea.x + 6, listArea.y + 16 + theme::kLineHeight);
    };
    if (!storage_.state().present) return say("No SD card.", nullptr);
    if (listing_) return say("Reading the folder...", nullptr);
    if (!listOk_) return say("This folder can't be read.", nullptr);
    if (entries_.empty() && !showResume_) return say("No Sound Files here.", "WAV, MP3 and FLAC in /music play.");
    std::string playing = player_.active() ? player_.status().path : "";
    widgets::list(
        c, rows_, listArea,
        [&](int row) -> std::string {
            if (showResume_ && row == 0) return "Resume " + withoutExtension(files::baseName(player_.resumePath()));
            const PlayerService::Entry* e = entryAt(row);
            if (!e) return "";
            if (e->folder) return e->name + "/";
            auto it = info_.find(e->name);
            std::string name = it != info_.end() && !it->second.title.empty() ? it->second.title : withoutExtension(e->name);
            return (files::joinPath(cwd_, e->name) == playing ? "> " : "") + name;
        },
        [&](int row) -> std::string {
            if (showResume_ && row == 0) return lengthText(player_.resumeMs());
            const PlayerService::Entry* e = entryAt(row);
            if (!e || e->folder) return "";
            auto it = info_.find(e->name);
            if (it == info_.end()) return "";
            return it->second.why.empty() ? lengthText(it->second.ms) : "?";
        });
    if (!message_.empty()) {
        int y = area.y + area.h - theme::kLineHeight - 2;
        c.fillRect(area.x, y - 1, area.w, theme::kLineHeight + 3, theme::kBackground);
        c.setFont(&fonts::small);
        c.setTextColor(theme::kWarning);
        c.drawString(widgets::fitText(c, message_, area.w - 8).c_str(), area.x + 4, y + 2);
    }
}

void PlayerApp::drawNow(Canvas& c) {
    const auto& area = theme::kContent;
    auto st = player_.status();
    const int x = area.x + 6, w = area.w - 12;
    c.setTextDatum(top_left);
    if (st.mode == PlayerService::Mode::Stopped) {
        c.setFont(&fonts::body);
        c.setTextColor(theme::kMuted);
        c.drawString("Nothing is playing.", x, area.y + 30);
        c.drawString("` for the folder", x, area.y + 30 + theme::kLineHeight);
        return;
    }
    int y = area.y + 6;
    c.setFont(&fonts::large);
    c.setTextColor(theme::kText);
    c.drawString(widgets::fitText(c, st.title, w).c_str(), x, y);
    y += 18;
    c.setFont(&fonts::body);
    c.setTextColor(theme::kMuted);
    std::string by = !st.artist.empty() ? st.artist : files::baseName(files::parentOf(st.path));
    c.drawString(widgets::fitText(c, by, w).c_str(), x, y);
    // Where it is: a bar, the time played and the whole length
    y += 22;
    c.drawRect(x, y, w, 8, theme::kMuted);
    if (st.durationMs) {
        int filled = int(int64_t(w - 2) * std::min(st.positionMs, st.durationMs) / st.durationMs);
        c.fillRect(x + 1, y + 1, filled, 6, st.mode == PlayerService::Mode::Paused ? theme::kMuted : theme::kAccent);
    }
    y += 11;
    c.setFont(&fonts::small);
    c.setTextColor(theme::kText);
    c.drawString(lengthText(st.positionMs).c_str(), x, y);
    if (st.durationMs) {
        c.setTextDatum(top_right);
        c.drawString(lengthText(st.durationMs).c_str(), x + w, y);
        c.setTextDatum(top_left);
    }
    if (st.mode == PlayerService::Mode::Paused) {
        c.setTextColor(theme::kWarning);
        c.drawCenterString("Paused", x + w / 2, y);
    }
    // What it is, and what plays next
    y += 14;
    c.setTextColor(theme::kMuted);
    std::string what = std::to_string(st.place) + "/" + std::to_string(st.count) + "  " + formatName(st.format);
    if (st.bitrate) what += " " + std::to_string(st.bitrate / 1000) + " kbit/s";
    c.drawString(what.c_str(), x, y);
    c.setTextDatum(top_right);
    c.setTextColor(st.repeat ? theme::kAccent : theme::kMuted);
    c.drawString(st.repeat ? "repeat" : "no repeat", x + w, y);
    c.setTextColor(st.shuffle ? theme::kAccent : theme::kMuted);
    c.drawString(st.shuffle ? "shuffle" : "in order", x + w - 52, y);
    c.setTextDatum(top_left);
}

}  // namespace roro
