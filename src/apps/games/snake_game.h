#pragma once

#include <memory>

#include "apps/games/game.h"
#include "snake.h"

namespace roro {

// Snake: the arrows turn it, the walls bite.
class SnakeGame : public Game {
   public:
    explicit SnakeGame(GameHost& host) : Game(host) {}

    const char* name() const override { return "Snake"; }
    const char* helpTitle() const override { return "Games: Snake"; }
    const char* bestKey() const override { return "best_snake"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;

   private:
    std::unique_ptr<games::Snake> snake_;
};

}  // namespace roro
