#include "apps/games/pong_game.h"

#include <cstdio>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"

namespace roro {

using games::Pong;

namespace {
constexpr uint32_t kTapMs = 70;  // how long a tap moves the paddle
}  // namespace

const uint8_t* PongGame::icon() const { return icons::pong; }

void PongGame::help(std::vector<KeyHelp>& out) const { keys::add(out, keys::kGamesPong); }

void PongGame::start(uint32_t seed) {
    pong_.reset(new Pong(seed));
    tilt_.setLevel();
    tapMove_ = 0;
}

bool PongGame::tiltOn() {
    if (tiltOn_ < 0) {
        int32_t stored = 0;
        tiltOn_ = store_.getInt("pong_tilt", stored) && stored == 1 ? 1 : 0;  // the keys, until switched
    }
    return tiltOn_ == 1;
}

bool PongGame::inverted() {
    if (inverted_ < 0) {
        int32_t stored = 0;
        inverted_ = store_.getInt("pong_invert", stored) && stored == 1 ? 1 : 0;
    }
    return inverted_ == 1;
}

bool PongGame::optionKey(const KeyEvent& e) {
    if (e.key != Key::Char) return false;
    if (e.ch == '0') {  // the keys, or tilting: at any moment
        tiltOn_ = tiltOn() ? 0 : 1;
        store_.putInt("pong_tilt", tiltOn_);
        tilt_.setLevel();  // however it is held when switched is the middle
        return true;
    }
    if (e.ch == '9') {  // tilting the other way up
        inverted_ = inverted() ? 0 : 1;
        store_.putInt("pong_invert", inverted_);
        return true;
    }
    return false;
}

void PongGame::onKey(const KeyEvent& e) {
    if (e.key != Key::Up && e.key != Key::Down) return;
    tapMove_ = e.key == Key::Up ? -1 : 1;
    tapUntilMs_ = nowMs() + kTapMs;
}

bool PongGame::tick(uint32_t ms, uint32_t nowMs) {
    float move = keys_.held(Key::Up) ? -1 : keys_.held(Key::Down) ? 1 : 0;
    if (!move && static_cast<int32_t>(tapUntilMs_ - nowMs) > 0) move = tapMove_;
    if (tiltOn()) {  // tilted: the paddle rolls to the low side, the keys still win
        tilt_.read();
        float pitch = inverted() ? 2 * tilt_.pitchLevel - tilt_.pitch : tilt_.pitch;  // the other way up: mirrored round the middle
        if (!move) move = games::moveToward(pong_->playerY(), games::tiltTarget(pitch, tilt_.pitchLevel));
    }
    uint8_t events = pong_->step(ms / 1000.0f, move);
    if (events & Pong::Over) host_.ended(pong_->longestRally());
    else if (events & Pong::Point) host_.beep(330, 120);
    else if (events & Pong::Hit) host_.beep(880, 15);
    else if (events & Pong::Wall) host_.beep(440, 10);
    return true;
}

void PongGame::draw(Canvas& c, const Standing& s) {
    const auto& area = theme::kContent;
    const int top = area.y;
    for (int y = top + 2; y < top + static_cast<int>(Pong::kHeight); y += 8) c.drawFastVLine(area.w / 2, y, 4, theme::kFaint);
    if (pong_) {
        char score[8];
        c.setFont(&fonts::large);
        c.setTextColor(theme::kMuted);
        c.setTextDatum(top_center);
        std::snprintf(score, sizeof score, "%d", pong_->playerScore());
        c.drawString(score, area.w / 2 - 24, top + 3);
        std::snprintf(score, sizeof score, "%d", pong_->deviceScore());
        c.drawString(score, area.w / 2 + 24, top + 3);
        c.setTextDatum(top_left);
        const int ph = static_cast<int>(Pong::kPaddleH), pw = static_cast<int>(Pong::kPaddleW), m = static_cast<int>(Pong::kMargin);
        c.fillRect(m, top + static_cast<int>(pong_->playerY()) - ph / 2, pw, ph, theme::kAccent);
        c.fillRect(area.w - m - pw, top + static_cast<int>(pong_->deviceY()) - ph / 2, pw, ph, theme::kWarning);
        const int b = static_cast<int>(Pong::kBall);
        c.fillRect(static_cast<int>(pong_->ballX()) - b / 2, top + static_cast<int>(pong_->ballY()) - b / 2, b, b, theme::kText);
    }
    c.setFont(&fonts::small);
    c.setTextColor(theme::kMuted);
    c.drawString(!tiltOn() ? "keys" : inverted() ? "tilt, inverted" : "tilt", 2, top + 2);
    int b = s.best;
    std::string bestLine = b > 0 ? "longest rally " + std::to_string(b) : "first to 7";
    if (s.state == GameState::Ready) drawBanner(c, "Pong", bestLine);
    else if (s.state == GameState::Paused) drawBanner(c, "Paused", "");
    else if (s.state == GameState::Over)
        drawBanner(c, pong_->playerWon() ? "You win" : "The device wins",
                   s.newBest ? "a new longest rally: " + std::to_string(b) : "rally " + std::to_string(pong_->longestRally()) + ", best " + std::to_string(b));
}

}  // namespace roro
