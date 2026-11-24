#pragma once

#include <memory>

#include "apps/games/game.h"
#include "key_mapper.h"
#include "key_value_store.h"
#include "pong.h"

namespace roro {

// Pong against the device, steered with the keys or by tilting it (0 switches, 9 turns it the other
// way up; both remembered). Its best is the longest rally.
class PongGame : public Game {
   public:
    PongGame(GameHost& host, const KeyMapper& keys, KeyValueStore& store, Tilt& tilt) : Game(host), keys_(keys), store_(store), tilt_(tilt) {}

    const char* name() const override { return "Pong"; }
    const char* helpTitle() const override { return "Games: Pong"; }
    const char* bestKey() const override { return "best_pong"; }
    const uint8_t* icon() const override;
    void help(std::vector<KeyHelp>& out) const override;

    void start(uint32_t seed) override;
    bool optionKey(const KeyEvent& e) override;
    void onKey(const KeyEvent& e) override;
    bool tick(uint32_t ms, uint32_t nowMs) override;
    void draw(Canvas& c, const Standing& s) override;
    std::string bestLine(int best) const override { return "longest rally " + std::to_string(best); }

   private:
    bool tiltOn();    // steered by tilting (0 switches, remembered)
    bool inverted();  // and the other way up (9 switches, remembered)

    const KeyMapper& keys_;
    KeyValueStore& store_;
    Tilt& tilt_;
    std::unique_ptr<games::Pong> pong_;
    int tiltOn_ = -1, inverted_ = -1;  // -1: not read from the store yet
    // A key that came as a press since the last step: a tap moves too, held or not.
    int tapMove_ = 0;
    uint32_t tapUntilMs_ = 0;
};

}  // namespace roro
