// Dev-only (probe-ble-heap branch): what starting BLE costs in internal heap. Built only with -DRORO_BLE_PROBE.
#ifdef RORO_BLE_PROBE
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <esp_heap_caps.h>
#include "platform/console.h"

using roro::console;

// Arduino's BLE library doesn't override this: without it, initArduino() releases the controller's
// memory at boot (btMemRelease(BT_MODE_BLE)) and BLEDevice::init() then crashes in the controller's
// ROM init (interrupt watchdog, task btController). Keeping it costs heap from boot on.
extern "C" bool bleInUse(void) { return true; }

namespace {
const char* kService = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
const char* kRx = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
const char* kTx = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";
bool started = false;

void heapLine(const char* when) {
    console.printf("ble probe %s: internal free %u, largest %u, min ever %u | all free %u\n", when,
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                   (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                   (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)ESP.getFreeHeap());
}
}  // namespace

bool bleProbeCommand(const String& line) {
    if (line == "ble heap") return heapLine("now"), true;
    if (line == "ble probe") {
        if (started) return console.println("ble probe: already started"), true;
        heapLine("before");
        uint32_t t0 = millis();
        BLEDevice::init("roro-probe");
        heapLine("after init");
        BLEServer* server = BLEDevice::createServer();
        BLEService* service = server->createService(kService);
        BLECharacteristic* rx = service->createCharacteristic(kRx, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
        BLECharacteristic* tx = service->createCharacteristic(kTx, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
        (void)rx;
        (void)tx;
        service->start();
        BLEAdvertising* adv = server->getAdvertising();
        adv->addServiceUUID(kService);
        adv->start();
        started = true;
        console.printf("ble probe: advertising as roro-probe (%lu ms)\n", (unsigned long)(millis() - t0));
        heapLine("after advertising");
        return true;
    }
    if (line == "ble stop") {
        if (!started) return console.println("ble probe: not started"), true;
        heapLine("before stop");
        BLEDevice::deinit(true);
        started = false;
        heapLine("after deinit(true)");
        return true;
    }
    return false;
}
#endif
