#pragma once

#include "memory_room.h"
#include "platform/out.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "conversations.h"
#include "event_bus.h"
#include "mesh_log.h"
#include "mesh_node.h"
#include "service.h"
#include "services/battery_service.h"
#include "services/clock_service.h"
#include "services/gnss_service.h"
#include "services/radio_service.h"
#include "settings.h"
#include "services/mesh_answers.h"
#include "services/storage_service.h"

namespace roro {

// Who else hears what the mesh does, as it happens: the companion app over Bluetooth (M6). Called on the
// main loop, from inside the Mesh Service's tick.
class MeshObserver {
   public:
    virtual ~MeshObserver() = default;
    virtual void meshChannelMessage(const mesh::ChannelMessage& message) { (void)message; }
    // A private message; or a node's reply to a command (txtType 1), or a command from a node not allowed
    // to run one here (txtType 3) (M7, Q427, Q428).
    virtual void meshDirectMessage(const mesh::DirectMessage& message) { (void)message; }
    virtual void meshNode(const mesh::NodeRecord& node) { (void)node; }
    virtual void meshPathUpdated(const meshcore::PublicKey& key) { (void)key; }
    virtual void meshSendUpdate(const mesh::SendUpdate& update) { (void)update; }
    virtual void meshLogin(const mesh::LoginResult& result) { (void)result; }  // M6, Q339
    // M7: an answer to a request (Q426, Q434), channel data (Q433), control data from a neighbour (Q435).
    virtual void meshResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind, const uint8_t* data,
                              size_t len) {
        (void)node, (void)tag, (void)kind, (void)data, (void)len;
    }
    virtual void meshChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                                 size_t len) {
        (void)channel, (void)snr, (void)pathLen, (void)dataType, (void)data, (void)len;
    }
    virtual void meshControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
        (void)snr, (void)rssi, (void)payload, (void)len;
    }
    // M7 step 2: a trace back (Q479), a path discovery's answer (Q479), and every packet heard while the RX log
    // is on (Q480).
    virtual void meshTrace(const mesh::TraceResult& trace) { (void)trace; }
    virtual void meshPathDiscovered(const mesh::DiscoveredPath& path) { (void)path; }
    virtual void meshRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) {
        (void)snr, (void)rssi, (void)raw, (void)len;
    }
    // M7 step 3 (Q490): a direct raw data packet heard (RAW_CUSTOM), its payload as sent.
    virtual void meshRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
        (void)snr, (void)rssi, (void)payload, (void)len;
    }
};

// The MeshCore mesh, listening (docs/milestones/M4.md, ADR 0011). While Settings > Mesh is on (the
// default, Q290) it holds the radio on MeshCore's settings (Q292), hands what it hears to a
// receive-only chat node (lib/mesh), keeps the nodes and the channels' messages on the card under
// /mesh/ (Q299), and the newest in RAM. It never transmits (Q94).
class MeshService : public Service, private mesh::Host, private mesh::Listener, private mesh::CardSink {
   public:
    // Free heap the mesh needs to start: after taking its ~12 KB, 20 KB are left for the rest (Q86, Q314).
    static constexpr uint32_t kStartFloor = memory::floorFor(memory::cost::kMeshStart);  // 38 KB (memory_room.h)
    static constexpr uint32_t kRetryMs = 30000;

    MeshService(RadioService& radio, StorageService& storage, ClockService& clock, Settings& settings, EventBus& bus,
                GnssService& gnss, BatteryService& battery)
        : radio_(radio), storage_(storage), clock_(clock), settings_(settings), bus_(bus), gnss_(gnss), battery_(battery) {}
    const char* name() const override { return "mesh"; }
    uint32_t tickIntervalMs() const override { return 100; }
    void start() override;
    void tick(uint32_t nowMs) override;

    bool running() const { return node_ != nullptr; }
    bool waitingForMemory() const { return !node_ && short_; }  // on, but too little free heap to start (Q314)
    // Mesh is "Sending" (M5, Q316) and the region is confirmed: the device's own key is in use.
    bool sending() const;
    bool hasIdentity() const { return !settings_.getString(Setting::MeshKey).empty(); }
    std::string publicKey() const;  // hex, "" before the first key is made

