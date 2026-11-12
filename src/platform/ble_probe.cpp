// Dev-only (probe-ble-heap branch): what starting BLE costs in internal heap. Built only with -DRORO_BLE_PROBE.
#ifdef RORO_BLE_PROBE
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp32s3/rom/rom_layout.h>
#include <multi_heap.h>
#include <esp_rom_sys.h>
#include "platform/console.h"
#include "platform/nvs_store.h"

using roro::console;
using roro::KeyValueStore;
extern "C" const char* btdm_controller_get_compile_version(void);

// initArduino() asks this before setup(): false releases the controller's memory to the heap
// (btMemRelease), and BLE can't start until the next boot. The Bluetooth setting would decide it;
// here the NVS key "bleKeep" (`ble keep on|off`, then a restart).
#include <nvs.h>
extern "C" bool bleInUse(void) {
    nvs_handle_t h;
    int32_t keep = 0;
    if (nvs_open("roro", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "bleKeep", &keep);
        nvs_close(h);
    }
    return keep == 1;
}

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

// `ble boot`: start BLE once, at the next boot, right after the display and before any service (Wi-Fi,
// the LoRa radio): does the controller start on this board at all? The flag is cleared before trying,
// so a crash boots normally next time.
static const char* kBootFlag = "bleProbeBoot";
static volatile size_t failedSize[8];
static volatile uint32_t failedCaps[8];
static volatile int failedN;
static void onAllocFailed(size_t size, uint32_t caps, const char*) {
    int i = failedN;
    if (i < 8) {
        failedSize[i] = size;
        failedCaps[i] = caps;
    }
    failedN = i + 1;
}

// The controller explains itself with the ROM's printf, which goes to USB: caught here meanwhile.
static char romOut[1024];
static volatile size_t romLen;
static void romPutc(char c) {
    if (romLen < sizeof(romOut) - 1) romOut[romLen++] = c;
}

static void startAdvertising() {
    uint32_t t0 = millis();
    romLen = 0;
    esp_rom_install_channel_putc(2, romPutc);
    failedN = 0;
    heap_caps_register_failed_alloc_callback(onAllocFailed);
    console.printf("ble probe: controller %s\n", btdm_controller_get_compile_version());
    esp_log_level_set("*", ESP_LOG_DEBUG);
    esp_log_level_set("wifi", ESP_LOG_WARN);
    BLEDevice::init("roro-probe");
    bool ok = BLEDevice::getInitialized();
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_rom_install_channel_putc(2, nullptr);
    romOut[romLen] = 0;
    console.printf("ble probe: ROM said (%u bytes):\n%s\n", (unsigned)romLen, romOut);
    heapLine("after init");
    for (int i = 0; i < failedN && i < 8; i++)
        console.printf("ble probe: allocation failed: %u bytes, caps %08x\n", (unsigned)failedSize[i], (unsigned)failedCaps[i]);
    console.printf("ble probe: %d failed allocations\n", (int)failedN);
    if (!ok) return (void)console.println("ble probe: init failed, stopping there");
    BLEServer* server = BLEDevice::createServer();
    BLEService* service = server->createService(kService);
    service->createCharacteristic(kRx, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
    service->createCharacteristic(kTx, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
    service->start();
    BLEAdvertising* adv = server->getAdvertising();
    adv->addServiceUUID(kService);
    adv->start();
    started = true;
    console.printf("ble probe: advertising as roro-probe (%lu ms)\n", (unsigned long)(millis() - t0));
}

void bleProbeAtBoot(KeyValueStore& nvs) {
    int32_t want = 0;
    if (!nvs.getInt(kBootFlag, want) || want != 1) return;
    nvs.putInt(kBootFlag, 0);
    heapLine("boot, before");
    startAdvertising();
    heapLine("boot, after advertising");
}

bool bleProbeCommand(const String& line, KeyValueStore& nvs) {
    if (line == "ble boot") {
        nvs.putInt(kBootFlag, 1);
        console.println("ble probe: BLE starts at the next boot; restarting");
        delay(200);
        ESP.restart();
        return true;
    }
    if (line == "ble heap") return heapLine("now"), true;
    if (line == "ble layout") {
        const ets_rom_layout_t* l = ets_rom_layout_p;
        console.printf("rom btdm data %08x-%08x bss %08x-%08x\n", (unsigned)(intptr_t)l->data_start_btdm,
                       (unsigned)(intptr_t)l->data_end_btdm, (unsigned)(intptr_t)l->bss_start_btdm, (unsigned)(intptr_t)l->bss_end_btdm);
        console.printf("rom btdm iface data %08x-%08x bss %08x-%08x\n", (unsigned)(intptr_t)l->data_start_interface_btdm,
                       (unsigned)(intptr_t)l->data_end_interface_btdm, (unsigned)(intptr_t)l->bss_start_interface_btdm,
                       (unsigned)(intptr_t)l->bss_end_interface_btdm);
        console.printf("rom dram0 rtos reserved start %08x, stack %08x\n", (unsigned)(intptr_t)l->dram0_rtos_reserved_start,
                       (unsigned)(intptr_t)l->stack_sentry);
        // The walker runs with the heap locked: note the heaps, print after.
        static intptr_t starts[16], ends[16];
        static int n;
        n = 0;
        heap_caps_walk_all(
            [](walker_heap_into_t heap, walker_block_info_t, void*) {
                if ((n == 0 || starts[n - 1] != heap.start) && n < 16) {
                    starts[n] = heap.start;
                    ends[n++] = heap.end;
                }
                return true;
            },
            nullptr);
        for (int i = 0; i < n; i++) console.printf("heap %08x-%08x\n", (unsigned)starts[i], (unsigned)ends[i]);
        return true;
    }
    if (line == "ble keep on" || line == "ble keep off") {
        nvs.putInt("bleKeep", line.endsWith("on") ? 1 : 0);
        return console.println("ble probe: takes effect at the next restart"), true;
    }
    if (line == "ble probe") {
        if (!bleInUse()) return console.println("ble probe: the controller's memory was released at boot: ble keep on, restart"), true;
        if (started) return console.println("ble probe: already started"), true;
        heapLine("before");
        startAdvertising();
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
