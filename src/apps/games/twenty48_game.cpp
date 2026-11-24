#include "apps/games/twenty48_game.h"

#include <algorithm>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace roro {

using games::Twenty48;

const uint8_t* Twenty48Game::icon() const { return icons::twenty48; }

void Twenty48Game::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGames2048); }

void Twenty48Game::start(uint32_t seed) { twenty48_.reset(new Twenty48(seed)); }

void Twenty48Game::onKey(const KeyEvent& e) {
    using Dir = Twenty48::Dir;
    uint8_t events = 0;
    switch (e.key) {
        case Key::Up: events = twenty48_->slide(Dir::Up); break;
        case Key::Down: events = twenty48_->slide(Dir::Down); break;
        case Key::Left: events = twenty48_->slide(Dir::Left); break;
        case Key::Right: events = twenty48_->slide(Dir::Right); break;
        default: break;
    }
    if (events & Twenty48::Over) host_.ended(static_cast<int>(twenty48_->score()));
    else if (events & Twenty48::Reached) host_.beep(1320, 250);
    else if (events & Twenty48::Merged) host_.beep(880, 10);
}

bool Twenty48Game::tick(uint32_t ms, uint32_t nowMs) {
    (void)ms;
    (void)nowMs;
    return false;  // it only moves when a key says so
}

// The board in the middle, the score beside it.
void Twenty48Game::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int tile = 27, gap = 3, size = 4 * tile + 5 * gap, x0 = (area.w - size) / 2, y0 = area.y;
    c.fillRect(x0, y0, size, size, theme::kBar);
    // A colour a power of two, round the theme's accents; the low ones are quiet.
    static const uint16_t* const kTile[] = {&theme::kFaint, &theme::kMuted, &theme::kAccent, &theme::kGood, &theme::kYellow, &theme::kWarning,
                                            &theme::kRed, &theme::kMessage, &theme::kViolet, &theme::kAccent, &theme::kText};
    c.setTextDatum(middle_center);
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 4; col++) {
            int x = x0 + gap + col * (tile + gap), y = y0 + gap + row * (tile + gap);
            uint8_t p = twenty48_ ? twenty48_->power(col, row) : 0;
            if (!p) {
                c.fillRect(x, y, tile, tile, theme::kBackground);
                continue;
            }
            c.fillRect(x, y, tile, tile, *kTile[std::min<int>(p, 11) - 1]);
            uint32_t v = twenty48_->value(col, row);
            c.setFont(v < 100 ? &fonts::bold : v < 10000 ? &fonts::medium : &fonts::small);
            c.setTextColor(p == 1 ? theme::kText : theme::kBackground);
            c.drawString(std::to_string(v).c_str(), x + tile / 2 + 1, y + tile / 2 + 1);
        }
    c.setTextDatum(top_left);
    c.setFont(&fonts::body);
    auto readout = [&](int x, int y, const char* label, uint32_t value) {
        c.setTextColor(theme::kMuted);
        c.drawString(label, x, y);
        c.setTextColor(theme::kText);
        c.drawString(std::to_string(value).c_str(), x, y + theme::kLineHeight);
    };
    readout(6, area.y + 4, "Score", twenty48_ ? twenty48_->score() : 0);
    readout(x0 + size + 8, area.y + 4, "Best", static_cast<uint32_t>(s.best));
    c.setFont(&fonts::small);
    if (s.state == GameState::Over) {
        c.setTextColor(theme::kWarning);
        c.drawString("No move", 6, area.y + area.h - 20);
        c.drawString(s.newBest ? "left: a best" : "left", 6, area.y + area.h - 10);
    } else if (twenty48_ && twenty48_->reached()) {
        c.setTextColor(theme::kGood);
        c.drawString("2048!", 6, area.y + area.h - 10);
    }
    if (s.state == GameState::Ready) drawBanner(c, "2048", s.best > 0 ? "best " + std::to_string(s.best) : "");
}

}  // namespace roro
