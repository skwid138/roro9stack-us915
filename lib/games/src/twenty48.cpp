#include "twenty48.h"

namespace roro::games {

void Twenty48::start() {
    cells_.fill(0);
    score_ = 0;
    over_ = reached_ = false;
    spawn();
    spawn();
}

void Twenty48::set(const uint8_t powers[kSize * kSize]) {
    for (size_t i = 0; i < cells_.size(); i++) cells_[i] = powers[i];
    over_ = !canMove();
}

void Twenty48::spawn() {
    int empty = 0;
    for (uint8_t c : cells_) empty += c == 0;
    if (!empty) return;
    int pick = rng_.below(empty);
    uint8_t tile = rng_.below(10) == 0 ? 2 : 1;
    for (auto& c : cells_) {
        if (c) continue;
        if (pick-- == 0) {
            c = tile;
            return;
        }
    }
}

bool Twenty48::canMove() const {
    for (int row = 0; row < kSize; row++)
        for (int col = 0; col < kSize; col++) {
            uint8_t p = power(col, row);
            if (!p) return true;
            if (col + 1 < kSize && power(col + 1, row) == p) return true;
            if (row + 1 < kSize && power(col, row + 1) == p) return true;
        }
    return false;
}

uint8_t Twenty48::slide(Dir dir) {
    if (over_) return 0;
    uint8_t events = 0;
    // Each of the four lines, read from the side the tiles slide to.
    for (int line = 0; line < kSize; line++) {
        size_t index[kSize];
        for (int i = 0; i < kSize; i++) {
            int col = dir == Dir::Left ? i : dir == Dir::Right ? kSize - 1 - i : line;
            int row = dir == Dir::Up ? i : dir == Dir::Down ? kSize - 1 - i : line;
            index[i] = static_cast<size_t>(row * kSize + col);
        }
        uint8_t out[kSize] = {};
        int n = 0;
        bool merged = false;  // the last tile put down came from a merge: it takes no other
        for (int i = 0; i < kSize; i++) {
            uint8_t p = cells_[index[i]];
            if (!p) continue;
            if (n > 0 && out[n - 1] == p && !merged) {
                out[n - 1] = static_cast<uint8_t>(p + 1);
                score_ += 1u << (p + 1);
                merged = true;
                events |= Merged;
                if (p + 1 == 11 && !reached_) {
                    reached_ = true;
                    events |= Reached;
                }
            } else {
                out[n++] = p;
                merged = false;
            }
        }
        for (int i = 0; i < kSize; i++) {
            if (cells_[index[i]] != out[i]) events |= Moved;
            cells_[index[i]] = out[i];
        }
    }
    if (!events) return 0;
    spawn();
    if (!canMove()) {
        over_ = true;
        events |= Over;
    }
    return events;
}

}  // namespace roro::games
