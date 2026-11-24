#pragma once

#include <memory>

#include "apps/games/game.h"
#include "key_mapper.h"
#include "mines.h"

namespace roro {

// Minesweeper: a cursor on the field, run along by a held arrow. Its best is the fewest seconds a
// field took to clear.
class MinesGame : public Game {
   public:
    MinesGame(GameHost& host, const KeyMapper& keys) : Game(host), keys_(keys) {}

    const char* name() const override { return "Minesweeper"; }
    const char* helpTitle() const override { return "Games: Minesweeper"; }
    const char* bestKey() const override { return "best_mines"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;
    // The score is the seconds a cleared field took, where less is better; 0 says it was not cleared.
    bool beats(int score, int best) const override { return score > 0 && (best == 0 || score < best); }
    std::string bestLine(int best) const override { return "cleared in " + std::to_string(best) + " s"; }
    bool keepsScreenOn() const override { return false; }

   private:
    void moveCursor(int dc, int dr);

    const KeyMapper& keys_;
    std::unique_ptr<games::Mines> mines_;
    // The cursor, and the arrow held to run it along.
    int cursorCol_ = 0, cursorRow_ = 0, runDir_ = -1;
    uint32_t runMs_ = 0, shownSeconds_ = 0;
    bool running_ = false;
};

}  // namespace roro
