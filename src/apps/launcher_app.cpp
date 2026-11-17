#include "launcher_app.h"

#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/widgets.h"

namespace roro {

void LauncherApp::onEnter() {
    entries_ = manager_->entries();
    int count = static_cast<int>(entries_.size());
    list_.setCount(count);
    grid_.setCount(count);
    int index = 0;
    for (auto& c : chosen_)
        if (c.first == manager_->openFolder()) index = c.second;
    if (const AppInfo* left = manager_->takeReturning())  // Back from an App: it is the one chosen
        for (int i = 0; i < count; ++i)
            if (entries_[i].app == left) index = i;
    choose(index);
    badges_ = badges();
}

void LauncherApp::choose(int index) {
    list_.select(index);
    grid_.select(index);
    const FolderInfo* level = manager_->openFolder();
    for (auto& c : chosen_)
        if (c.first == level) return (void)(c.second = list_.selected());
    chosen_.push_back({level, list_.selected()});
}

bool LauncherApp::onKey(const KeyEvent& e) {
    bool list = asList();
    switch (e.key) {
        case Key::Up: list ? list_.up() : grid_.up(); break;
        case Key::Down: list ? list_.down() : grid_.down(); break;
        case Key::Left:
            if (list) return false;
            grid_.left();
            break;
        case Key::Right:
            if (list) return false;
            grid_.right();
            break;
        case Key::Select: {
            int i = list_.selected();
            if (i < 0) return true;
            // Copied first: entering a folder shows another level, in entries_.
            const FolderInfo* folder = entries_[i].folder;
            const AppInfo* app = entries_[i].app;
            if (folder) manager_->enterFolder(folder->id);
            else manager_->open(app->id);
            return true;
        }
        case Key::Back: {
            const FolderInfo* left = manager_->openFolder();
            if (!left) return false;  // the top level: nothing above it
            manager_->leaveFolder();
            for (int i = 0; i < static_cast<int>(entries_.size()); ++i)
                if (entries_[i].folder == left) choose(i);
            requestRedraw();
            return true;
        }
        default: return false;
    }
    // The view that didn't move follows.
    choose(list ? list_.selected() : grid_.selected());
    requestRedraw();
    return true;
}

uint32_t LauncherApp::badges() const {
    uint32_t bits = 0;
    for (size_t i = 0; i < entries_.size() && i < 32; ++i)
        if (entries_[i].badge()) bits |= 1u << i;
    return bits;
}

void LauncherApp::update(uint32_t) {
    uint32_t now = badges();
    if (now == badges_) return;
    badges_ = now;
    requestRedraw();
}

void LauncherApp::draw(Canvas& c) {
    if (!asList()) return drawGrid(c);
    widgets::list(c, list_, theme::kContent, [&](int i) { return std::string(entries_[i].title()); },
                  [&](int i) {  // a folder ends with ">", as the Settings' groups do
                      std::string dot = badges_ & (1u << i) ? "*" : "";
                      return entries_[i].folder ? dot + (dot.empty() ? ">" : " >") : dot;
                  });
}

void LauncherApp::drawGrid(Canvas& c) {
    using namespace theme;
    auto& apps = entries_;
    int selected = grid_.selected();
    for (int row = 0; row < kRows; ++row) {
        for (int col = 0; col < kCols; ++col) {
            int i = (grid_.firstVisibleRow() + row) * kCols + col;
            if (i >= static_cast<int>(apps.size())) break;
            int x = kContent.x + col * kTileW, y = kContent.y + row * kTileH;
            int ix = x + (kTileW - icons::kSize) / 2, iy = y + (kTileH - icons::kSize) / 2;
            // As on the website: cyan on black, and the chosen one on a cyan tile with notched corners,
            // in the Status Bar's slate.
            uint16_t ink = i == selected ? kFaint : kAccent;
            if (i == selected) {
                int tx = ix - 6, tw = icons::kSize + 12;
                c.fillRect(tx + 4, y, tw - 8, kTileH, kAccent);
                c.fillRect(tx + 2, y + 2, tw - 4, kTileH - 4, kAccent);
                c.fillRect(tx, y + 4, tw, kTileH - 8, kAccent);
            }
            if (apps[i].icon()) {
                c.drawBitmap(ix, iy, apps[i].icon(), icons::kSize, icons::kSize, ink);
            } else {  // an App without a picture: its first letter, framed
                c.drawRect(ix + 2, iy + 2, icons::kSize - 4, icons::kSize - 4, ink);
                c.setFont(&fonts::large);
                c.setTextColor(ink);
                c.setTextDatum(middle_center);
                c.drawString(std::string(1, apps[i].title()[0]).c_str(), ix + icons::kSize / 2, iy + icons::kSize / 2);
            }
            if (badges_ & (1u << i)) {  // a square dot on the icon's corner, with a margin to stand out from it
                c.fillRect(ix + icons::kSize - 6, iy - 1, 10, 10, i == selected ? kAccent : kBackground);
                c.fillRect(ix + icons::kSize - 4, iy + 1, 6, 6, kWarning);
            }
        }
    }
    // More rows than fit: where these are among them.
    if (grid_.rows() > kRows) {
        int h = kRows * kTileH, barH = h * kRows / grid_.rows();
        c.fillRect(kContent.x + kContent.w - 2, kContent.y + (h - barH) * grid_.firstVisibleRow() / (grid_.rows() - kRows), 2, barH, kMuted);
    }
    if (selected >= 0) {
        c.setFont(&fonts::bold);
        c.setTextColor(kText);
        c.setTextDatum(top_center);
        c.drawString(apps[selected].title(), kContent.x + kContent.w / 2, kContent.y + kRows * kTileH + 1);
    }
    c.setTextDatum(top_left);
}

}  // namespace roro
