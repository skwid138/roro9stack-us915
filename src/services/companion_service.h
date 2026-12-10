#pragma once

#include "memory_room.h"
#include "platform/out.h"

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "companion.h"
#include "key_value_store.h"
#include "slot_map.h"
#include "platform/ble_link.h"
#include "service.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/gnss_service.h"
#include "services/mesh_service.h"
#include "services/storage_service.h"
#include "settings.h"

namespace roro {

// The MeshCore app, over Bluetooth (M6): the link (BleLink) carries the app's frames, lib/companion answers
// them, and this is the device behind it (Q320): the Mesh Service's node, channels and messages, the
// Clock, the battery and the card. The device's rules hold for the app (Q323): what it refuses, the app
// gets the protocol's error for.
//
// Bluetooth is on from boot only (ADR 0012): switching it on asks for a restart; off stops it at once.
// Wi-Fi stays on beside it; what needs TLS (IRC, Gemini, update checks) finds too little memory meanwhile.
class CompanionService : public Service, private companion::Device, private companion::Sink, private MeshObserver {
   public:
    CompanionService(MeshService& mesh, ClockService& clock, BatteryService& battery, StorageService& storage,
                     GnssService& gnss, Settings& settings, KeyValueStore& store)
        : mesh_(mesh), clock_(clock), battery_(battery), storage_(storage), gnss_(gnss), settings_(settings),
          store_(store) {}
    const char* name() const override { return "companion"; }
    uint32_t tickIntervalMs() const override { return 20; }
    void start() override;  // Bluetooth starts here, if it is on: before Wi-Fi or the mesh take memory
    void tick(uint32_t nowMs) override;

    bool on() const { return link_.running(); }
    // On in Settings, but off until a restart: switched on since the last one, or it wouldn't start.
    bool waitingForRestart() const { return settings_.getBool(Setting::Bluetooth) && !link_.running(); }
    BleLink::State state() const { return link_.state(); }
    bool connected() const { return link_.state() == BleLink::State::Ready; }
    uint32_t pin() const { return link_.pin(); }  // while a phone pairs: the 6 digits to show (Q322)
    std::string bondedPhone() const { return link_.bondedPhone(); }
    bool forgetPhone() { return link_.forgetBond(); }
    std::string advertisedName() const;
    const std::string& startError() const { return startError_; }
    void printStatus(Out& out) const;

    // A factory reset the phone asked for (Q487), asked on the device's own screen (SystemDialogs) while open:
    // Erase, or Cancel, which is also what no answer within kResetAskMs means.
    static constexpr uint32_t kResetAskMs = 30000;
    bool resetAsked() const { return resetAskedMs_ != 0; }
    uint32_t resetSecondsLeft(uint32_t nowMs) const;
    void answerReset(bool erase);

    static constexpr uint32_t kStartFloor = memory::floorFor(memory::cost::kBluetooth);  // 60 KB: it holds 50 running (ADR 0012)

