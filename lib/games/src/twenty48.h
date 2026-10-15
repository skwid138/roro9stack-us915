#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "game_rng.h"

namespace roro::games {

// 2048: a board of 4 x 4. A move slides every tile as far as it goes; two alike that meet become
// one of twice the value, once a move. Then a new tile comes, a 2 nine times in ten, else a 4.
// The game is over when nothing can move. Reaching 2048 is said once, and the game goes on.
class Twenty48 {
   public:
    static constexpr int kSize = 4;
    enum class Dir : uint8_t { Up, Right, Down, Left };
    enum Event : uint8_t { Moved = 1, Merged = 2, Reached = 4, Over = 8 };

    explicit Twenty48(uint32_t seed) : rng_(seed) { start(); }
    void start();
    uint8_t slide(Dir dir);  // 0 when nothing can move that way

    // A tile's value (2, 4, 8...), or 0 for an empty place.
    uint32_t value(int col, int row) const { return power(col, row) ? 1u << power(col, row) : 0; }
    uint8_t power(int col, int row) const { return cells_[static_cast<size_t>(row * kSize + col)]; }  // 1 for a 2, 11 for 2048
    uint32_t score() const { return score_; }  // the sum of every tile made by a merge
    bool over() const { return over_; }
    bool reached() const { return reached_; }
    // For the tests: the board set, a row after another, in powers of two.
    void set(const uint8_t powers[kSize * kSize]);

   private:
    bool canMove() const;
    void spawn();

    Rng rng_;
    std::array<uint8_t, kSize * kSize> cells_{};
    uint32_t score_ = 0;
    bool over_ = false, reached_ = false;
};

}  // namespace roro::games