    // The key, from USB only (Q306, as `debug token`): its 192 hex digits, or one to take instead.
    // This device's advert (Q309): zero-hop, heard by direct neighbours only, or flood, passed on by
    // every repeater. "" when queued, otherwise why not. One goes out by itself, zero-hop, when the
    // mesh starts Sending with the time known.
    std::string advertise(bool flood);

    std::string exportKey() const;
    std::string importKey(const std::string& hex);  // "" when taken; the mesh starts again with it
    const mesh::MessageHistory& history() const { return conversations_.history(); }
    std::vector<mesh::ChannelSpec> channels() const;
    std::vector<mesh::NodeRecord> nodes() const;  // most recently heard first: a copy, for the App and the console
    // One node, without copying the list: by its key, by key prefix (`len` bytes), or by its place (MeshNode::nodeAt).
    bool node(const meshcore::PublicKey& key, mesh::NodeRecord& out) const { return node_ && node_->node(key, out); }
    bool node(const uint8_t* prefix, size_t len, mesh::NodeRecord& out) const {
        return node_ && node_->nodeByPrefix(prefix, len, out);
    }
    size_t nodeSlots() const { return node_ ? node_->nodeSlots() : 0; }
    bool nodeAt(size_t slot, mesh::NodeRecord& out) const { return node_ && node_->nodeAt(slot, out); }
    size_t nodeCount() const { return node_ ? node_->nodeCount() : 0; }
    bool paused() const { return node_ && radio_.meshPaused(); }  // the Scanner has the radio
    bool saving() const;  // the history goes to the card

    // Unread messages (Q301): per channel, and in all. A channel being looked at has none, and its
    // messages raise no Notification.
    int unread(size_t channel) const { return conversations_.unread(channel); }
    const mesh::DirectHistory& direct() const { return conversations_.direct(); }
    void viewingDirect(const meshcore::PublicKey* node);  // a conversation open in the App, or nullptr

    // Sending (M5, Q310, Q311): "" when it is on its way, otherwise why not. Only while Mesh is
    // Sending and the time is known. Its state follows in the history.
    std::string sendChannel(size_t channel, const std::string& text);
    // `id`, when given, is the message's in the updates that follow (MeshObserver::meshSendUpdate).
    std::string sendDirect(const meshcore::PublicKey& node, const std::string& text, uint32_t* id = nullptr);
    // What the companion app may ask of the node list (M6, Q326).
    bool route(const meshcore::PublicKey& key, mesh::Route& out) const;
    bool advertRoute(const uint8_t prefix[7], mesh::AdvertRoute& out) const;
    bool setFavourite(const meshcore::PublicKey& key, bool on) { return node_ && node_->setFavourite(key, on); }
    // What the node may ask of this device (M7, Q422): mesh::kPerm* bits, kept in its line on the card.
    bool setPermissions(const meshcore::PublicKey& key, uint8_t permissions) {
        return node_ && node_->setPermissions(key, permissions);
    }
    // The node list as the card has it, this start (Q441): read back, or nothing to wait for (the mesh off,
    // no card, or the read-back gave up). The phone's commands about nodes wait for it.
    bool nodesRead() const { return !node_ || nodesRead_; }

    // For the phone's app (M7): "" when it went, otherwise why not, as the sends above. A command to a node
    // (Q427) shows in its conversation as "$ command"; requests (Q426, Q434) are answered by meshResponse.
    std::string sendCli(const meshcore::PublicKey& node, uint8_t txtType, const std::string& text, mesh::Sent& out);
    std::string requestTelemetry(const meshcore::PublicKey& node, mesh::Sent& out);
    std::string binaryRequest(const meshcore::PublicKey& node, const uint8_t* data, size_t len, mesh::Sent& out);
    std::string anonRequest(const meshcore::PublicKey& node, const uint8_t* data, size_t len, mesh::Sent& out);
    std::string sendChannelData(size_t channel, uint8_t pathLen, const uint8_t* path, uint16_t dataType,
                                const uint8_t* data, size_t len);
    std::string sendControl(const uint8_t* payload, size_t len);
    // M7 step 2, for the phone's app: a status request (Q478), a trace and a path discovery (Q479), as the
    // requests above. The RX log (Q480): every packet heard to the observer's meshRawPacket, while on.
    std::string requestStatus(const meshcore::PublicKey& node, mesh::Sent& out);
    std::string sendTrace(uint32_t tag, uint32_t authCode, uint8_t flags, const uint8_t* hashes, size_t len, mesh::Sent& out);
    std::string discoverPath(const meshcore::PublicKey& node, mesh::Sent& out);
    void setRawLog(bool on);

