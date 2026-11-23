#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "companion.h"

namespace roro::companion {

// The app's channel slots, each bound to one of the device's channels by its name (unique on the device). The
// protocol names a channel by its slot, and upstream's slots stay where they are: an emptied one stays empty.
// The device keeps a list with no gaps, so slot i used to be the list's i-th, and leaving a channel shifted
// the ones after it: a post the app made to the slot it showed as one channel went out on the next (re-check
// of 2026-11-19, item 10). Here a channel keeps its slot while it stays.
class SlotMap {
   public:
    // The device's channels, by name, in its order. A slot keeps its channel while the list has it; one whose
    // channel left is empty; a channel not in a slot takes the first empty one. The first time, slot i is the
    // list's i-th (Public in slot 0, as upstream has it).
    void rebind(const std::vector<std::string>& names);
    const std::vector<std::string>& names() const { return names_; }
    // The app put `name` in `slot` (SET_CHANNEL): it stays there at the next rebind.
    void bind(size_t slot, const std::string& name);

    int indexOf(size_t slot) const;   // the slot's channel's place in the device's list, -1 for an empty slot
    int slotOf(size_t index) const;   // the slot of the list's index-th channel, -1 if none

   private:
    std::string slots_[kMaxChannels];  // "" for an empty slot
    std::vector<std::string> names_;
};

}  // namespace roro::companion
