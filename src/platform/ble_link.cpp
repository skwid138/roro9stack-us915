#include "platform/ble_link.h"

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <host/ble_gap.h>
#include <host/ble_store.h>
#include <nimble/nimble_port.h>
#include <nvs.h>

#include <cstring>
#include "platform/clock.h"

// Arduino asks this before setup() (ADR 0012): false gives the controller's memory back to the heap for
// good, and Bluetooth can't start before the next restart. The setting is read from NVS directly: nothing
// else is up yet.
extern "C" bool bleInUse(void) { return roro::BleLink::wanted(); }

namespace roro {

namespace {

// Upstream's service and characteristics (lib/companion/PROTOCOL.md, 1.1): what the app looks for.
const char* const kService = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
const char* const kRx = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
const char* const kTx = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

struct Frame {
    uint8_t len;
    uint8_t data[BleLink::kMaxFrame];
};

BleLink* active = nullptr;  // the one NimBLE calls back

// Waits until the esp_timer task has run every callback due by now. It runs them one at a time, in the order
// their alarms fall due, and a timer started later for the same moment goes after the others (esp_timer.c), so
// this one's turn comes after any NimBLE callback already started. Made once and never deleted: deleting it
// after a timeout would leave the same kind of callback on freed memory as the one this guards against.
bool flushTimerTask() {
    static SemaphoreHandle_t done = xSemaphoreCreateBinary();
    static esp_timer_handle_t timer = nullptr;
    if (!done) return false;
    if (!timer) {
        esp_timer_create_args_t args = {};
        args.callback = [](void*) { xSemaphoreGive(done); };
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "ble_flush";
        if (esp_timer_create(&args, &timer) != ESP_OK) return false;
    }
    xSemaphoreTake(done, 0);  // a give left by an earlier wait that timed out
    if (esp_timer_start_once(timer, 0) != ESP_OK) return false;
    return xSemaphoreTake(done, pdMS_TO_TICKS(100)) == pdTRUE;
}

// How the last encryption and the last link ended, which the library logs but doesn't pass on (its logs aren't
// built in). NimBLE gives listeners neither the passkey nor the pairing's end: those go to the connection only.
ble_gap_event_listener listener;
int onGapEvent(ble_gap_event* event, void*) {
    if (!active) return 0;
    switch (event->type) {
        case BLE_GAP_EVENT_ENC_CHANGE: active->noteDiag(BleLink::Diag::EncChange, event->enc_change.status); break;
        case BLE_GAP_EVENT_DISCONNECT: active->noteDiag(BleLink::Diag::Disconnect, event->disconnect.reason); break;
        default: break;
    }
    return 0;
}

class ServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer*, ble_gap_conn_desc* desc) override {
        if (active) active->onConnect(desc->conn_handle, desc->peer_id_addr.val);
    }
    void onDisconnect(BLEServer*, ble_gap_conn_desc*) override {
        if (active) active->onDisconnect();
    }
    void onMtuChanged(BLEServer*, ble_gap_conn_desc*, uint16_t mtu) override {
        if (active) active->onMtu(mtu);
    }
};

class SecurityCallbacks : public BLESecurityCallbacks {
    uint32_t onPassKeyRequest() override { return 0; }  // the phone shows nothing for us to type
    void onPassKeyNotify(uint32_t pin) override {
        if (active) active->onPassKey(pin);
    }
    bool onSecurityRequest() override { return true; }
    bool onConfirmPIN(uint32_t) override { return false; }  // no numeric comparison: the PIN is typed on the phone
    bool onAuthorizationRequest(uint16_t, uint16_t, bool) override { return true; }
    void onAuthenticationComplete(ble_gap_conn_desc* desc, int status) override {
        if (active) active->onAuthenticated(status == 0, desc && desc->sec_state.encrypted && desc->sec_state.authenticated);
    }
};

class RxCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* c, ble_gap_conn_desc*) override {
        if (active) active->onWrite(c->getData(), c->getLength());
    }
};

// A PIN of six digits, the first not 0, from the chip's generator.
uint32_t freshPin() { return 100000 + esp_random() % 900000; }

std::string addressText(const uint8_t a[6]) {  // as phones show it: most significant byte first
    char out[18];
    std::snprintf(out, sizeof out, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
    return out;
}

}  // namespace

