#pragma once

#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdint>

namespace roro {

// Time since boot, and waiting: ESP-IDF's, under our own names (what Arduino's millis(), micros(),
// delay() and delayMicroseconds() were). The tick is 1 ms (CONFIG_FREERTOS_HZ=1000), so delayMs()
// sleeps whole milliseconds and lets other tasks run; delayUs() spins.
inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
inline uint32_t nowUs() { return static_cast<uint32_t>(esp_timer_get_time()); }
inline void delayMs(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
inline void delayUs(uint32_t us) { esp_rom_delay_us(us); }

}  // namespace roro
