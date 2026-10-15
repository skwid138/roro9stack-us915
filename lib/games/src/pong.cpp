#include "pong.h"

#include <algorithm>
#include <cmath>

namespace roro::games {

namespace {
constexpr float kTick = 0.004f;  // the ball moves a pixel at most between two looks
constexpr float kSteepest = 0.87f;  // 50 degrees, in radians: off the very end of a paddle
float clampPaddle(float y) { return std::clamp(y, Pong::kPaddleH / 2, Pong::kHeight - Pong::kPaddleH / 2); }
}  // namespace

float tiltTarget(float pitch, float level) {
    constexpr float kFullTilt = 0.26f;  // 15 degrees either way covers the whole field
    float travel = Pong::kHeight / 2 - Pong::kPaddleH / 2;
    return Pong::kHeight / 2 + std::clamp((pitch - level) / kFullTilt, -1.0f, 1.0f) * travel;
}

float moveToward(float paddleY, float targetY) {
    constexpr float kSlowWithin = 10;  // pixels: closer than that, it eases in
    return std::clamp((targetY - paddleY) / kSlowWithin, -1.0f, 1.0f);
}

void Pong::start() {
    playerScore_ = deviceScore_ = rally_ = longest_ = 0;
    player_ = device_ = kHeight / 2;
    serve(rng_.below(2) == 0);
}

void Pong::serve(bool toPlayer) {
    x_ = kWidth / 2;
    y_ = kHeight / 2;
    speed_ = kServeSpeed;
    float angle = (rng_.unit() - 0.5f) * 1.0f;  // within 29 degrees of level
    vx_ = std::cos(angle) * speed_ * (toPlayer ? -1 : 1);
    vy_ = std::sin(angle) * speed_;
    rally_ = 0;
    wait_ = kServePause;
    phase_ = Phase::Serve;
}

bool Pong::meets(float paddleY) const { return std::fabs(y_ - paddleY) <= kPaddleH / 2 + kBall / 2; }

// Where on the paddle it hit decides the angle it leaves at, and each return is a little faster.
void Pong::bounceOff(float paddleY, bool toRight) {
    float where = std::clamp((y_ - paddleY) / (kPaddleH / 2), -1.0f, 1.0f);
    speed_ = std::min(kMaxSpeed, speed_ * kFaster);
    vx_ = std::cos(where * kSteepest) * speed_ * (toRight ? 1 : -1);
    vy_ = std::sin(where * kSteepest) * speed_;
}

uint8_t Pong::step(float seconds, float move) {
    uint8_t events = 0;
    seconds = std::min(seconds, 0.25f);  // a held-up loop is not a quarter of the field
    while (seconds > 0 && phase_ != Phase::Over) {
        float dt = std::min(seconds, kTick);
        seconds -= dt;
        events |= tick(dt, move);
    }
    return events;
}

uint8_t Pong::tick(float dt, float move) {
    player_ = clampPaddle(player_ + std::clamp(move, -1.0f, 1.0f) * kPlayerSpeed * dt);
    // The device watches the ball once it comes its way, and waits in the middle otherwise.
    float target = vx_ > 0 && phase_ == Phase::Play ? y_ : kHeight / 2;
    float reach = kDeviceSpeed * dt;
    device_ = clampPaddle(device_ + std::clamp(target - device_, -reach, reach));

    if (phase_ == Phase::Serve) {
        wait_ -= dt;
        if (wait_ <= 0) phase_ = Phase::Play;
        return 0;
    }

    uint8_t events = 0;
    float before = x_;
    x_ += vx_ * dt;
    y_ += vy_ * dt;
    if (y_ < kBall / 2) {
        y_ = kBall - y_;
        vy_ = -vy_;
        events |= Wall;
    } else if (y_ > kHeight - kBall / 2) {
        y_ = 2 * (kHeight - kBall / 2) - y_;
        vy_ = -vy_;
        events |= Wall;
    }

    const float playerFace = kMargin + kPaddleW + kBall / 2, deviceFace = kWidth - kMargin - kPaddleW - kBall / 2;
    if (vx_ < 0 && before >= playerFace && x_ < playerFace && meets(player_)) {
        x_ = playerFace;
        bounceOff(player_, true);
        rally_++;
        longest_ = std::max(longest_, rally_);
        events |= Hit;
    } else if (vx_ > 0 && before <= deviceFace && x_ > deviceFace && meets(device_)) {
        x_ = deviceFace;
        bounceOff(device_, false);
        events |= Hit;
    } else if (x_ < 0 || x_ > kWidth) {
        bool playerScored = x_ > kWidth;
        (playerScored ? playerScore_ : deviceScore_)++;
        events |= Point;
        if (playerScore_ >= kWinScore || deviceScore_ >= kWinScore) {
            phase_ = Phase::Over;
            events |= Over;
        } else serve(playerScored);  // to whoever lost the point
    }
    return events;
}

}  // namespace roro::games
