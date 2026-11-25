#pragma once

#include "memory_room.h"
#include "platform/out.h"

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "companion.h"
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
                     GnssService& gnss, Settings& settings)
        : mesh_(mesh), clock_(clock), battery_(battery), storage_(storage), gnss_(gnss), settings_(settings) {}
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
    // companion::Sink
    void send(const uint8_t* frame, size_t len) override;
    // MeshObserver
    void meshChannelMessage(const mesh::ChannelMessage& message) override;
    void meshDirectMessage(const mesh::DirectMessage& message) override;
    void meshNode(const mesh::NodeRecord& node) override;
    void meshPathUpdated(const meshcore::PublicKey& key) override;
    void meshSendUpdate(const mesh::SendUpdate& update) override;
    void meshLogin(const mesh::LoginResult& result) override;

    uint32_t sendTimeoutMs(bool flood, uint8_t hops) const;
    void logLink();

    MeshService& mesh_;
    ClockService& clock_;
    BatteryService& battery_;
    StorageService& storage_;
    GnssService& gnss_;
    Settings& settings_;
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
};

}  // namespace roro
