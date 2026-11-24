#include "platform/ble_link.h"
#include "settings.h"

#include <esp_bt.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <nvs.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

#include <cstring>
#include "platform/clock.h"

extern "C" void ble_store_config_init(void);

namespace roro {

namespace {

// Upstream's service and characteristics (lib/companion/PROTOCOL.md, 1.1): what the app looks for.
// 6E400001-B5A3-F393-E0A9-E50E24DCCA9E and its 02 (RX) and 03 (TX), NimBLE's byte order (least first).
#define NUS_UUID(n) BLE_UUID128_INIT(0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, n, 0x00, 0x40, 0x6E)
const ble_uuid128_t kService = NUS_UUID(0x01);
const ble_uuid128_t kRx = NUS_UUID(0x02);
const ble_uuid128_t kTx = NUS_UUID(0x03);

struct Frame {
    uint8_t len;
    uint8_t data[BleLink::kMaxFrame];
};

BleLink* active = nullptr;  // the one NimBLE calls back

// What NimBLE's callbacks need, kept while the stack runs.
uint16_t txHandle = 0;
std::atomic<bool> subscribed{false};          // the phone asked for TX's notifications (as Arduino's notify() checked)
std::atomic<uint32_t> passkey{0};             // the PIN shown for this connection's pairing
std::atomic<bool> readvertise{false};         // advertise again when the phone leaves (advertiseOnDisconnect)
uint8_t txValue[BleLink::kMaxFrame];          // what a read of TX returns: the last frame sent
std::atomic<uint8_t> txLen{0};
std::string deviceName;
SemaphoreHandle_t synced = nullptr;
uint8_t ownAddrType = BLE_OWN_ADDR_PUBLIC;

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

// A PIN of six digits from the chip's generator (Q322), any of them 0, shown with its leading zeros: NimBLE's
// passkey is the number 0 to 999999, and the phone reads the six digits typed as that number. 000000 alone is drawn again, since 0
// is what pin() answers while no PIN is showing.
uint32_t freshPin() {
    uint32_t pin;
    do pin = esp_random() % 1000000;
    while (pin == 0);
    return pin;
}

std::string addressText(const uint8_t a[6]) {  // as phones show it: most significant byte first
    char out[18];
    std::snprintf(out, sizeof out, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
    return out;
}

int onAccess(uint16_t, uint16_t attr, ble_gatt_access_ctxt* ctxt, void*) {
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t buf[BleLink::kMaxFrame];
        uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
        if (len > sizeof buf) {
            if (active) active->onWrite(nullptr, len);  // counted as dropped: too long, before any byte is read
            return 0;
        }
        if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof buf, &len) != 0) return BLE_ATT_ERR_UNLIKELY;
        if (active) active->onWrite(buf, len);
        return 0;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR && attr == txHandle)
        return os_mbuf_append(ctxt->om, txValue, txLen.load()) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    return BLE_ATT_ERR_UNLIKELY;
}

// RX needs an encrypted, authenticated link; TX has no security flags (see begin()).
const ble_gatt_chr_def kCharacteristics[] = {
    {.uuid = &kRx.u, .access_cb = onAccess, .arg = nullptr, .descriptors = nullptr,
     .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN,
     .min_key_size = 0, .val_handle = nullptr, .cpfd = nullptr},
    {.uuid = &kTx.u, .access_cb = onAccess, .arg = nullptr, .descriptors = nullptr,
     .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, .min_key_size = 0, .val_handle = &txHandle, .cpfd = nullptr},
    {},
};
const ble_gatt_svc_def kServices[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &kService.u, .includes = nullptr, .characteristics = kCharacteristics},
    {},
};

int onGap(ble_gap_event* event, void*);

