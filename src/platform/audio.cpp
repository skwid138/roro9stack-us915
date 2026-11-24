#include "platform/audio.h"

#include <M5Unified.h>

#include "volume.h"

namespace roro::audio {

void setVolume(int level) { M5.Speaker.setVolume(sound::speakerVolume(level)); }

void click() {
    if (M5.Speaker.getVolume() == 0) return;
    M5.Speaker.tone(1200, 25, kClickChannel, true);
}

}  // namespace roro::audio
