#include "apps/games_app.h"

#include <M5Unified.h>
#include <esp_random.h>

#include <algorithm>
#include <string>

#include "app_keys.h"
#include "ui/fonts.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "platform/clock.h"

namespace roro {

namespace {
constexpr uint32_t kFrameMs = 33;  // 30 pictures a second while a Game runs
}  // namespace

void GamesApp::beep(int hz, int ms) {
    if (settings_.getBool(Setting::Sound)) M5.Speaker.tone(hz, ms, kBeepChannel, true);
}

int GamesApp::best(int i) {
    if (best_[i] < 0) {
        int32_t stored = 0;
        best_[i] = store_.getInt(games_[i]->bestKey(), stored) && stored > 0 ? stored : 0;
    }
    return best_[i];
}

void GamesApp::choose(int i) {
    which_ = i;
    game_ = i < 0 ? nullptr : games_[i];
}

void GamesApp::onEnter() {
    lastMs_ = nowMs();
    requestRedraw();
}

void GamesApp::pause() {
    if (game_ && game_->hasClock() && state_[which_] == GameState::Playing) state_[which_] = GameState::Paused;
    quietTune();
}

void GamesApp::onExit() { pause(); }

void GamesApp::begin() {
    game_->start(esp_random());
    state_[which_] = GameState::Playing;
    newBest_ = false;
    lastMs_ = nowMs();
}

void GamesApp::ended(int score) {
    state_[which_] = GameState::Over;
    quietTune();
    newBest_ = game_->beats(score, best(which_));
    if (newBest_) {
        best_[which_] = score;
        store_.putInt(game_->bestKey(), score);
    }
    beep(newBest_ ? 1320 : 220, 250);
}

bool GamesApp::onKey(const KeyEvent& e) {
    requestRedraw();
    if (!game_) {
        switch (e.key) {
            case Key::Left: chosen_ = (chosen_ + kGames - 1) % kGames; return true;
            case Key::Right: chosen_ = (chosen_ + 1) % kGames; return true;
            case Key::Select:
                choose(chosen_);
                lastMs_ = nowMs();
                return true;
            default: return false;  // Back leaves the App
        }
    }
    GameState& state = state_[which_];
    if (game_->optionKey(e)) return true;
    if (e.key == Key::Back) {  // to the other games; this one waits
        pause();
        choose(-1);
        return true;
    }
    if (!game_->hasClock() && state != GameState::Ready && state != GameState::Over) {  // nothing to pause or carry on
        state = GameState::Playing;
        game_->onKey(e);
        return true;
    }
    if (state == GameState::Ready || state == GameState::Over) {
        if (e.key == Key::Select) begin();
        return true;
    }
    if (state == GameState::Paused) {  // any key carries on
        state = GameState::Playing;
        lastMs_ = nowMs();
        return true;
    }
    if (e.key == Key::Char && (e.ch == 'p' || e.ch == 'P')) {
        pause();
        return true;
    }
    game_->onKey(e);
    return true;
}

void GamesApp::update(uint32_t nowMs) {
    uint32_t ms = std::min<uint32_t>(nowMs - lastMs_, 100);
    if (!game_ || state_[which_] != GameState::Playing) {
        lastMs_ = nowMs;
        return;
    }
    if (ms == 0) return;
    lastMs_ = nowMs;
    if (!game_->tick(ms, nowMs)) return;  // one that waits for a move asks to be drawn itself
    if (nowMs - lastDrawMs_ >= kFrameMs) {
        lastDrawMs_ = nowMs;
        requestRedraw();
    }
}

void GamesApp::help(std::vector<KeyHelp>& out) const {
    if (game_) game_->help(out);
    else keys::add(out, keys::kGames);
}

const char* GamesApp::helpTitle() const { return game_ ? game_->helpTitle() : nullptr; }

// The Games as the Launcher shows Apps: an icon each, the chosen one on a cyan tile, its
// name under the row. A Game waiting paused has the Launcher's orange dot.
void GamesApp::drawMenu(Canvas& c) {
    using namespace theme;
    const int tileW = 40, tileH = 36, x0 = (kContent.w - kGames * tileW) / 2, y = kContent.y + 24;  // six fill the width
    // A Game with no clock is never paused: one left in the middle is waiting.
    auto waiting = [&](int i) { return !games_[i]->hasClock() && state_[i] == GameState::Playing; };
    for (int i = 0; i < kGames; i++) {
        int x = x0 + i * tileW, ix = x + (tileW - icons::kSize) / 2, iy = y + (tileH - icons::kSize) / 2;
        bool chosen = i == chosen_;
        if (chosen) {
            int tw = std::min(icons::kSize + 12, tileW), tx = ix - (tw - icons::kSize) / 2;
            c.fillRect(tx + 4, y, tw - 8, tileH, kAccent);
            c.fillRect(tx + 2, y + 2, tw - 4, tileH - 4, kAccent);
            c.fillRect(tx, y + 4, tw, tileH - 8, kAccent);
        }
        widgets::icon(c, ix, iy, games_[i]->icon(), 2, chosen ? kFaint : kAccent);
        if (state_[i] == GameState::Paused || waiting(i)) {  // a game is waiting
            c.fillRect(ix + icons::kSize - 6, iy - 1, 10, 10, chosen ? kAccent : kBackground);
            c.fillRect(ix + icons::kSize - 4, iy + 1, 6, 6, kWarning);
        }
    }
    c.setTextDatum(top_center);
    c.setFont(&fonts::bold);
    c.setTextColor(kText);
    c.drawString(games_[chosen_]->name(), kContent.w / 2, y + tileH + 8);
    int b = best(chosen_);
    std::string under = state_[chosen_] == GameState::Paused ? "paused" : waiting(chosen_) ? "waiting" : "";
    if (b > 0) under += (under.empty() ? "" : ", ") + games_[chosen_]->bestLine(b);
    c.setFont(&fonts::body);
    c.setTextColor(kMuted);
    c.drawString(under.c_str(), kContent.w / 2, y + tileH + 8 + kLineHeight + 2);
    c.setTextDatum(top_left);
}

void GamesApp::draw(Canvas& c) {
    c.setTextDatum(top_left);
    lastDrawMs_ = nowMs();
    if (game_) game_->draw(c, Standing{state_[which_], best(which_), newBest_});
    else drawMenu(c);
}

}  // namespace roro
