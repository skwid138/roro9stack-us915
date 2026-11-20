#include "platform/cardputer.h"

namespace roro::cardputer {

namespace {
Keyboard_Class keys;
}

Keyboard_Class& keyboard() { return keys; }

void begin(m5::M5Unified::config_t config) {
    M5.begin(config);
    keys.begin();
}

void update() {
    M5.update();
    keys.updateKeyList();
    keys.updateKeysState();
}

}  // namespace roro::cardputer
