#pragma once

#include <memory>

#include "apps/games/game.h"
#include "key_mapper.h"
#include "key_value_store.h"
#include "settings.h"
#include "tetris.h"
#include "tune.h"

namespace roro {

// Tetris, with its tune (Korobeiniki) under the beeps: 0 switches it, remembered.
class TetrisGame : public Game {
   public:
    TetrisGame(GameHost& host, const KeyMapper& keys, const Settings& settings, KeyValueStore& store)
        : Game(host), keys_(keys), settings_(settings), store_(store) {}

    const char* name() const override { return "Tetris"; }
    const char* helpTitle() const override { return "Games: Tetris"; }
    const char* bestKey() const override { return "best_tetris"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    bool optionKey(const KeyEvent& e) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;

   private:
    bool musicOn();

    const KeyMapper& keys_;
    const Settings& settings_;
    KeyValueStore& store_;
    std::unique_ptr<games::Tetris> tetris_;
    // Keys that came as presses since the last step: a tap moves too, held or not.
    games::TetrisInput tapped_;
    games::TunePlayer tune_{games::korobeiniki::at, games::korobeiniki::kCount, games::korobeiniki::kEighthMs};
    int music_ = -1;  // -1: not read from the store yet
};

}  // namespace roro
