#include "play_queue.h"

#include <utility>

namespace roro::sound {

namespace {
uint32_t xorshift(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
}  // namespace

void PlayQueue::set(std::vector<std::string> files, int start, bool shuffle, bool repeat, uint32_t seed) {
    files_ = std::move(files);
    repeat_ = repeat;
    order_.clear();
    at_ = 0;
    if (files_.empty()) return;
    if (start < 0 || start >= int(files_.size())) start = 0;
    for (int i = 0; i < int(files_.size()); i++) order_.push_back(i);
    at_ = start;
    shuffle_ = false;
    if (shuffle) setShuffle(true, seed);
}

const std::string& PlayQueue::current() const {
    static const std::string none;
    return order_.empty() ? none : files_[order_[at_]];
}

int PlayQueue::currentIndex() const { return order_.empty() ? -1 : order_[at_]; }

bool PlayQueue::next() {
    if (order_.empty()) return false;
    if (at_ + 1 < int(order_.size())) {
        at_++;
        return true;
    }
    if (!repeat_) return false;
    at_ = 0;
    return true;
}

bool PlayQueue::previous() {
    if (order_.empty()) return false;
    if (at_ > 0) {
        at_--;
        return true;
    }
    if (!repeat_) return false;
    at_ = int(order_.size()) - 1;
    return true;
}

void PlayQueue::setShuffle(bool on, uint32_t seed) {
    shuffle_ = on;
    if (order_.empty()) return;
    int playing = order_[at_];
    order_.clear();
    if (!on) {
        for (int i = 0; i < int(files_.size()); i++) order_.push_back(i);
        at_ = playing;
        return;
    }
    order_.push_back(playing);
    for (int i = 0; i < int(files_.size()); i++)
        if (i != playing) order_.push_back(i);
    uint32_t s = seed ? seed : 0x9E3779B9u;
    for (int i = int(order_.size()) - 1; i > 1; i--) {  // Fisher-Yates, the one playing kept first
        int j = 1 + int(xorshift(s) % uint32_t(i));
        std::swap(order_[i], order_[j]);
    }
    at_ = 0;
}

bool PlayQueue::dropCurrent() {
    if (order_.empty()) return false;
    order_.erase(order_.begin() + at_);
    if (order_.empty()) return false;
    if (at_ >= int(order_.size())) {
        if (!repeat_) {
            at_ = int(order_.size()) - 1;
            return false;
        }
        at_ = 0;
    }
    return true;
}

}  // namespace roro::sound