bool BleLink::wanted() {
    nvs_handle_t h;
    int32_t on = 0;
    if (nvs_open("roro", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "ble_on", &on);
        nvs_close(h);
    }
    return on == 1;
}

bool BleLink::begin(const std::string& name) {
    if (running_) return true;
    queue_ = xQueueCreate(kQueued, sizeof(Frame));
    if (!queue_) return false;
    active = this;
    std::string shown = name.substr(0, 29);  // the scan response's room for it
    if (!BLEDevice::init(shown.c_str())) {
        vQueueDelete(static_cast<QueueHandle_t>(queue_));
        queue_ = nullptr;
        active = nullptr;
        return false;
    }
    // Passkey Entry with bonding and Secure Connections, as upstream (PROTOCOL.md, 1.4): the device displays.
    BLEDevice::setSecurityCallbacks(new SecurityCallbacks());
    BLESecurity::setCapability(ESP_IO_CAP_OUT);
    BLESecurity::setAuthenticationMode(true, true, true);
    BLESecurity::setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
    BLESecurity::setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
    BLESecurity::setPassKey(true, freshPin());
    // Pairing when the app first reads or writes, as upstream: not at once on connecting (the library's
    // default), which collides with the app asking the phone to bond and fails the pairing.
    BLESecurity::setForceAuthentication(false);

    static bool listening = false;
    if (!listening) listening = ble_gap_event_listener_register(&listener, onGapEvent, nullptr) == 0;

    BLEServer* server = BLEDevice::createServer();
    server->setCallbacks(new ServerCallbacks());
    server->advertiseOnDisconnect(true);
    BLEService* service = server->createService(kService);
    BLECharacteristic* rx = service->createCharacteristic(
        kRx, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR | BLECharacteristic::PROPERTY_WRITE_ENC |
                 BLECharacteristic::PROPERTY_WRITE_AUTHEN);
    rx->setCallbacks(new RxCallbacks());
    // No encryption flags on TX: with them the library asks the phone to pair as soon as it subscribes, while the
    // app asks its phone to bond at the same moment, and the two pairings stall each other until the 30 s
    // timeout. Nothing goes out on it before the link is paired (send() waits for Ready); RX's write needs it.
    BLECharacteristic* tx = service->createCharacteristic(kTx, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
    tx_ = tx;
    server_ = server;
    service->start();

    // The service in the advertisement, the name in the scan response: both don't fit in 31 bytes.
    BLEAdvertising* adv = BLEDevice::getAdvertising();
    BLEAdvertisementData data;
    data.setFlags(0x06);  // general discoverable, no classic Bluetooth
    data.setCompleteServices(BLEUUID(kService));
    adv->setAdvertisementData(data);
    BLEAdvertisementData response;
    response.setName(shown.c_str());
    adv->setScanResponseData(response);
    adv->start();
    running_ = true;
    state_ = State::Advertising;
    return true;
}

void BleLink::end() {
    if (!running_) return;
    // The phone goes first, and NimBLE is let handle it: the library's deinit deletes its server before it
    // stops NimBLE, and stopping it ends the connection, whose event then ran on the deleted server (a panic in
    // nimble_host, each time Bluetooth was switched off with the app connected).
    static_cast<BLEServer*>(server_)->advertiseOnDisconnect(false);
    BLEDevice::getAdvertising()->stop();
    uint16_t h = handle_.load();
    if (h != 0xFFFF) {
        ble_gap_terminate(h, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 40 && handle_.load() != 0xFFFF; i++) delayMs(50);  // onDisconnect: 2 s at most
        delayMs(100);  // the library's own handling of the event, after ours
    }
    active = nullptr;
    // Stopping advertising (above, and again in the library's deinit) arms NimBLE's host timer to fire at once
    // (ble_gap_slave_reset_state, ble_hs_timer_resched). Stopping the host then deletes that timer, and a callback
    // the esp_timer task had already started ran on its freed event: a panic in npl_freertos_eventq_put, once on
    // ble off (2026-11-20). So that timer is let run first, and the host is stopped here: the library's deinit then
    // finds it stopped, its advertising stop returns at once (BLE_HS_EDISABLED) without arming the timer again, and
    // its own nimble_port_stop does nothing. (NimBLE's callout teardown frees the event before stopping the timer
    // and doesn't wait for a running callback: a framework bug.)
    if (!flushTimerTask()) delayMs(50);
    nimble_port_stop();
    BLEDevice::deinit(true);
    vQueueDelete(static_cast<QueueHandle_t>(queue_));
    queue_ = nullptr;
    tx_ = nullptr;
    server_ = nullptr;
    running_ = false;
    state_ = State::Off;
}

void BleLink::onConnect(uint16_t handle, const uint8_t peerAddr[6]) {
    handle_ = handle;
    std::memcpy(peer_, peerAddr, 6);
    mtu_ = 23;
    BLESecurity::setPassKey(true, freshPin());  // a new one each time a phone may pair
    stats_.connects++;
    state_ = State::Connected;
}

void BleLink::onDisconnect() {
    handle_ = 0xFFFF;
    pin_ = 0;
    if (queue_) xQueueReset(static_cast<QueueHandle_t>(queue_));
    state_ = State::Advertising;  // NimBLE advertises again by itself (advertiseOnDisconnect)
}

void BleLink::onPassKey(uint32_t pin) {
    pin_ = pin;
    state_ = State::Pairing;
}

void BleLink::onAuthenticated(bool ok, bool encrypted) {
    bool pairing = state_.load() == State::Pairing;
    if (ok && encrypted) {
        pin_ = 0;
        state_ = State::Ready;
        if (pairing) {
            stats_.pairings++;
            prune_ = true;
        }
        return;
    }
    // Not the end of the link: NimBLE reports a failed step while the pairing still runs (the phone waiting for its
    // user to type the PIN, say), and cutting the link then failed every pairing. The phone retries or leaves;
    // nothing is exchanged before Ready anyway.
    // The PIN stays up meanwhile: it goes with the link, or when the pairing succeeds.
    stats_.pairingsFailed++;
}

void BleLink::onWrite(const uint8_t* data, size_t len) {
    if (state_.load() != State::Ready || !queue_ || len == 0 || len > kMaxFrame) {
        stats_.droppedIn++;
        return;
    }
    Frame f;
    f.len = static_cast<uint8_t>(len);
    std::memcpy(f.data, data, len);
    if (xQueueSend(static_cast<QueueHandle_t>(queue_), &f, 0) != pdTRUE) stats_.droppedIn++;  // as upstream: dropped
}

bool BleLink::receive(uint8_t* out, size_t& len) {
    if (!queue_) return false;
    Frame f;
    if (xQueueReceive(static_cast<QueueHandle_t>(queue_), &f, 0) != pdTRUE) return false;
    std::memcpy(out, f.data, f.len);
    len = f.len;
    stats_.framesIn++;
    return true;
}

bool BleLink::send(const uint8_t* frame, size_t len) {
    if (state_.load() != State::Ready || !tx_ || len > kMaxFrame || len + 3 > mtu_.load()) return false;
    BLECharacteristic* tx = static_cast<BLECharacteristic*>(tx_);
    tx->setValue(const_cast<uint8_t*>(frame), len);
    tx->notify();
    stats_.framesOut++;
    return true;
}

void BleLink::loop() {
    if (!prune_.exchange(false)) return;
    // One bonded phone (Q328): the one that just paired stays, the others go. The phone is known by its identity
    // address, which pairing just gave: not the private one it connected with (peer_), or the new bond would go too.
    ble_gap_conn_desc desc;
    if (ble_gap_conn_find(handle_.load(), &desc) != 0) return;
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS) != 0) return;
    for (int i = 0; i < n; i++)
        if (ble_addr_cmp(&peers[i], &desc.peer_id_addr) != 0) ble_gap_unpair(&peers[i]);
}

std::string BleLink::bondedPhone() const {
    if (!running_) return "";
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, CONFIG_BT_NIMBLE_MAX_BONDS) != 0 || n == 0) return "";
    return addressText(peers[0].val);
}

bool BleLink::forgetBond() {
    if (!running_) {  // NimBLE keeps its bonds in NVS, under its own namespace
        nvs_handle_t h;
        if (nvs_open("nimble_bond", NVS_READWRITE, &h) != ESP_OK) return true;  // never bonded
        bool ok = nvs_erase_all(h) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        return ok;
    }
    uint16_t h = handle_.load();
    if (h != 0xFFFF) ble_gap_terminate(h, BLE_ERR_REM_USER_CONN_TERM);
    return ble_store_clear() == 0;
}

std::string BleLink::peer() const {
    State s = state_.load();
    return s == State::Off || s == State::Advertising ? "" : addressText(peer_);
}

}  // namespace roro
