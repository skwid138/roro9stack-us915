#pragma once

#include <cstddef>
#include <cstdint>

namespace roro::games {

// A tune as the speaker can play one: a note at a time, each so many eighths long. hz 0 is a rest.
struct Note {
    uint16_t hz;
    uint8_t eighths;
};

// Plays a tune round and round as time passes (issue #101). It makes no sound itself: step()
// says when the next note begins, and the caller sounds it.
class TunePlayer {
   public:
    // `at(i)` is the tune's i-th note, of `count`.
    TunePlayer(Note (*at)(size_t), size_t count, uint32_t eighthMs) : note_(at), count_(count), eighthMs_(eighthMs) {}

    void restart() {
        at_ = 0;
        leftMs_ = 0;
        begun_ = false;
    }
    // `ms` later: true if a note begins now, with the note and how long it lasts. After a long
    // gap the notes that would have gone by are skipped, not played in a burst.
    bool step(uint32_t ms, Note& note, uint32_t& lengthMs) {
        if (!count_) return false;
        if (!begun_) {
            begun_ = true;
            ms = 0;  // the time before the first note is nobody's
        } else if (ms < leftMs_) {
            leftMs_ -= ms;
            return false;
        } else {
            ms -= leftMs_;
            at_ = (at_ + 1) % count_;
            while (ms >= note_(at_).eighths * eighthMs_) {  // whole notes missed
                ms -= note_(at_).eighths * eighthMs_;
                at_ = (at_ + 1) % count_;
            }
        }
        note = note_(at_);
        lengthMs = note.eighths * eighthMs_;
        leftMs_ = lengthMs - ms;
        return true;
    }
    size_t position() const { return at_; }
    // A new pace, from the next note on.
    void setEighthMs(uint32_t ms) { eighthMs_ = ms; }
    uint32_t eighthMs() const { return eighthMs_; }

   private:
    Note (*note_)(size_t);
    size_t count_;
    uint32_t eighthMs_;
    size_t at_ = 0;
    uint32_t leftMs_ = 0;
    bool begun_ = false;
};

// Korobeiniki, the Russian folk song (1861) that Tetris is played to: the tune twice, then its
// slow second part.
namespace korobeiniki {
constexpr uint16_t E4 = 330, Gs4 = 415, A4 = 440, B4 = 494, C5 = 523, D5 = 587, E5 = 659, F5 = 698, G5 = 784, Gs5 = 831, A5 = 880;
// clang-format off
constexpr Note kFirst[] = {
    {E5, 2}, {B4, 1}, {C5, 1}, {D5, 2}, {C5, 1}, {B4, 1},
    {A4, 2}, {A4, 1}, {C5, 1}, {E5, 2}, {D5, 1}, {C5, 1},
    {B4, 3}, {C5, 1}, {D5, 2}, {E5, 2},
    {C5, 2}, {A4, 2}, {A4, 2}, {0, 2},
    {0, 1}, {D5, 2}, {F5, 1}, {A5, 2}, {G5, 1}, {F5, 1},
    {E5, 3}, {C5, 1}, {E5, 2}, {D5, 1}, {C5, 1},
    {B4, 2}, {B4, 1}, {C5, 1}, {D5, 2}, {E5, 2},
    {C5, 2}, {A4, 2}, {A4, 2}, {0, 2},
};
constexpr Note kSecond[] = {
    {E5, 4}, {C5, 4}, {D5, 4}, {B4, 4}, {C5, 4}, {A4, 4}, {Gs4, 4}, {B4, 2}, {0, 2},
    {E5, 4}, {C5, 4}, {D5, 4}, {B4, 4}, {C5, 2}, {E5, 2}, {A5, 4}, {Gs5, 4}, {0, 4},
};
// clang-format on
constexpr size_t kFirstCount = sizeof(kFirst) / sizeof(kFirst[0]), kSecondCount = sizeof(kSecond) / sizeof(kSecond[0]);
constexpr size_t kCount = 2 * kFirstCount + kSecondCount;
constexpr uint32_t kEighthMs = 200;         // 150 quarter notes a minute, at the first level
constexpr uint32_t kFastestEighthMs = 110;  // 272: as fast as it is still a tune
constexpr uint32_t kFasterMs = 8;           // off each eighth, a level
// The tune hurries as the game does: its pace at a level of Tetris, the first being 0.
constexpr uint32_t eighthMsAt(int level) {
    return level <= 0 ? kEighthMs
           : static_cast<uint32_t>(level) * kFasterMs >= kEighthMs - kFastestEighthMs ? kFastestEighthMs
           : kEighthMs - static_cast<uint32_t>(level) * kFasterMs;
}

// The whole of it, in the order it is played.
constexpr Note at(size_t i) {
    return i < kFirstCount ? kFirst[i] : i < 2 * kFirstCount ? kFirst[i - kFirstCount] : kSecond[i - 2 * kFirstCount];
}
}  // namespace korobeiniki

}  // namespace roro::games
