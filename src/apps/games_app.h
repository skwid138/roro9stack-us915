#pragma once

#include "app.h"
#include "apps/games/asteroids_game.h"
#include "apps/games/game.h"
#include "apps/games/mines_game.h"
#include "apps/games/pong_game.h"
#include "apps/games/snake_game.h"
#include "apps/games/tetris_game.h"
#include "apps/games/twenty48_game.h"
#include "key_mapper.h"
#include "key_value_store.h"
#include "settings.h"

namespace roro {

// The Games App (issue #101): the Games as a row of icons, and the one being played. The rules are in
// lib/games, each Game (apps/games/) plays its own; this starts, pauses and ends them the same way,
// beeps, and keeps the best of each. A Game left in the middle, for the list or for another App, is
// found again paused.
class GamesApp : public App, private GameHost {
   public:
    GamesApp(const KeyMapper& keys, const Settings& settings, KeyValueStore& store)
        : settings_(settings),
          store_(store),
          pong_(*this, keys, store, tilt_),
          snake_(*this),
          tetris_(*this, keys, settings, store),
          mines_(*this, keys),
          twenty48_(*this),
          asteroids_(*this, keys, tilt_) {}

    void onEnter() override;
    void onExit() override;
    bool onKey(const KeyEvent& e) override;
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override;
    // A Game being played is the device in use, key or no key: the screen stays lit.
    bool keepsScreenOn() const override { return game_ && game_->keepsScreenOn() && state_[which_] == GameState::Playing; }

   private:
    static constexpr int kGames = 6;

    void beep(int hz, int ms) override;
    void ended(int score) override;
    void redraw() override { requestRedraw(); }

    void choose(int i);  // -1: the row of games
    void begin();        // a new game of the one chosen
    void pause();
    int best(int i);
    void drawMenu(Canvas& c);

    const Settings& settings_;
    KeyValueStore& store_;
    Tilt tilt_;  // Pong's and Asteroids'
    PongGame pong_;
    SnakeGame snake_;
    TetrisGame tetris_;
    MinesGame mines_;
    Twenty48Game twenty48_;
    AsteroidsGame asteroids_;
    Game* const games_[kGames] = {&pong_, &snake_, &tetris_, &mines_, &twenty48_, &asteroids_};  // the row, in order
    int chosen_ = 0;               // in the row of games
    int which_ = -1;               // the one being played, -1 for the row
    Game* game_ = nullptr;         // and that Game
    GameState state_[kGames] = {GameState::Ready, GameState::Ready, GameState::Ready, GameState::Ready, GameState::Ready, GameState::Ready};
    int best_[kGames] = {-1, -1, -1, -1, -1, -1};  // -1: not read from the store yet
    bool newBest_ = false;
    uint32_t lastMs_ = 0, lastDrawMs_ = 0;
};

}  // namespace roro
