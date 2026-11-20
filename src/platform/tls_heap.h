#pragma once

#include <esp_heap_caps.h>
#include <esp_system.h>

#include <string>

#include "tls_room.h"

namespace roro {

// lib/net's tlsShortfall() for this heap, now: "" when a TLS connection can start. mbedTLS allocates from
// internal 8-bit memory (CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC), so its largest block is the one that counts.
inline std::string tlsShortfallNow(size_t needFree) {
    return net::tlsShortfall(esp_get_free_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), needFree);
}

}  // namespace roro