// The service in the advertisement, the name in the scan response: both don't fit in 31 bytes.
bool advertise() {
    ble_hs_adv_fields data = {};
    data.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;  // 0x06
    data.uuids128 = &kService;
    data.num_uuids128 = 1;
    data.uuids128_is_complete = 1;
    ble_hs_adv_fields response = {};
    response.name = reinterpret_cast<const uint8_t*>(deviceName.data());
    response.name_len = deviceName.size();
    response.name_is_complete = 1;
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;  // intervals: NimBLE's defaults, as Arduino left them
    return ble_gap_adv_set_fields(&data) == 0 && ble_gap_adv_rsp_set_fields(&response) == 0 &&
           ble_gap_adv_start(ownAddrType, nullptr, BLE_HS_FOREVER, &params, onGap, nullptr) == 0;
}

int onGap(ble_gap_event* event, void*) {
    ble_gap_conn_desc desc;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status != 0) {
                if (readvertise) advertise();
            } else if (ble_gap_conn_find(event->connect.conn_handle, &desc) == 0 && active) {
                subscribed = false;
                active->onConnect(event->connect.conn_handle, desc.peer_id_addr.val);
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            subscribed = false;
            if (active) active->onDisconnect();
            if (readvertise) advertise();
            break;
        case BLE_GAP_EVENT_PASSKEY_ACTION: {
            // Passkey Entry, the device displaying: our PIN is the one the phone's user types. No numeric
            // comparison (Arduino's onConfirmPIN said no).
            ble_sm_io io = {};
            io.action = event->passkey.params.action;
            if (io.action == BLE_SM_IOACT_DISP) {
                io.passkey = passkey.load();
                ble_sm_inject_io(event->passkey.conn_handle, &io);
                if (active) active->onPassKey(io.passkey);
            } else if (io.action == BLE_SM_IOACT_NUMCMP) {
                io.numcmp_accept = 0;
                ble_sm_inject_io(event->passkey.conn_handle, &io);
            }
            break;
        }
        case BLE_GAP_EVENT_ENC_CHANGE:
            if (active && ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0)
                active->onAuthenticated(event->enc_change.status == 0, desc.sec_state.encrypted && desc.sec_state.authenticated);
            break;
        case BLE_GAP_EVENT_REPEAT_PAIRING:
            // A phone we have a bond with pairs again: the old bond goes, the pairing goes on (as Arduino's).
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) != 0) return BLE_GAP_REPEAT_PAIRING_IGNORE;
            ble_store_util_delete_peer(&desc.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        case BLE_GAP_EVENT_MTU:
            if (active) active->onMtu(event->mtu.value);
            break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if (event->subscribe.attr_handle == txHandle) subscribed = event->subscribe.cur_notify;
            break;
        default:
            break;
    }
    return 0;
}

void onSync() {
    // As Arduino's onSync: an address to use, the public one if the chip has it.
    if (ble_hs_util_ensure_addr(0) != 0) return;
    ownAddrType = ble_hs_id_copy_addr(BLE_OWN_ADDR_PUBLIC, nullptr, nullptr) == 0 ? BLE_OWN_ADDR_PUBLIC : BLE_OWN_ADDR_RANDOM;
    if (synced) xSemaphoreGive(synced);
}

void onReset(int) {}

void hostTask(void*) {
    nimble_port_run();  // returns when nimble_port_stop() is called
    nimble_port_freertos_deinit();
}

}  // namespace

bool BleLink::wanted() {
    nvs_handle_t h;
    int32_t on = 0;
    if (nvs_open("roro", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, Settings::key(Setting::Bluetooth), &on);  // Settings isn't loaded yet: its key, read here
        nvs_close(h);
    }
    return on == 1;
}

