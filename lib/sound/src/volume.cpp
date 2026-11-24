#include "volume.h"

namespace roro::sound {

namespace {
constexpr uint8_t kSpeaker[kLoudest + 1] = {0, 15, 20, 27, 36, 48, 64, 85, 114, 153, 204};
}

uint8_t speakerVolume(int level) {
    if (level <= 0) return 0;
    return kSpeaker[level > kLoudest ? kLoudest : level];
}

int stepped(int level, int direction) {
    int next = level + (direction < 0 ? -1 : 1);
    return next < 0 ? 0 : next > kLoudest ? kLoudest : next;
}

}  // namespace roro::sound
