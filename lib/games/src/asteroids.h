#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "game_rng.h"

namespace roro::games {

// What steers the ship in one step: a turn from -1 (as fast as it goes, anticlockwise) to 1
// (clockwise), the thrust held or not, and the trigger pressed since the last step.
struct AsteroidsInput {
    float turn = 0;
    bool thrust = false, fire = false;
};

// How the device's tilt becomes a turn (issue #101's follow-up): leaning it is turning, the
// further the faster, around the angle it was held at when the game began. `lean` and `level`
// are "up" along the device's left-right axis, -1 to 1, as the accelerometer gives it.
float tiltTurn(float lean, float level);

// Asteroids: a ship in the middle of a field that wraps round, rocks that break in two and again
// in two, and bullets that live a moment. Three ships; a new wave when the last rock is gone.
// Lengths are pixels of the 240 x 123 field, times seconds.
class Asteroids {
   public:
    static constexpr float kWidth = 240, kHeight = 123;
    static constexpr float kShipRadius = 4, kTurnSpeed = 4.7f;      // radians a second, at a full turn
    static constexpr float kThrust = 130, kDrag = 0.6f, kTopSpeed = 140;
    static constexpr float kBulletSpeed = 190, kBulletLife = 0.85f;
    static constexpr int kMaxBullets = 4, kLives = 3, kMaxWave = 8;
    static constexpr float kRespawnWait = 1.5f, kShielded = 2.0f;  // seconds out, then seconds safe

    enum Event : uint8_t { Shot = 1, Hit = 2, Died = 4, Wave = 8, Over = 16 };

    struct Rock {
        float x, y, vx, vy;
        uint8_t size;      // 3 large, 2 middle, 1 small
        uint8_t look[8];   // the outline: how far out each of its eight corners is, of 255
        float radius() const;
    };
    struct Bullet {
        float x, y, vx, vy, life;
    };

    explicit Asteroids(uint32_t seed) : rng_(seed) { start(); }
    void start();
    uint8_t step(float seconds, const AsteroidsInput& in);

    float shipX() const { return x_; }
    float shipY() const { return y_; }
    float shipAngle() const { return angle_; }  // radians, 0 pointing up, clockwise
    bool shipShown() const { return wait_ <= 0 && !over_; }
    bool shielded() const { return shield_ > 0; }
    bool thrusting() const { return thrusting_; }
    const std::vector<Rock>& rocks() const { return rocks_; }
    const std::vector<Bullet>& bullets() const { return bullets_; }
    int score() const { return score_; }
    int lives() const { return lives_; }  // ships left, the one flying included
    int wave() const { return wave_; }
    bool over() const { return over_; }
    // For the tests: the rocks set by hand, and the ship put somewhere.
    void setRocks(const std::vector<Rock>& rocks) { rocks_ = rocks; }
    void placeShip(float x, float y, float angle);

   private:
    uint8_t tick(float dt, const AsteroidsInput& in, bool fire);
    void newWave();
    Rock rock(float x, float y, uint8_t size);
    static float wrap(float v, float max);
    static bool touches(float ax, float ay, float bx, float by, float distance);

    Rng rng_;
    std::vector<Rock> rocks_;
    std::vector<Bullet> bullets_;
    float x_ = 0, y_ = 0, vx_ = 0, vy_ = 0, angle_ = 0, wait_ = 0, shield_ = 0;
    int score_ = 0, lives_ = kLives, wave_ = 0;
    bool over_ = false, thrusting_ = false;
};

}  // namespace roro::games
