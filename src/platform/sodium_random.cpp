#include "platform/sodium_random.h"

#include <esp_random.h>
#include <sodium.h>

namespace roro {

namespace {

const char* name() { return "esp32"; }
uint32_t random32() { return esp_random(); }
void fill(void* out, size_t len) { esp_fill_random(out, len); }

// No stir, uniform or close of its own: libsodium does without (randombytes.c checks for NULL).
randombytes_implementation esp32Random = {name, random32, nullptr, nullptr, fill, nullptr};

}  // namespace

bool initSodium() {
    randombytes_set_implementation(&esp32Random);
    return sodium_init() >= 0;  // 1: started already, which is fine
}

}  // namespace roro
