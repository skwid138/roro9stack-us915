// Dev-only (M6 step 1): what BLE costs in internal heap, started and stopped. Built only with -DRORO_BLE_PROBE
// (env cardputer-adv-ble-probe, never released); step 3 replaces it with the real link.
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
#include <esp_attr.h>
#include <SD.h>
#include <functional>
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

// The controller explains itself with the ROM's printf, which goes to USB: caught here meanwhile, with
// ESP-IDF's own log lines, in RTC memory, which a watchdog reset keeps. `ble log` shows it after the reset
// and copies it to /ble-probe.log on the card.
static constexpr uint32_t kRtcMagic = 0x424c4531;  // "BLE1"
RTC_NOINIT_ATTR static uint32_t rtcMagic;
RTC_NOINIT_ATTR static uint32_t rtcLen;
RTC_NOINIT_ATTR static char romOut[3072];
static void romPutc(char c) {
    if (rtcLen < sizeof(romOut) - 1) romOut[rtcLen++] = c;
}
static int logToRtc(const char* fmt, va_list args) {
    char line[160];
    int n = vsnprintf(line, sizeof(line), fmt, args);
    for (int i = 0; i < n && line[i]; i++) romPutc(line[i]);
    return n;
}
static void mark(const char* what) {
    for (const char* p = what; *p; p++) romPutc(*p);
    romPutc('\n');
}
static void markHeap(const char* when) {
    char line[160];
    snprintf(line, sizeof(line), "%lu ms, %s: internal free %u, largest %u, min ever %u", (unsigned long)millis(), when,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    mark(line);
}

class TrialCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer*) override { mark("a central connected"); markHeap("connected"); }
    void onDisconnect(BLEServer* s) override {
        mark("the central disconnected");
        s->getAdvertising()->start();
    }
};

static bool startAdvertising(bool keepLog = false) {
    uint32_t t0 = millis();
    if (!keepLog) {
        rtcMagic = kRtcMagic;
        rtcLen = 0;
    }
    mark("probe: before BLEDevice::init");
    esp_rom_install_channel_putc(2, romPutc);
    vprintf_like_t before = esp_log_set_vprintf(logToRtc);
    failedN = 0;
    heap_caps_register_failed_alloc_callback(onAllocFailed);
    console.printf("ble probe: controller %s\n", btdm_controller_get_compile_version());
    esp_log_level_set("*", ESP_LOG_INFO);
    esp_log_level_set("wifi", ESP_LOG_WARN);
    BLEDevice::init("roro-probe");
    bool ok = BLEDevice::getInitialized();
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_log_set_vprintf(before);
    esp_rom_install_channel_putc(2, nullptr);
    mark("probe: BLEDevice::init returned");
    romOut[rtcLen] = 0;
    console.printf("ble probe: ROM said (%u bytes):\n%s\n", (unsigned)rtcLen, romOut);
    heapLine("after init");
    for (int i = 0; i < failedN && i < 8; i++)
        console.printf("ble probe: allocation failed: %u bytes, caps %08x\n", (unsigned)failedSize[i], (unsigned)failedCaps[i]);
    console.printf("ble probe: %d failed allocations\n", (int)failedN);
    if (!ok) return console.println("ble probe: init failed, stopping there"), false;
    BLEServer* server = BLEDevice::createServer();
    server->setCallbacks(new TrialCallbacks());
    BLEService* service = server->createService(kService);
    service->createCharacteristic(kRx, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
    service->createCharacteristic(kTx, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
    service->start();
    BLEAdvertising* adv = server->getAdvertising();
    adv->addServiceUUID(kService);
    adv->start();
    started = true;
    console.printf("ble probe: advertising as roro-probe (%lu ms)\n", (unsigned long)(millis() - t0));
    mark("advertising as roro-probe");
    return true;
}

// `ble trial <seconds>`: Wi-Fi off (and with it the VPN, IRC, the Debug Console), BLE on and advertising
// for that long, then BLE off and Wi-Fi back: what it costs where Q331 puts it. Everything goes to the
// RTC log, read with `ble log` once Wi-Fi is back.
static std::function<void(bool)> trialWifiPause;
static int trialState;  // 0 idle, 1 Wi-Fi going, 2 advertising, 3 Wi-Fi coming back
static uint32_t trialAt, trialSeconds;

void bleProbeTrialStart(uint32_t seconds, std::function<void(bool)> wifiPause) {
    trialWifiPause = wifiPause;
    trialSeconds = seconds;
    rtcMagic = kRtcMagic;
    rtcLen = 0;
    markHeap("trial, before Wi-Fi off");
    trialWifiPause(true);
    trialAt = millis();
    trialState = 1;
}

void bleProbeTick() {
    uint32_t now = millis();
    if (trialState == 1 && now - trialAt > 8000) {
        markHeap("Wi-Fi off");
        bool ok = startAdvertising(true);
        markHeap(ok ? "advertising" : "BLE failed");
        trialAt = now;
        trialState = 2;
        if (!ok) trialSeconds = 0;
    } else if (trialState == 2 && now - trialAt > trialSeconds * 1000) {
        markHeap("before BLE off");
        BLEDevice::deinit(false);
        started = false;
        markHeap("BLE off");
        trialWifiPause(false);
        trialAt = now;
        trialState = 3;
    } else if (trialState == 3 && now - trialAt > 20000) {
        markHeap("Wi-Fi back, 20 s later");
        trialState = 0;
    } else if (trialState == 2 && (now / 10000) != ((now - 50) / 10000)) {
        static uint32_t lastMarked;
        if (now - lastMarked > 9000) {
            lastMarked = now;
            markHeap("advertising");
        }
    }
}

bool bleProbeCommand(const String& line, KeyValueStore& nvs) {
    if (line == "ble heap") return heapLine("now"), true;
    if (line == "ble log") {
        if (rtcMagic != kRtcMagic || rtcLen >= sizeof(romOut)) return console.println("ble probe: nothing kept"), true;
        romOut[rtcLen] = 0;
        console.printf("ble probe: kept from the last try (%u bytes):\n%s\n", (unsigned)rtcLen, romOut);
        File f = SD.open("/ble-probe.log", FILE_APPEND);
        if (f) {
            f.printf("--- %lu ms after boot\n%s\n", (unsigned long)millis(), romOut);
            f.close();
            console.println("ble probe: copied to /ble-probe.log");
        } else console.println("ble probe: card not writable, not copied");
        return true;
    }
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