bool BleLink::begin(const std::string& name) {
    if (running_) return true;
    queue_ = xQueueCreate(kQueued, sizeof(Frame));
    if (!queue_) return false;
    if (!synced) synced = xSemaphoreCreateBinary();
    active = this;
    deviceName = name.substr(0, 29);  // the scan response's room for it
    passkey = freshPin();
    txLen = 0;
    auto fail = [this]() {
        vQueueDelete(static_cast<QueueHandle_t>(queue_));
        queue_ = nullptr;
        active = nullptr;
        return false;
    };
    if (nimble_port_init() != ESP_OK) return fail();

    ble_hs_cfg.reset_cb = onReset;
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    // Passkey Entry with bonding and Secure Connections, as upstream (PROTOCOL.md, 1.4): the device displays.
    // Pairing waits for the app's first read or write, as upstream: nothing asks for it on connecting, which
    // collided with the app asking the phone to bond and failed the pairing.
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(deviceName.c_str());
    // No encryption flags on TX: with them the phone was asked to pair as soon as it subscribed, while the app
    // asked its phone to bond at the same moment, and the two pairings stalled each other until the 30 s
    // timeout. Nothing goes out on it before the link is paired (send() waits for Ready); RX's write needs it.
    if (ble_gatts_count_cfg(kServices) != 0 || ble_gatts_add_svcs(kServices) != 0) {
        nimble_port_deinit();
        return fail();
    }
    ble_store_config_init();  // bonds in NVS ("nimble_bond")

    static bool listening = false;
    if (!listening) listening = ble_gap_event_listener_register(&listener, onGapEvent, nullptr) == 0;

    xSemaphoreTake(synced, 0);
    nimble_port_freertos_init(hostTask);
    if (xSemaphoreTake(synced, pdMS_TO_TICKS(3000)) != pdTRUE) {
        nimble_port_stop();
        nimble_port_deinit();
        return fail();
    }
    readvertise = true;
    advertise();
    running_ = true;
    state_ = State::Advertising;
    return true;
}

void BleLink::end() {
    if (!running_) return;
    // The phone goes first, and NimBLE is let handle its leaving before the host stops (stopping it ends the
    // connection, whose event then ran on a stack half taken down: a panic in nimble_host, each time
    // Bluetooth was switched off with the app connected).
    readvertise = false;
    ble_gap_adv_stop();
    uint16_t h = handle_.load();
    if (h != 0xFFFF) {
        ble_gap_terminate(h, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 40 && handle_.load() != 0xFFFF; i++) delayMs(50);  // onDisconnect: 2 s at most
        delayMs(100);
    }
    active = nullptr;
    // Stopping advertising (above) arms NimBLE's host timer to fire at once (ble_gap_slave_reset_state,
    // ble_hs_timer_resched). Stopping the host then deletes that timer, and a callback the esp_timer task had
    // already started ran on its freed event: a panic in npl_freertos_eventq_put, once on ble off
    // (2026-11-20). So that timer is let run first. (NimBLE's callout teardown frees the event before stopping
    // the timer and doesn't wait for a running callback: a framework bug.)
    if (!flushTimerTask()) delayMs(50);
    nimble_port_stop();
    nimble_port_deinit();
    // As Arduino's deinit(true): the controller off, and BLE's memory back to the heap for good (Classic's
    // went at the start: platform/startup.cpp).
    esp_bt_controller_disable();
    esp_bt_controller_deinit();
    esp_bt_mem_release(ESP_BT_MODE_BLE);
    vQueueDelete(static_cast<QueueHandle_t>(queue_));
    queue_ = nullptr;
    running_ = false;
    state_ = State::Off;
}

void BleLink::onConnect(uint16_t handle, const uint8_t peerAddr[6]) {
    handle_ = handle;
    std::memcpy(peer_, peerAddr, 6);
    mtu_ = 23;
    passkey = freshPin();  // a new one each time a phone may pair
    stats_.connects++;
    state_ = State::Connected;
}

void BleLink::onDisconnect() {
    handle_ = 0xFFFF;
    pin_ = 0;
    if (queue_) xQueueReset(static_cast<QueueHandle_t>(queue_));
    state_ = State::Advertising;  // advertising again: onGap()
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
    if (state_.load() != State::Ready || len > kMaxFrame || len + 3 > mtu_.load()) return false;
    std::memcpy(txValue, frame, len);
    txLen = static_cast<uint8_t>(len);
    // Only to a phone that subscribed, as Arduino's notify(): NimBLE's own call sends regardless.
    if (subscribed.load()) {
        os_mbuf* om = ble_hs_mbuf_from_flat(frame, len);
        if (!om || ble_gatts_notify_custom(handle_.load(), txHandle, om) != 0) return false;
    }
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