    // M7 step 3, for the phone's app. Q481: a node's last advert as received, read back from its line on the
    // card in the storage task, then handed to `done` on the main loop (empty: none kept, or not on the card);
    // the device's own, a fresh advert (its position as Settings rounds it, when adverts carry it); a raw advert
    // sent again zero-hop with transport codes {0, 0}; one imported, handled as an advert heard. Q488: the
    // device's signature. Q490, under the airtime cap: raw data direct by a path, a raw packet that parses,
    // the path hash mode (0-2) of the floods the device starts. Each send says "" or why not.
    void lastAdvert(const meshcore::PublicKey& node, std::function<void(std::vector<uint8_t>)> done);
    std::string selfAdvert(std::vector<uint8_t>& raw);
    std::string shareAdvert(const std::vector<uint8_t>& raw);
    std::string importAdvert(const uint8_t* raw, size_t len);
    bool sign(const uint8_t* data, size_t len, uint8_t signature[64]);
    std::string sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len);
    std::string sendRawPacket(const uint8_t* raw, size_t len);
    std::string setPathHashMode(uint8_t mode);
    uint8_t pathHashMode() const;  // as kept in Settings (DEVICE_INFO's byte 81)

    // The Repeater Admin App (M7 step 2, Q467-Q475): one repeater at a time. While `admin` is set, what the App
    // sends that repeater is answered to it, not to the phone's app: its login, its commands' replies (matched by
    // their `xx|` prefix), its requests' and its traces' answers (by their tags). Each send says "" or why not;
    // without real time a repeater would drop it as a replay, and it isn't sent (Q465).
    void setAdmin(MeshObserver* admin, const meshcore::PublicKey* repeater);
    std::string adminLogin(const meshcore::PublicKey& node, const std::string& password = "");
    // A command (txt_type 1, as the phone's app sends it): `shown` is what the conversation writes, without its
    // prefix and its passwords masked (Q473, Q474).
    std::string adminCli(const meshcore::PublicKey& node, const std::string& text, const std::string& shown, mesh::Sent& out);
    enum class AdminAsk : uint8_t { Status, Telemetry, Binary };
    std::string adminRequest(const meshcore::PublicKey& node, AdminAsk ask, const uint8_t* data, size_t len, mesh::Sent& out);
    // Out and back by `hashes` (Q479): its tag is made here.
    std::string adminTrace(uint8_t flags, const uint8_t* hashes, size_t len, mesh::Sent& out);
    // A password the node took (a new admin password, Q473), kept for the next login as a room's (Q463).
    bool keepPassword(const meshcore::PublicKey& node, const std::string& password);
    // How long one packet's answer from this node may take, as upstream's SENT says (its route, or a flood).
    uint32_t answerTimeoutMs(const meshcore::PublicKey& node) const;
    // "" once the device's clock is real, otherwise why administering waits (Q465).
    std::string realTime() const;
    // The counts for the app's statistics (Q436): the node's, zeros while the mesh is off; the radio's.
    mesh::Stats nodeStats() const { return node_ ? node_->stats() : mesh::Stats{}; }
    float noiseFloor() const { return radio_.noiseFloor(); }
    uint32_t badPackets() const { return radio_.counters().crcErrors; }
    // The device's answers (Q428-Q431): a command run for a node or the owner's phone, and its telemetry.
    companion::CliReply runCli(const std::string& command, companion::CliCaller caller) {
        return companion::runCli(command, caller, answers_);
    }
    MeshAnswers& answers() { return answers_; }
    bool forget(const meshcore::PublicKey& key);  // until its next advert
    bool forgetRoute(const meshcore::PublicKey& key);  // the next message to it floods

    // Rooms, as a client (M6, Q339–Q342), and repeaters and sensors logged in to (M7 step 2, Q462). A room's
    // posts come as private messages from it, "author: text".
    enum class RoomState : uint8_t { Out, LoggingIn, In, Refused };
    RoomState roomState(const meshcore::PublicKey& key) const;  // since the mesh started
    bool roomPasswordKept(const meshcore::PublicKey& key) const;
    // Logs in with `password`, or with the one kept for the room when it's empty: "" when it's on its way,
    // otherwise why not. A yes keeps the password (Q341).
    std::string login(const meshcore::PublicKey& key, const std::string& password = "");
    void forgetRoomPassword(const meshcore::PublicKey& key);
    void logout(const meshcore::PublicKey& key);  // forgotten here as logged in; the room keeps its own list
    void setObserver(MeshObserver* observer) { observer_ = observer; }
    int totalUnread() const { return conversations_.totalUnread(); }
    void viewing(int channel);  // -1: none
    uint32_t revision() const { return revision_; }  // changes with each message and node heard

    // Debug aids (Q302).
    void printStatus(Out& out) const;
    void printNodes(Out& out) const;
    void printChannels(Out& out) const;
    void setEcho(bool on) { echo_ = on; }
    // The channel list, as Settings keeps it: "" when it changed, otherwise why it can't.
    std::string addChannel(const std::string& name, const std::string& secretHex);
    std::string removeChannel(const std::string& name);

   private:
    // mesh::Host
    uint32_t millis() override;
    uint32_t utc() override;
    void random(uint8_t* out, size_t len) override;
    bool send(const uint8_t* data, size_t len) override;
    bool sendDone() override;
    uint32_t airtimeFor(size_t len) override;
    // mesh::Listener
    void onNode(const mesh::NodeRecord& node, bool isNew) override;
    void onAdvert(const mesh::NodeRecord& node, bool isNew, const uint8_t* raw, size_t len) override;  // Q481
    void onRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override;  // Q490
    void onChannelMessage(const mesh::ChannelMessage& message) override;
    void onDirectMessage(const mesh::DirectMessage& message) override;
    void onSendUpdate(const mesh::SendUpdate& update) override;
    void onPathUpdated(const meshcore::PublicKey& key) override;
    void onLogin(const mesh::LoginResult& result) override;
    bool keepsPassword(const meshcore::PublicKey& key) override;
    void onCliMessage(const mesh::DirectMessage& message) override;
    std::string onCliCommand(const mesh::NodeRecord& node, const std::string& text) override;
    size_t onTelemetryRequest(const mesh::NodeRecord& node, uint8_t kinds, uint8_t* out, size_t max) override;
    void onResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind, const uint8_t* data,
                    size_t len) override;
    void onChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                       size_t len) override;
    void onControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) override;
    void onTrace(const mesh::TraceResult& trace) override;
    void onPathDiscovered(const mesh::DiscoveredPath& path) override;
    void onRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) override;
    // mesh::CardSink: a conversation's line, to the card
    void append(const std::string& path, const std::string& line) override { storage_.appendLine(path, line); }
    std::string nameOf(const meshcore::PublicKey& key) const;  // the Node's name from the node list, "" when it isn't on it
    std::string authorName(const uint8_t prefix[4]) const;  // a room post's author: from the node list, or hex
    std::string sendable() const;  // "" when a message or an advert can go now, otherwise why not
    // Where this device's adverts say it is (Q307, Q317): false when they carry no position.
    bool advertPosition(double& lat, double& lon) const;
    void notify(const std::string& text);

    void enable(uint32_t nowMs);
    void restart();  // the node made again, with the key now in Settings
    bool storedIdentity(::mesh::LocalIdentity& out) const;
    void disable();
    void applyChannels();
    struct Loaded;
    // On the storage task, into `out` alone: the nodes, then the history (the private conversations only
    // when out.directToo). `startUtc`: the time this start began (0 if unknown); a node line heard
    // from then on doesn't clear a favourite the card holds (it was written before the card was read).
    static void loadNodes(Loaded& out, const std::vector<mesh::ChannelSpec>& channels, uint32_t startUtc);
    // The conversations' files read back (Q337), the nodes on the card naming each private one. All their
    // messages: those RAM has already are left out as they are restored (sameAsCard).
    static void loadHistory(Loaded& out, const std::vector<mesh::ChannelSpec>& channels,
                            const std::map<std::string, mesh::NodeRecord>& known);
    void dropLoaded();  // a read-back handed over and not applied: freed
    void applyLoaded(Loaded& done);  // the main loop's: this start's read-back given to the node and the history
    void readRadio();

    RadioService& radio_;
    StorageService& storage_;
    ClockService& clock_;
    Settings& settings_;
    EventBus& bus_;
    GnssService& gnss_;
    BatteryService& battery_;
    MeshAnswers answers_{*this, settings_, battery_, radio_, gnss_, clock_};
    bool advertised_ = false;  // this start's zero-hop advert is out
    uint32_t clockRefused_ = 0;  // packets refused for want of the time (Q308)
    std::unique_ptr<mesh::MeshNode> node_;
    uint32_t revision_ = 0;
    mesh::Conversations conversations_{*this};
    std::string channelText_;  // the setting last applied
    std::string channelError_;  // why it couldn't be, or ""
    uint32_t readSeq_ = 0;  // the radio's last packet handed over
    uint32_t wrongSettings_ = 0;  // packets heard while the Scanner had the radio elsewhere
    uint32_t badCrc_ = 0;
    uint32_t nodesSaved_ = 0;
    bool echo_ = false;
    struct KeptSince {  // a room on the card not among the nodes: its "since", for its next advert (Q342)
        meshcore::PublicKey key;
        uint32_t since;
    };
    // What one start's read-back found. The storage task fills one of its own and hands it over whole by
    // loaded_ (an atomic exchange, release then acquire): from then on it is the main loop's alone, so
    // neither task ever sees the other writing it.
    struct Loaded {
        uint32_t generation = 0;  // the start that queued it
        bool directToo = false;  // the private conversations were read too
        std::vector<mesh::NodeRecord> nodes;
        std::vector<KeptSince> since;  // most recently heard first
        mesh::RestoredList messages;
    };
    std::atomic<Loaded*> loaded_{nullptr};
    // A node's last advert read back from the card (Q481). The storage task fills `advert` and then sets `ended`
    // (release), or only sets it when the job is dropped (no card): the main loop reads `advert` once it sees
    // `ended` (acquire), and it is the main loop's alone from then on. `done` stays on the main loop.
    struct AdvertRead {
        std::vector<uint8_t> advert;
        std::atomic<bool> ended{false};
    };
    struct AdvertAsk {
        std::shared_ptr<AdvertRead> read;
        std::function<void(std::vector<uint8_t>)> done;
    };
    std::vector<AdvertAsk> adverts_;
    void answerAdverts();  // the main loop's: each read that ended handed to its `done`
    // Moved on by each start and stop (main loop only): a job whose number is no longer it was queued by
    // a start since gone, and drops what it reads.
    std::atomic<uint32_t> generation_{0};
    bool restored_ = false;
    // Q441: this start's node list is as the card has it. The read-back job says it ended by the generation it
    // was queued for, whether it ran or the storage task dropped it (no card): one that ends without handing
    // anything over leaves nothing to wait for.
    bool nodesRead_ = false;
    std::atomic<uint32_t> readBackEnded_{0};
    // The private conversations were read back from the card since boot (jobs run only with a card):
    // an off and on keeps them in RAM and doesn't read them again. Until then, each start reads them.
    bool directRestored_ = false;
    uint32_t lastTryMs_ = 0;
    bool short_ = false;  // the last try found too little memory: said once, retried quietly
    bool keyed_ = false;  // the node runs with the device's own key
    MeshObserver* observer_ = nullptr;
    struct Room {
        meshcore::PublicKey key;
        RoomState state;
        std::string password;  // the one a login is trying, until it's answered
    };
    std::vector<Room> rooms_;  // those logged in to, or tried, since the mesh started
    Room* roomOf(const meshcore::PublicKey& key);
    bool rawLog_ = false;  // the RX log is on (Q480), kept for the next start of the node
    // The commands sent lately, the phone's and the App's (Q473, Q474): a reply is matched to its command by its
    // prefix (or the node's last one), so its password is masked in the conversation, and the App's reply goes to
    // the App alone, its prefix left out.
    struct CliSent {
        meshcore::PublicKey key;
        std::string text;  // as sent, prefix included
        bool fromApp;
    };
    std::vector<CliSent> cliSent_;
    const CliSent* cliSentFor(const mesh::DirectMessage& reply) const;
    void rememberCli(const meshcore::PublicKey& key, const std::string& text, bool fromApp);
    MeshObserver* admin_ = nullptr;  // the Repeater Admin App, while it administers adminKey_
    meshcore::PublicKey adminKey_;
    bool adminLogin_ = false;  // the login on its way is the App's
    std::vector<uint32_t> adminTags_;  // its requests' and traces' tags, the last few
    bool adminTag(uint32_t tag, bool take);
};

}  // namespace roro
