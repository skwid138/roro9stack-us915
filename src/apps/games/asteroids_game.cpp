#include "apps/games/asteroids_game.h"

#include <cmath>
#include <cstdio>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"

namespace roro {

using games::Asteroids;

namespace {
// Which way a lean turns the ship. The sensor's x runs to the device's right (the Compass's level
// found that): leaning right brings it down, and that is a clockwise turn.
constexpr float kLeanSign = -1.0f;
}  // namespace

const uint8_t* AsteroidsGame::icon() const { return icons::asteroids; }

void AsteroidsGame::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGamesAsteroids); }

void AsteroidsGame::start(uint32_t seed) {
    asteroids_.reset(new Asteroids(seed));
    tilt_.setLevel();
    fired_ = false;
}

void AsteroidsGame::onKey(const KeyEvent& e) {
    if (e.key == Key::Down) fired_ = true;  // . fires; ; held is thrust, read in tick()
}

bool AsteroidsGame::tick(uint32_t ms, uint32_t nowMs) {
    (void)nowMs;
    games::AsteroidsInput in;
    tilt_.read();
    in.turn = kLeanSign * games::tiltTurn(tilt_.lean, tilt_.level);
    if (keys_.held(Key::Left)) in.turn = -1;  // the arrows too, for a device on a table
    if (keys_.held(Key::Right)) in.turn = 1;
    in.thrust = keys_.held(Key::Up);
    in.fire = fired_;
    fired_ = false;
    uint8_t events = asteroids_->step(ms / 1000.0f, in);
    if (events & Asteroids::Over) host_.ended(asteroids_->score());
    else if (events & Asteroids::Died) host_.beep(150, 300);
    else if (events & Asteroids::Wave) host_.beep(990, 120);
    else if (events & Asteroids::Hit) host_.beep(300, 30);
    else if (events & Asteroids::Shot) host_.beep(1400, 8);
    return true;
}

// In outlines: the rocks, the ship, the bullets, and a line of figures along the top.
void AsteroidsGame::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int top = area.y;
    if (asteroids_) {
        for (auto& r : asteroids_->rocks()) {
            float radius = r.radius();
            // A rock across an edge is drawn on both sides of it, as the field wraps round.
            for (float ox : {-Asteroids::kWidth, 0.0f, Asteroids::kWidth})
                for (float oy : {-Asteroids::kHeight, 0.0f, Asteroids::kHeight}) {
                    float x = r.x + ox, y = r.y + oy;
                    if (x < -radius || x > Asteroids::kWidth + radius || y < -radius || y > Asteroids::kHeight + radius) continue;
                    int px[8], py[8];
                    for (int k = 0; k < 8; k++) {
                        float a = k * 0.785398f, d = radius * r.look[k] / 255.0f;
                        px[k] = static_cast<int>(std::lround(x + std::sin(a) * d));
                        py[k] = top + static_cast<int>(std::lround(y - std::cos(a) * d));
                    }
                    for (int k = 0; k < 8; k++) c.drawLine(px[k], py[k], px[(k + 1) % 8], py[(k + 1) % 8], theme::kText);
                }
        }
        for (auto& b : asteroids_->bullets()) c.fillRect(static_cast<int>(b.x), top + static_cast<int>(b.y), 2, 2, theme::kYellow);
        // The ship: a dart pointing where it goes. Shielded, it blinks.
        if (asteroids_->shipShown() && (!asteroids_->shielded() || (nowMs() / 120) % 2)) {
            float a = asteroids_->shipAngle(), sn = std::sin(a), co = std::cos(a);
            auto at = [&](float dx, float dy, int& x, int& y) {
                x = static_cast<int>(std::lround(asteroids_->shipX() + dx * co - dy * sn));
                y = top + static_cast<int>(std::lround(asteroids_->shipY() + dx * sn + dy * co));
            };
            int nx, ny, lx, ly, rx, ry, bx, by;
            at(0, -6, nx, ny);
            at(-4, 4, lx, ly);
            at(4, 4, rx, ry);
            at(0, 2, bx, by);
            c.drawLine(nx, ny, lx, ly, theme::kAccent);
            c.drawLine(nx, ny, rx, ry, theme::kAccent);
            c.drawLine(lx, ly, bx, by, theme::kAccent);
            c.drawLine(rx, ry, bx, by, theme::kAccent);
            if (asteroids_->thrusting() && (nowMs() / 60) % 2) {
                int fx, fy;
                at(0, 7, fx, fy);
                c.drawLine(bx, by, fx, fy, theme::kWarning);
            }
        }
    }
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    char line[32];
    std::snprintf(line, sizeof line, "%d", asteroids_ ? asteroids_->score() : 0);
    c.drawString(line, 2, top + 1);
    c.setTextDatum(top_right);
    std::snprintf(line, sizeof line, "wave %d  ships %d", asteroids_ ? asteroids_->wave() : 1, asteroids_ ? asteroids_->lives() : Asteroids::kLives);
    c.drawString(line, area.w - 2, top + 1);
    c.setTextDatum(top_left);
    int b = s.best;
    if (s.state == GameState::Ready) drawBanner(c, "Asteroids", b > 0 ? "best " + std::to_string(b) : "lean to turn");
    else if (s.state == GameState::Paused) drawBanner(c, "Paused", "");
    else if (s.state == GameState::Over)
        drawBanner(c, "Game over", s.newBest ? "a new best: " + std::to_string(asteroids_->score()) : std::to_string(asteroids_->score()) + ", best " + std::to_string(b));
}

}  // namespace roro
