// The firmware's start, which Arduino's app_main() and initArduino() did: NVS up, Bluetooth's memory
// given back unless Bluetooth is on (ADR 0012), then setup() and loop() on their own task.
#include <esp_bt.h>
#include <esp_log.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>

#include "platform/ble_link.h"
#include "platform/startup.h"

void setup();
void loop();

namespace {

// 8 KB, Arduino's default. Arduino's build here had 6 KB (M2: a 3 KB peak); 3.7 KB was seen on 2026-11-23,
// so 6 KB would leave 2.4 KB: to measure under the heaviest Apps (SSH, Gemini) before going back to it.
constexpr uint32_t kLoopStack = 8192;
constexpr BaseType_t kLoopCore = 1;    // ARDUINO_RUNNING_CORE
TaskHandle_t loopHandle = nullptr;
volatile bool watched = false;

void loopTask(void*) {
    setup();
    TickType_t lastYield = xTaskGetTickCount();
    for (;;) {
        // As Arduino's loop task: a tick for the others every 2 s, whatever loop() does.
        if (xTaskGetTickCount() - lastYield > pdMS_TO_TICKS(2000)) {
            lastYield = xTaskGetTickCount();
            vTaskDelay(5);
        }
        if (watched) esp_task_wdt_reset();
        loop();
    }
}

}  // namespace

extern "C" void app_main() {
    esp_log_level_set("*", static_cast<esp_log_level_t>(CONFIG_LOG_DEFAULT_LEVEL));
    // A partition full or from a newer format is erased, as Arduino's start-up did.
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    // Classic Bluetooth's memory always (the S3 has none to use), BLE's unless the setting is on: back to the
    // heap for good, as initArduino() did through btMemRelease().
    esp_bt_mem_release(ESP_BT_MODE_CLASSIC_BT);
    if (!roro::BleLink::wanted()) esp_bt_mem_release(ESP_BT_MODE_BLE);
    xTaskCreatePinnedToCore(loopTask, "loopTask", kLoopStack, nullptr, 1, &loopHandle, kLoopCore);
}

void roro::enableLoopWatchdog() {
    if (watched || !loopHandle) return;
    watched = esp_task_wdt_add(loopHandle) == ESP_OK;
}
