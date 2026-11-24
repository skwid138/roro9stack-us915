#include "apps/games/snake_game.h"

#include <cstdio>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace roro {

using games::Snake;

namespace {
constexpr int kCell = 6;  // in pixels
}  // namespace

const uint8_t* SnakeGame::icon() const { return icons::snake; }

void SnakeGame::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGamesSnake); }

void SnakeGame::start(uint32_t seed) { snake_.reset(new Snake(seed)); }

void SnakeGame::onKey(const KeyEvent& e) {
    switch (e.key) {
        case Key::Up: snake_->turn(Snake::Dir::Up); break;
        case Key::Down: snake_->turn(Snake::Dir::Down); break;
        case Key::Left: snake_->turn(Snake::Dir::Left); break;
        case Key::Right: snake_->turn(Snake::Dir::Right); break;
        default: break;
    }
}

bool SnakeGame::tick(uint32_t ms, uint32_t nowMs) {
    (void)nowMs;
    uint8_t events = snake_->step(ms);
    if (events & Snake::Died) host_.ended(snake_->score());
    else if (events & Snake::Ate) host_.beep(990, 25);
    return true;
}

void SnakeGame::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int w = Snake::kCols * kCell, h = Snake::kRows * kCell, x0 = (area.w - w) / 2, y0 = area.y + area.h - h - 1;
    c.drawRect(x0 - 1, y0 - 1, w + 2, h + 2, theme::kFaint);
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    char line[32];
    std::snprintf(line, sizeof line, "%d", snake_ ? snake_->score() : 0);
    c.drawString(line, x0, area.y);
    std::snprintf(line, sizeof line, "best %d", s.best);
    c.setTextDatum(top_right);
    c.drawString(line, x0 + w, area.y);
    c.setTextDatum(top_left);
    if (snake_) {
        auto f = snake_->food();
        c.fillRect(x0 + f.col * kCell + 1, y0 + f.row * kCell + 1, kCell - 2, kCell - 2, theme::kWarning);
        bool head = true;
        for (auto& cell : snake_->body()) {
            c.fillRect(x0 + cell.col * kCell, y0 + cell.row * kCell, kCell - 1, kCell - 1, head ? theme::kText : theme::kGood);
            head = false;
        }
    }
    if (s.state == GameState::Ready) drawBanner(c, "Snake", "the walls bite");
    else if (s.state == GameState::Paused) drawBanner(c, "Paused", "");
    else if (s.state == GameState::Over)
        drawBanner(c, "Game over", s.newBest ? "a new best: " + std::to_string(snake_->score()) : std::to_string(snake_->score()) + ", best " + std::to_string(s.best));
}

}  // namespace roro
