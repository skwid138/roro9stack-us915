#include "mines.h"

#include <vector>

namespace roro::games {

void Mines::start() {
    cells_.fill(0);
    phase_ = Phase::Fresh;
    laid_ = false;
    flags_ = opened_ = 0;
    elapsedMs_ = 0;
}

void Mines::count() {
    for (int row = 0; row < kRows; row++)
        for (int col = 0; col < kCols; col++) {
            int n = 0;
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++)
                    if ((dr || dc) && inside(col + dc, row + dr) && mine(col + dc, row + dr)) n++;
            cells_[at(col, row)] = static_cast<uint8_t>((cells_[at(col, row)] & ~kCount) | n);
        }
}

void Mines::lay(const uint16_t* where, int n) {
    for (auto& c : cells_) c &= static_cast<uint8_t>(~kMine);
    for (int i = 0; i < n; i++) cells_[where[i]] |= kMine;
    laid_ = true;
    count();
}

// kMines of them, anywhere but under the first dig and the eight cells around it.
void Mines::layAwayFrom(int col, int row) {
    int placed = 0;
    while (placed < kMines) {
        int c = rng_.below(kCols), r = rng_.below(kRows);
        if ((c >= col - 1 && c <= col + 1 && r >= row - 1 && r <= row + 1) || mine(c, r)) continue;
        cells_[at(c, r)] |= kMine;
        placed++;
    }
    laid_ = true;
    count();
}

// Opens a cell, and from a cell with no mine around it, everything up to the numbers.
uint8_t Mines::reveal(int col, int row) {
    if (open(col, row) || flagged(col, row)) return 0;
    if (mine(col, row)) {
        cells_[at(col, row)] |= kOpen;
        phase_ = Phase::Lost;
        return Boom;
    }
    std::vector<uint16_t> todo{static_cast<uint16_t>(at(col, row))};
    while (!todo.empty()) {
        int i = todo.back();
        todo.pop_back();
        if (cells_[static_cast<size_t>(i)] & (kOpen | kFlag)) continue;
        cells_[static_cast<size_t>(i)] |= kOpen;
        opened_++;
        if (cells_[static_cast<size_t>(i)] & kCount) continue;
        int c = i % kCols, r = i / kCols;
        for (int dr = -1; dr <= 1; dr++)
            for (int dc = -1; dc <= 1; dc++)
                if ((dr || dc) && inside(c + dc, r + dr) && !open(c + dc, r + dr)) todo.push_back(static_cast<uint16_t>(at(c + dc, r + dr)));
    }
    return Opened;
}

uint8_t Mines::settle(uint8_t events) {
    if (phase_ != Phase::Lost && opened_ == kCols * kRows - kMines) {
        phase_ = Phase::Won;
        events |= Won;
    }
    return events;
}

uint8_t Mines::dig(int col, int row) {
    if (!inside(col, row) || phase_ == Phase::Lost || phase_ == Phase::Won) return 0;
    if (!laid_) layAwayFrom(col, row);
    if (phase_ == Phase::Fresh) phase_ = Phase::Running;
    if (!open(col, row)) return settle(reveal(col, row));
    // An open number with all its flags placed: what is left around it is opened, mines included
    // if a flag is wrong.
    int flags = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++)
            if ((dr || dc) && inside(col + dc, row + dr) && flagged(col + dc, row + dr)) flags++;
    if (!around(col, row) || flags != around(col, row)) return 0;
    uint8_t events = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++)
            if ((dr || dc) && inside(col + dc, row + dr)) events |= reveal(col + dc, row + dr);
    return settle(events);
}

uint8_t Mines::flag(int col, int row) {
    if (!inside(col, row) || phase_ == Phase::Lost || phase_ == Phase::Won || open(col, row)) return 0;
    cells_[at(col, row)] ^= kFlag;
    flags_ += flagged(col, row) ? 1 : -1;
    return Flagged;
}

void Mines::tick(uint32_t ms) {
    if (phase_ == Phase::Running) elapsedMs_ += ms;
}

}  // namespace roro::games
