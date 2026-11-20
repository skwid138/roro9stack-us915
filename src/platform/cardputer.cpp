#include "platform/cardputer.h"

namespace roro::cardputer {

namespace {
Keyboard_Class keys;
}

Keyboard_Class& keyboard() { return keys; }

void begin(m5::M5Unified::config_t config) {
    M5.begin(config);
    // The speaker's task gets a stack of 1280 + 4 x dma_buf_len bytes. Built without Arduino, M5Unified's I2S
    // path takes about 200 bytes more of it, and the default (256, 2304 bytes) left 44 after a tone: 320
    // gives it 2560. Six buffers instead of eight keep about as much sound queued (1920 frames, not 2048).
    auto speaker = M5.Speaker.config();
    speaker.dma_buf_len = 320;
    speaker.dma_buf_count = 6;
    M5.Speaker.end();
    M5.Speaker.config(speaker);
    keys.begin();
}

void update() {
    M5.update();
    keys.updateKeyList();
    keys.updateKeysState();
}

}  // namespace roro::cardputer
