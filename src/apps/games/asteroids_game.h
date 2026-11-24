#pragma once

#include <memory>

#include "apps/games/game.h"
#include "asteroids.h"
#include "key_mapper.h"

namespace roro {

// Asteroids, steered by leaning the device left and right, or with the arrows.
class AsteroidsGame : public Game {
   public:
    AsteroidsGame(GameHost& host, const KeyMapper& keys, Tilt& tilt) : Game(host), keys_(keys), tilt_(tilt) {}

    const char* name() const override { return "Asteroids"; }
    const char* helpTitle() const override { return "Games: Asteroids"; }
    const char* bestKey() const override { return "best_asteroids"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;

   private:
    const KeyMapper& keys_;
    Tilt& tilt_;
    std::unique_ptr<games::Asteroids> asteroids_;
    bool fired_ = false;
};

}  // namespace roro
