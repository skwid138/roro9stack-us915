#pragma once

#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_rom_sys.h>
#include <esp_system.h>

#include <cstdint>

namespace roro::sys {

// The internal heap, counted as Arduino's ESP.getFreeHeap(), getMinFreeHeap() and getMaxAllocHeap()
// counted it, so that figures stay comparable with earlier measurements.
inline uint32_t freeHeap() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL); }
inline uint32_t minFreeHeap() { return heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL); }
inline uint32_t largestBlock() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL); }

[[noreturn]] inline void restart() { esp_restart(); }

float chipCelsius();          // the chip's own temperature sensor
bool setCpuMhz(uint32_t mhz);  // 240, 160 or 80

inline uint32_t cpuMhz() { return esp_rom_get_cpu_ticks_per_us(); }  // the clock now, as getCpuFreqMHz()
inline uint8_t chipRevision() {  // as ESP.getChipRevision(): the raw field, major * 100 + minor
    esp_chip_info_t info;
    esp_chip_info(&info);
    return static_cast<uint8_t>(info.revision);
}
inline const char* chipModel() {  // as ESP.getChipModel(), for this firmware's one target
    return CONFIG_IDF_TARGET_ESP32S3 ? "ESP32-S3" : CONFIG_IDF_TARGET;
}
inline uint64_t efuseMac() {  // the factory MAC, as ESP.getEfuseMac() gave it (byte 0 lowest)
    uint64_t mac = 0;
    esp_efuse_mac_get_default(reinterpret_cast<uint8_t*>(&mac));
    return mac;
}

}  // namespace roro::sys
