#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace roro::sound {

// What the Player plays next: a folder's Sound Files from the one chosen on, in name order, or shuffled;
// at the end it stops, or with repeat starts again. Names only: the folder is the caller's.
class PlayQueue {
   public:
    // `files` in name order; `start` the one chosen. Shuffled, the chosen one plays first and the rest follow in
    // an order from `seed`.
    void set(std::vector<std::string> files, int start, bool shuffle, bool repeat, uint32_t seed);
    void clear() { files_.clear(), order_.clear(), at_ = 0; }

    bool empty() const { return order_.empty(); }
    int count() const { return int(order_.size()); }
    int place() const { return at_ + 1; }  // where the one playing is in what plays: "3/12"
    const std::string& current() const;
    int currentIndex() const;  // in `files`, as given

    // On to the next: false at the end without repeat (it stays on the last).
    bool next();
    // Back to the one before: false at the first without repeat (then the one playing starts again).
    bool previous();

    bool shuffled() const { return shuffle_; }
    bool repeating() const { return repeat_; }
    // The one playing goes on; shuffled, the others follow it in a new order, otherwise in name order from it.
    void setShuffle(bool on, uint32_t seed);
    void setRepeat(bool on) { repeat_ = on; }

    // Takes out the one playing (it doesn't play): the next one is current. False when none is left.
    bool dropCurrent();

   private:
    std::vector<std::string> files_;
    std::vector<int> order_;  // indexes into files_, in the order they play
    int at_ = 0;              // in order_
    bool shuffle_ = false, repeat_ = false;
};

// The previous key starts the one playing again once it has played this long, as music players do.
constexpr uint32_t kRestartAfterMs = 3000;

}  // namespace roro::sound
