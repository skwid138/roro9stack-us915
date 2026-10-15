#include "asteroids.h"

#include <algorithm>
#include <cmath>

namespace roro::games {

namespace {
constexpr float kTick = 0.004f;
constexpr float kDeadZone = 0.05f, kFullLean = 0.35f;  // about 3 degrees of lean, and 20
constexpr int kRockScore[4] = {0, 100, 50, 20};
constexpr float kPi = 3.14159265f;
}  // namespace

float tiltTurn(float lean, float level) {
    float d = lean - level;
    float magnitude = std::fabs(d);
    if (magnitude < kDeadZone) return 0;
    float t = std::min(1.0f, (magnitude - kDeadZone) / (kFullLean - kDeadZone));
    return d > 0 ? t : -t;
}

float Asteroids::Rock::radius() const { return size == 3 ? 12.0f : size == 2 ? 7.0f : 4.0f; }

float Asteroids::wrap(float v, float max) {
    while (v < 0) v += max;
    while (v >= max) v -= max;
    return v;
}

// The shortest way round the wrapping field.
bool Asteroids::touches(float ax, float ay, float bx, float by, float distance) {
    float dx = std::fabs(ax - bx), dy = std::fabs(ay - by);
    dx = std::min(dx, kWidth - dx);
    dy = std::min(dy, kHeight - dy);
    return dx * dx + dy * dy <= distance * distance;
}

Asteroids::Rock Asteroids::rock(float x, float y, uint8_t size) {
    Rock r{};
    r.x = x;
    r.y = y;
    r.size = size;
    float speed = (size == 3 ? 18 : size == 2 ? 28 : 40) * (1 + 0.6f * rng_.unit()) * (1 + 0.08f * (wave_ - 1));
    float heading = rng_.unit() * 2 * kPi;
    r.vx = std::sin(heading) * speed;
    r.vy = -std::cos(heading) * speed;
    for (auto& corner : r.look) corner = static_cast<uint8_t>(185 + rng_.below(71));
    return r;
}

void Asteroids::start() {
    score_ = 0;
    lives_ = kLives;
    wave_ = 0;
    over_ = false;
    bullets_.clear();
    placeShip(kWidth / 2, kHeight / 2, 0);
    newWave();
}

void Asteroids::placeShip(float x, float y, float angle) {
    x_ = x;
    y_ = y;
    vx_ = vy_ = 0;
    angle_ = angle;
    wait_ = 0;
    shield_ = kShielded;
}

// Large rocks along the edges, never near the ship.
void Asteroids::newWave() {
    wave_++;
    rocks_.clear();
    int count = std::min(kMaxWave, wave_ + 2);
    for (int i = 0; i < count; i++) {
        float x, y;
        do {
            x = rng_.unit() * kWidth;
            y = rng_.unit() * kHeight;
        } while (touches(x, y, x_, y_, 45));
        rocks_.push_back(rock(x, y, 3));
    }
}

uint8_t Asteroids::step(float seconds, const AsteroidsInput& in) {
    uint8_t events = 0;
    seconds = std::min(seconds, 0.25f);
    bool fire = in.fire;
    while (seconds > 0 && !over_) {
        float dt = std::min(seconds, kTick);
        seconds -= dt;
        events |= tick(dt, in, fire);
        fire = false;  // once a press
    }
    return events;
}

uint8_t Asteroids::tick(float dt, const AsteroidsInput& in, bool fire) {
    uint8_t events = 0;
    thrusting_ = false;
    if (wait_ > 0) {  // between two ships
        wait_ -= dt;
        if (wait_ <= 0) placeShip(kWidth / 2, kHeight / 2, 0);
    } else {
        angle_ += std::clamp(in.turn, -1.0f, 1.0f) * kTurnSpeed * dt;
        if (in.thrust) {
            thrusting_ = true;
            vx_ += std::sin(angle_) * kThrust * dt;
            vy_ -= std::cos(angle_) * kThrust * dt;
        }
        float slow = std::max(0.0f, 1 - kDrag * dt);
        vx_ *= slow;
        vy_ *= slow;
        float speed = std::sqrt(vx_ * vx_ + vy_ * vy_);
        if (speed > kTopSpeed) {
            vx_ *= kTopSpeed / speed;
            vy_ *= kTopSpeed / speed;
        }
        x_ = wrap(x_ + vx_ * dt, kWidth);
        y_ = wrap(y_ + vy_ * dt, kHeight);
        if (shield_ > 0) shield_ -= dt;
        if (fire && static_cast<int>(bullets_.size()) < kMaxBullets) {
            float sx = std::sin(angle_), sy = -std::cos(angle_);
            bullets_.push_back({x_ + sx * kShipRadius, y_ + sy * kShipRadius, sx * kBulletSpeed + vx_, sy * kBulletSpeed + vy_, kBulletLife});
            events |= Shot;
        }
    }

    for (auto& b : bullets_) {
        b.x = wrap(b.x + b.vx * dt, kWidth);
        b.y = wrap(b.y + b.vy * dt, kHeight);
        b.life -= dt;
    }
    bullets_.erase(std::remove_if(bullets_.begin(), bullets_.end(), [](const Bullet& b) { return b.life <= 0; }), bullets_.end());
    for (auto& r : rocks_) {
        r.x = wrap(r.x + r.vx * dt, kWidth);
        r.y = wrap(r.y + r.vy * dt, kHeight);
    }

    // A bullet breaks a rock in two smaller ones, or into nothing if it was small.
    std::vector<Rock> born;
    for (size_t i = 0; i < rocks_.size();) {
        Rock& r = rocks_[i];
        auto hit = std::find_if(bullets_.begin(), bullets_.end(), [&](const Bullet& b) { return touches(b.x, b.y, r.x, r.y, r.radius()); });
        if (hit == bullets_.end()) {
            i++;
            continue;
        }
        bullets_.erase(hit);
        score_ += kRockScore[r.size];
        events |= Hit;
        if (r.size > 1) {
            born.push_back(rock(r.x, r.y, static_cast<uint8_t>(r.size - 1)));
            born.push_back(rock(r.x, r.y, static_cast<uint8_t>(r.size - 1)));
        }
        rocks_.erase(rocks_.begin() + static_cast<long>(i));
    }
    rocks_.insert(rocks_.end(), born.begin(), born.end());

    if (wait_ <= 0 && shield_ <= 0)
        for (const Rock& r : rocks_)
            if (touches(x_, y_, r.x, r.y, r.radius() + kShipRadius - 1)) {
                events |= Died;
                lives_--;
                if (lives_ <= 0) {
                    over_ = true;
                    events |= Over;
                } else wait_ = kRespawnWait;
                break;
            }

    if (rocks_.empty() && !over_) {
        newWave();
        events |= Wave;
    }
    return events;
}

}  // namespace roro::games
