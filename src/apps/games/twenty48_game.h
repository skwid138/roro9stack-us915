#pragma once

#include <memory>

#include "apps/games/game.h"
#include "twenty48.h"

namespace roro {

// 2048: every tile slides with an arrow. It has no clock, so it is never paused: it waits.
class Twenty48Game : public Game {
   public:
    explicit Twenty48Game(GameHost& host) : Game(host) {}

    const char* name() const override { return "2048"; }
    const char* helpTitle() const override { return "Games: 2048"; }
    const char* bestKey() const override { return "best_2048"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;
    bool keepsScreenOn() const override { return false; }
    bool hasClock() const override { return false; }

   private:
    std::unique_ptr<games::Twenty48> twenty48_;
};

}  // namespace roro
