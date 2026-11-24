#include "apps/games/tetris_game.h"

#include <M5Unified.h>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace roro {

using games::Tetris;
using games::TetrisInput;

namespace {
constexpr int kCell = 6;            // in pixels
constexpr uint32_t kBreathMs = 25;  // of silence at the end of each note, so two alike are two
// The tune sits under the beeps: its channel at 82, about 10 dB below theirs (audio::kToneVolume; both
// channel and speaker volumes count squared). How loud both are is the Volume's, set for every sound.
constexpr uint8_t kTuneVolume = 82;

// The seven pieces in the theme's seven accents: they follow the theme chosen.
uint16_t pieceColor(uint8_t kind) {
    switch (kind) {
        case 1: return theme::kAccent;
        case 2: return theme::kYellow;
        case 3: return theme::kViolet;
        case 4: return theme::kGood;
        case 5: return theme::kRed;
        case 6: return theme::kMessage;
        default: return theme::kWarning;
    }
}
}  // namespace

const uint8_t* TetrisGame::icon() const { return icons::tetris; }

void TetrisGame::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGamesTetris); }

void TetrisGame::start(uint32_t seed) {
    tetris_.reset(new Tetris(seed));
    tune_.restart();
    tapped_ = TetrisInput();
}

bool TetrisGame::musicOn() {
    if (music_ < 0) {
        int32_t stored = 1;
        music_ = store_.getInt("tetris_music", stored) ? (stored != 0) : 1;  // on, until switched off
    }
    return music_ == 1;
}

bool TetrisGame::optionKey(const KeyEvent& e) {
    if (e.key != Key::Char || e.ch != '0') return false;  // the tune, on or off, whatever the game is doing
    music_ = musicOn() ? 0 : 1;
    store_.putInt("tetris_music", music_);
    if (!music_) quietTune();
    return true;
}

void TetrisGame::onKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Up: tapped_.rotate = true; break;
        case Key::Left: tapped_.left = true; break;
        case Key::Right: tapped_.right = true; break;
        case Key::Down: tapped_.soft = true; break;
        case Key::Char:
            if (e.ch == 'z' || e.ch == 'Z') tapped_.rotateBack = true;
            else if (e.ch == '1') tapped_.hardDrop = true;  // far from the arrows: not hit by mistake
            break;
        default: break;
    }
}

bool TetrisGame::tick(uint32_t ms, uint32_t nowMs) {
    (void)nowMs;
    TetrisInput in = tapped_;
    tapped_ = TetrisInput();
    in.left |= keys_.held(Key::Left);
    in.right |= keys_.held(Key::Right);
    in.soft |= keys_.held(Key::Down);
    uint8_t events = tetris_->step(ms, in);
    bool over = events & Tetris::Over;
    if (over) host_.ended(tetris_->score());
    else if (events & Tetris::LevelUp) host_.beep(1320, 120);
    else if (events & Tetris::Lines) host_.beep(tetris_->lastCleared() == 4 ? 1320 : 880, 60);
    else if (events & Tetris::Locked) host_.beep(220, 12);
    games::Note note{};
    uint32_t length = 0;
    tune_.setEighthMs(games::korobeiniki::eighthMsAt(tetris_->level()));  // it hurries as the game does
    // Not a note more once the game is over: ended() has just stopped the tune.
    if (!over && musicOn() && settings_.getBool(Setting::Sound) && tune_.step(ms, note, length) && note.hz) {
        M5.Speaker.setChannelVolume(kTuneChannel, kTuneVolume);
        M5.Speaker.tone(note.hz, length - kBreathMs, kTuneChannel, true);
    }
    return true;
}

void TetrisGame::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int w = Tetris::kCols * kCell, h = Tetris::kRows * kCell, x0 = (area.w - w) / 2, y0 = area.y + 1;
    c.drawFastVLine(x0 - 1, y0, h + 1, theme::kMuted);
    c.drawFastVLine(x0 + w, y0, h + 1, theme::kMuted);
    c.drawFastHLine(x0 - 1, y0 + h, w + 2, theme::kMuted);
    auto block = [&](int x, int y, uint8_t kind) { c.fillRect(x, y, kCell - 1, kCell - 1, pieceColor(kind)); };

    c.setFont(&fonts::body);
    const int right = x0 + w + 12, left = 6;
    auto readout = [&](int x, int y, const char* label, int value) {
        c.setTextColor(theme::kMuted);
        c.drawString(label, x, y);
        c.setTextColor(theme::kText);
        c.drawString(std::to_string(value).c_str(), x, y + theme::kLineHeight);
    };
    readout(left, area.y + 4, "Score", tetris_ ? tetris_->score() : 0);
    readout(left, area.y + 38, "Best", s.best);
    readout(left, area.y + 72, "Lines", tetris_ ? tetris_->lines() : 0);
    c.setTextColor(theme::kMuted);
    c.drawString("Next", right, area.y + 4);
    readout(right, area.y + 72, "Level", tetris_ ? tetris_->level() + 1 : 1);
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString(!settings_.getBool(Setting::Sound) ? "sound off" : musicOn() ? "music on" : "music off", right, area.y + area.h - 10);
    c.setFont(&fonts::body);

    if (tetris_) {
        for (int row = 0; row < Tetris::kRows; row++)
            for (int col = 0; col < Tetris::kCols; col++)
                if (uint8_t kind = tetris_->cell(col, row)) block(x0 + col * kCell, y0 + row * kCell, kind);
        if (s.state != GameState::Over)
            for (auto& cell : Tetris::cells(tetris_->piece()))
                if (cell.row >= 0) block(x0 + cell.col * kCell, y0 + cell.row * kCell, tetris_->piece().kind);
        Tetris::Piece next{tetris_->next(), 0, 0, 0};
        for (auto& cell : Tetris::cells(next)) block(right + cell.col * kCell, area.y + 22 + cell.row * kCell, next.kind);
    }
    if (s.state == GameState::Ready) drawBanner(c, "Tetris", "");
    else if (s.state == GameState::Paused) drawBanner(c, "Paused", "");
    else if (s.state == GameState::Over)
        drawBanner(c, "Game over", s.newBest ? "a new best: " + std::to_string(tetris_->score()) : std::to_string(tetris_->lines()) + " lines");
}

}  // namespace roro
