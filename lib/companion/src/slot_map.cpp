#include "slot_map.h"

#include <algorithm>

namespace roro::companion {

void SlotMap::rebind(const std::vector<std::string>& names) {
    names_ = names;
    for (std::string& s : slots_)
        if (!s.empty() && std::find(names.begin(), names.end(), s) == names.end()) s.clear();
    for (const std::string& name : names) {
        if (std::find(std::begin(slots_), std::end(slots_), name) != std::end(slots_)) continue;
        for (std::string& s : slots_)
            if (s.empty()) {
                s = name;
                break;
            }
    }
}

void SlotMap::bind(size_t slot, const std::string& name) {
    if (slot >= kMaxChannels) return;
    for (std::string& s : slots_)
        if (s == name) s.clear();
    slots_[slot] = name;
}

int SlotMap::indexOf(size_t slot) const {
    if (slot >= kMaxChannels || slots_[slot].empty()) return -1;
    auto it = std::find(names_.begin(), names_.end(), slots_[slot]);
    return it == names_.end() ? -1 : static_cast<int>(it - names_.begin());
}

int SlotMap::slotOf(size_t index) const {
    if (index >= names_.size()) return -1;
    for (size_t i = 0; i < kMaxChannels; ++i)
        if (slots_[i] == names_[index]) return static_cast<int>(i);
    return -1;
}

}  // namespace roro::companion
