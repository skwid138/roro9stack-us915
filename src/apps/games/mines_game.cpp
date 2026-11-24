#include "apps/games/mines_game.h"

#include <algorithm>
#include <cstdio>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace roro {

using games::Mines;

namespace {
constexpr int kMineCell = 12;                            // in pixels: a digit in each reads
constexpr uint32_t kRunAfterMs = 220, kRunEveryMs = 60;  // a held arrow runs the cursor along
}  // namespace

const uint8_t* MinesGame::icon() const { return icons::mines; }

void MinesGame::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGamesMines); }

void MinesGame::start(uint32_t seed) {
    mines_.reset(new Mines(seed));
    cursorCol_ = Mines::kCols / 2;
    cursorRow_ = Mines::kRows / 2;
    runDir_ = -1;
}

void MinesGame::moveCursor(int dc, int dr) {
    cursorCol_ = std::clamp(cursorCol_ + dc, 0, Mines::kCols - 1);
    cursorRow_ = std::clamp(cursorRow_ + dr, 0, Mines::kRows - 1);
}

void MinesGame::onKey(const KeyEvent& e) {
    uint8_t events = 0;
    switch (e.key) {
        case Key::Up: moveCursor(0, -1); break;
        case Key::Down: moveCursor(0, 1); break;
        case Key::Left: moveCursor(-1, 0); break;
        case Key::Right: moveCursor(1, 0); break;
        case Key::Select: events = mines_->dig(cursorCol_, cursorRow_); break;
        case Key::Char:
            if (e.ch == 'f' || e.ch == 'F') events = mines_->flag(cursorCol_, cursorRow_);
            break;
        default: break;
    }
    if (events & Mines::Boom) host_.ended(0);
    else if (events & Mines::Won) host_.ended(std::max<int>(1, static_cast<int>(mines_->seconds())));
    else if (events & Mines::Flagged) host_.beep(660, 10);
    else if (events & Mines::Opened) host_.beep(880, 8);
}

// Drawn when something changed only: the cursor run along, or the clock's seconds.
bool MinesGame::tick(uint32_t ms, uint32_t nowMs) {
    (void)nowMs;
    mines_->tick(ms);
    // An arrow held runs the cursor along, after a moment: the field is thirty cells wide.
    static const Key kArrows[4] = {Key::Up, Key::Right, Key::Down, Key::Left};
    int dir = -1;
    for (int i = 0; i < 4; i++)
        if (keys_.held(kArrows[i])) dir = i;
    if (dir != runDir_) {
        runDir_ = dir;
        runMs_ = 0;
        running_ = false;
    } else if (dir >= 0) {
        runMs_ += ms;
        uint32_t wait = running_ ? kRunEveryMs : kRunAfterMs;
        if (runMs_ >= wait) {
            runMs_ -= wait;
            running_ = true;
            moveCursor(dir == 1 ? 1 : dir == 3 ? -1 : 0, dir == 0 ? -1 : dir == 2 ? 1 : 0);
            host_.redraw();
        }
    }
    if (mines_->seconds() != shownSeconds_) {
        shownSeconds_ = mines_->seconds();
        host_.redraw();
    }
    return false;
}

// The field under a line that says how it stands. No box is drawn over the field when the game
// ends: where the mines were is what one wants to see.
void MinesGame::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int x0 = 0, y0 = area.y + area.h - Mines::kRows * kMineCell;
    static const uint16_t* const kDigit[8] = {&theme::kAccent, &theme::kGood, &theme::kRed, &theme::kViolet,
                                              &theme::kWarning, &theme::kMessage, &theme::kYellow, &theme::kText};
    char line[40];
    c.setFont(&fonts::body);
    c.setTextColor(theme::kMuted);
    int b = s.best;
    bool lost = mines_ && mines_->phase() == Mines::Phase::Lost, won = mines_ && mines_->phase() == Mines::Phase::Won;
    if (lost) {
        c.setTextColor(theme::kWarning);
        std::snprintf(line, sizeof line, "A mine. %lu s", (unsigned long)mines_->seconds());
    } else if (won) {
        c.setTextColor(theme::kGood);
        if (s.newBest) std::snprintf(line, sizeof line, "Cleared in %lu s: a new best", (unsigned long)mines_->seconds());
        else std::snprintf(line, sizeof line, "Cleared in %lu s", (unsigned long)mines_->seconds());
    } else std::snprintf(line, sizeof line, "%d mines", mines_ ? mines_->minesLeft() : Mines::kMines);
    c.drawString(line, 2, area.y + 1);
    c.setTextColor(theme::kMuted);
    c.setTextDatum(top_right);
    if (b > 0) std::snprintf(line, sizeof line, "%lu s   best %d", (unsigned long)(mines_ ? mines_->seconds() : 0), b);
    else std::snprintf(line, sizeof line, "%lu s", (unsigned long)(mines_ ? mines_->seconds() : 0));
    c.drawString(line, area.w - 2, area.y + 1);
    c.setTextDatum(top_left);

    c.setFont(&fonts::bold);
    c.setTextDatum(middle_center);
    for (int row = 0; row < Mines::kRows; row++)
        for (int col = 0; col < Mines::kCols; col++) {
            int x = x0 + col * kMineCell, y = y0 + row * kMineCell;
            bool open = mines_ && mines_->open(col, row), flagged = mines_ && mines_->flagged(col, row);
            bool mine = mines_ && mines_->mine(col, row);
            if (lost && mine && !flagged) {  // where they were; the one dug is the bright one
                c.fillRect(x, y, kMineCell - 1, kMineCell - 1, open ? theme::kRed : theme::kFaint);
                c.fillCircle(x + kMineCell / 2 - 1, y + kMineCell / 2 - 1, 3, open ? theme::kText : theme::kRed);
            } else if (!open) {
                c.fillRect(x, y, kMineCell - 1, kMineCell - 1, theme::kFaint);
                if (flagged) {  // a little flag on a pole; a wrong one goes pale when the game is lost
                    uint16_t colour = lost && !mine ? theme::kMuted : theme::kWarning;
                    c.fillTriangle(x + 4, y + 2, x + 4, y + 6, x + 8, y + 4, colour);
                    c.drawFastVLine(x + 4, y + 2, 7, colour);
                }
            } else if (int n = mines_->around(col, row)) {
                c.setTextColor(*kDigit[n - 1]);
                c.drawString(std::to_string(n).c_str(), x + kMineCell / 2, y + kMineCell / 2);
            }
        }
    c.setTextDatum(top_left);
    if (s.state == GameState::Playing)
        c.drawRect(x0 + cursorCol_ * kMineCell - 1, y0 + cursorRow_ * kMineCell - 1, kMineCell + 1, kMineCell + 1, theme::kText);
    if (s.state == GameState::Ready) drawBanner(c, "Minesweeper", b > 0 ? "cleared in " + std::to_string(b) + " s" : std::to_string(Mines::kMines) + " mines");
    else if (s.state == GameState::Paused) drawBanner(c, "Paused", "");
}

}  // namespace roro