   private:
    // companion::Device
    companion::Self self() override;
    companion::About about() override;
    size_t contactCount() override;
    size_t contactSlots() override;
    bool contactAt(size_t slot, companion::Contact& out) override;
    bool contactByKey(const meshcore::PublicKey& key, companion::Contact& out) override;
    companion::Contact contactOf(const mesh::NodeRecord& n) const;
    companion::Err removeContact(const meshcore::PublicKey& key) override;
    bool advertPath(const uint8_t prefix[7], companion::AdvertPath& out) override;
    companion::Err setFavourite(const meshcore::PublicKey& key, bool on) override;
    companion::Err login(const meshcore::PublicKey& key, const std::string& password, companion::Sending& out) override;
    bool loggedIn(const meshcore::PublicKey& key) override;
    void logout(const meshcore::PublicKey& key) override;
    companion::Err resetPath(const meshcore::PublicKey& key) override;
    companion::ChannelSlot channel(size_t index) override;
    companion::Err setChannel(size_t index, const companion::ChannelSlot& slot) override;
    companion::Err sendDirect(const uint8_t prefix[6], uint32_t timestamp, const std::string& text,
                              companion::Sending& out) override;
    companion::Err sendChannel(size_t index, const std::string& text) override;
    companion::Err advertise(bool flood) override;
    uint32_t utc() override;
    companion::Err setTime(uint32_t utc) override;
    uint16_t batteryMv() override;
    void storageKb(uint32_t& used, uint32_t& total) override;
    // M7, step 1 (Q420-Q441)
    companion::Err setPermissions(const meshcore::PublicKey& key, uint8_t flags) override;
    companion::Err sendCli(const uint8_t prefix[6], uint8_t txtType, const std::string& text,
                           companion::Sending& out) override;
    companion::Err requestTelemetry(const meshcore::PublicKey& key, companion::Sending& out) override;
    companion::Err binaryRequest(const meshcore::PublicKey& key, const uint8_t* data, size_t len,
                                 companion::Sending& out) override;
    companion::Err anonRequest(const meshcore::PublicKey& key, const uint8_t* data, size_t len,
                               companion::Sending& out) override;
    companion::Err selfTelemetry(std::vector<uint8_t>& lpp) override;
    companion::Err sendChannelData(size_t slot, uint8_t pathLen, const uint8_t* path, uint16_t dataType,
                                   const uint8_t* data, size_t len) override;
    companion::Err sendControl(const uint8_t* payload, size_t len) override;
    companion::Err statistics(companion::Statistics& out) override;
    companion::Err setName(const std::string& name) override;
    companion::Err runCli(const std::string& command, std::string& reply) override;
    companion::FloodScope defaultScope() override;
    companion::Err setDefaultScope(const companion::FloodScope& scope) override;
    bool contactsReady() override { return mesh_.nodesRead(); }
    // M7 step 2 (Q478, Q479)
    companion::Err statusRequest(const meshcore::PublicKey& key, companion::Sending& out) override;
    companion::Err tracePath(uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* hashes, size_t len,
                             companion::Sending& out) override;
    companion::Err discoverPath(const meshcore::PublicKey& key, companion::Sending& out) override;
    // M7 step 3 (Q481-Q490)
    companion::Err exportContact(const meshcore::PublicKey* key) override;
    companion::Err shareContact(const meshcore::PublicKey& key) override;
    companion::Err importContact(const uint8_t* raw, size_t len) override;
    companion::Err setRadio(uint32_t freqKhz, uint32_t bwHz, uint8_t sf, uint8_t cr) override;
    companion::Err setTxPower(int8_t dbm) override;
    void tuning(uint32_t& rxDelayX1000, uint32_t& airtimeFactorX1000) override;
    companion::Err setPosition(int32_t lat, int32_t lon) override;
    companion::Err reboot() override;
    companion::Err factoryReset() override;
    companion::Err sign(const uint8_t* data, size_t len, uint8_t signature[64]) override;
    std::string customVars() override;
    companion::Err setCustomVar(const std::string& name, const std::string& value) override;
    companion::Err sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len) override;
    companion::Err sendRawPacket(const uint8_t* raw, size_t len) override;
    companion::Err setPathHashMode(uint8_t mode) override;
    uint8_t pathHashMode() override { return pathHashMode_; }
    // companion::Sink
    void send(const uint8_t* frame, size_t len) override;
    // MeshObserver
    void meshChannelMessage(const mesh::ChannelMessage& message) override;
    void meshDirectMessage(const mesh::DirectMessage& message) override;
    void meshNode(const mesh::NodeRecord& node) override;
    void meshPathUpdated(const meshcore::PublicKey& key) override;
    void meshSendUpdate(const mesh::SendUpdate& update) override;
    void meshLogin(const mesh::LoginResult& result) override;
    void meshResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind, const uint8_t* data,
                      size_t len) override;
    void meshChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                         size_t len) override;
    void meshControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override;
    void meshTrace(const mesh::TraceResult& trace) override;
    void meshPathDiscovered(const mesh::DiscoveredPath& path) override;
    void meshRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) override;
    void meshRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override;

    uint32_t sendTimeoutMs(bool flood, uint8_t hops) const;
    // A node's last advert, read from the card for an export or a share (Q481): handed to `use` on the main loop,
    // unless the app went away meanwhile (its answer then reaches nobody).
    void readAdvert(const meshcore::PublicKey& key, std::function<void(std::vector<uint8_t>&)> use);
    void resetStep(uint32_t nowMs);
    bool eraseMesh();
    void logLink();
    // What the app asked and the device refused, on the console: `refusedBefore` the count before answering,
    // `len` the frame's length when one frame was answered (0: commands held for the node list).
    void logRefusals(uint32_t refusedBefore, size_t len);
    // A request handed to the mesh, as SENT tells the app; `why` "" when it went.
    companion::Err requestSent(const char* what, const std::string& why, const mesh::Sent& sent,
                               companion::Sending& out);

    MeshService& mesh_;
    ClockService& clock_;
    BatteryService& battery_;
    StorageService& storage_;
    GnssService& gnss_;
    Settings& settings_;
    KeyValueStore& store_;  // the default flood scope (Q439), under a key of its own: no Settings row
    BleLink link_;
    bool wasReady_ = false;
    BleLink::State loggedState_ = BleLink::State::Off;
    int loggedDiag_[static_cast<size_t>(BleLink::Diag::kCount)] = {-1, -1};
    std::string startError_;
    // Frames for the phone, sent one at a time: NimBLE has 8 buffers, and a burst would run out.
    static constexpr size_t kOutQueue = 8;
    static constexpr uint32_t kSendGapMs = 30;
    uint32_t lastSentMs_ = 0;
    uint32_t outDropped_ = 0;
    struct Pending {  // a private message from the app, until it is delivered: for the round trip
        uint32_t id, sentMs;
    };
    // Only while Bluetooth runs: an std::deque takes half a kilobyte even empty, and with Bluetooth off
    // every kilobyte is IRC's (Q334).
    struct Session {
        explicit Session(CompanionService& s) : companion(s, s) {}
        companion::Companion companion;
        std::deque<std::vector<uint8_t>> out;
        std::deque<Pending> pending;
        companion::SlotMap slots;  // the app's channel slots
    };
    companion::SlotMap& slots();  // bound to the device's channels as they are now
    std::unique_ptr<Session> session_;
    bool sendingForApp_ = false;  // in sendChannel: the channel message on its way is the app's own
    bool contactsWereReady_ = true;  // the node list was read when last looked at (Q441)
    // `reboot` from the phone (Q431): asked, and when to restart, once its reply has gone out.
    bool rebootAsked_ = false;
    uint32_t rebootAtMs_ = 0;
    // M7 step 3. Each connection's number: a card read answered after the app went away is dropped (Q481).
    uint32_t connection_ = 0;
    // The factory reset (Q487): when it was asked (0: not open), and once Erase was chosen, when to erase and
    // restart (its `00` out first), and until when a busy card may be tried again.
    uint32_t resetAskedMs_ = 0;
    uint32_t eraseAtMs_ = 0, eraseGiveUpMs_ = 0;
    uint8_t pathHashMode_ = 0;  // as set from the app this start (Q490): DEVICE_INFO says it
};

}  // namespace roro
