#pragma once

#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

#include "airtime.h"
#include "mesh_channels.h"
#include "mesh_log.h"
#include "mesh_passwords.h"

namespace roro::mesh {

// What the node needs from the device: time, randomness, and a way to send.
class Host {
   public:
    virtual ~Host() = default;
    virtual uint32_t millis() = 0;
    virtual uint32_t utc() = 0;  // seconds since 1970, or 0 while the time isn't known
    virtual void random(uint8_t* out, size_t len) = 0;
    // A packet to transmit (M5): false when it is refused (listening only, no clock, over the
    // hour's airtime...), and then it is dropped. Receive only unless the device says otherwise.
    virtual bool send(const uint8_t* data, size_t len) {
        (void)data;
        (void)len;
        return false;
    }
    virtual bool sendDone() { return true; }  // the last packet accepted has gone out
    virtual uint32_t airtimeFor(size_t len) {  // ms on the air: upstream waits 1.5 times that for it
        (void)len;
        return 0;
    }
};

// A private message to this device, from a node it knows (M5, Q310).
struct DirectMessage {
    PublicKey node;
    std::string nodeName;
    uint32_t senderTimestamp = 0, heardUtc = 0;
    int16_t rssi = 0;
    float snr = 0;
    uint8_t hops = 0;
    bool direct = false;  // came along a route, not by flood (the companion app shows which, M6)
    // A room's post (M6, Q339): `node` is the room, `author` the first 4 bytes of who wrote it.
    bool roomPost = false;
    uint8_t author[4] = {};
    // Upstream's txt_type (M7): 0 a message; 1 CLI data, a node's reply to a command; 3 a command from a
    // node not allowed to run one here (Q428). 1 and 3 come by Listener::onCliMessage, never as messages.
    uint8_t txtType = 0;
    std::string text;
};

// A request or a remote command handed to the radio (M7, Q426, Q427, Q434): what the companion's SENT says.
struct Sent {
    bool flood = false;  // no route known: by flood
    uint32_t timeoutMs = 0;  // how long one packet's answer may take
    uint32_t tag = 0;  // a request's, which its answer starts with; 0 for a command (nothing comes back for it)
};

// What an answer to this device answered (Q426, Q434): the request whose tag it carries, or none it has
// waiting (v1.18.0 hands those to the app too).
// Status: a repeater's or room's answer to the status request (M7 step 2, Q478), its stats struct.
enum class ResponseKind : uint8_t { Telemetry, Binary, Anon, Unmatched, Status };

// A trace that came back (M7 step 2, Q479): upstream's TRACE packet heard once its list of hashes was used
// up. Each repeater on the way added its receive SNR (x4, one byte) to the packet's path.
// Any trace heard so is handed over, as upstream's companion pushes it: the caller matches its tag. One with
// more than 64 bytes of hashes is dropped (MeshNode::sendTrace sends none).
struct TraceResult {
    uint32_t tag = 0, authCode = 0;
    uint8_t flags = 0;  // bits 0-1: each hash is 1 << n bytes
    uint8_t hashLen = 0;  // bytes of hashes, as sent
    uint8_t hashes[64] = {};
    uint8_t snrCount = 0;  // one per hop taken: hashLen >> (flags & 3)
    int8_t snrs[64] = {};  // x4, as upstream
    float lastSnr = 0;  // this device's, hearing the last hop
};

// A path discovery's answer (M7 step 2, Q479): the node's path out to it and back, upstream's encoded lengths.
struct DiscoveredPath {
    PublicKey node;
    uint8_t outLen = 0;
    uint8_t out[64] = {};
    uint8_t inLen = 0;
    uint8_t in[64] = {};
};

// The kinds of telemetry a node may be given (Q424), upstream's TELEM_PERM_* bits.
constexpr uint8_t kTelemetryBase = 0x01;  // the battery's voltage and the chip's temperature
constexpr uint8_t kTelemetryLocation = 0x02;  // the position, while there is a fix

// What the mesh counts for the companion's statistics (M7, Q436). The battery, the uptime, the noise floor
// and bad packets are the device's: the node never sees them.
struct Stats {
    uint32_t received = 0;  // packets handed to the node
    uint32_t sent = 0;  // packets handed to the radio
    uint32_t sentFlood = 0, sentDirect = 0, receivedFlood = 0, receivedDirect = 0;  // upstream's counts
    uint32_t txAirMs = 0, rxAirMs = 0;  // airtime, by upstream's estimate of each packet's
    int16_t lastRssi = 0;  // the last packet handed to the node
    float lastSnr = 0;
    uint16_t errors = 0;  // upstream's ERR_EVENT_* flags
    uint8_t queued = 0;  // packets waiting to go out
};

// The answer to a login (M6, Q339; any node from M7 step 2, Q462): a room server or a repeater let this
// device in, or answered no. A wrong password gets no answer at all, so no result.
struct LoginResult {
    PublicKey key;
    bool ok = false;
    uint8_t permissions = 0;  // the server's ACL permissions: the role in bits 0-1 (0 guest, 1 read-only, 3 admin)
    bool admin = false;  // the answer's is-admin byte
    uint32_t serverClock = 0;  // the server's clock in its answer; 0 from an old server's "OK"
    uint8_t firmwareLevel = 0;  // upstream's FIRMWARE_VER_LEVEL, 0 from an old server
    uint8_t nodeType = 0;  // ADV_TYPE_* of the node that answered: 2 repeater, 3 room, 4 sensor
};

// What became of a message this device sent (M5, Q311). A private one is Sent, then Delivered (its
// ACK came back) or Failed (no ACK after 3 attempts); a channel one is Sent, then Repeated if a
// repeater's copy of it is heard.
enum class SendState : uint8_t { Sent, Delivered, Failed, Repeated };
struct SendUpdate {
    uint32_t id = 0;
    SendState state = SendState::Sent;
    uint8_t attempt = 0;  // 0, 1, 2
};

// What the node tells the device about.
class Listener {
   public:
    virtual ~Listener() = default;
    virtual void onNode(const NodeRecord& node, bool isNew) = 0;  // a verified advert, not a replay
    // What the node calls for a verified advert, not a replay, in onNode's place: with its bytes (M7 step 3,
    // Q481) as upstream keeps them to share it, its route flood, without transport codes. Only for a node on the
    // list, as upstream; otherwise none (nullptr, 0). Valid during the call only: kept on the card, never in RAM.
    // By default, onNode.
    virtual void onAdvert(const NodeRecord& node, bool isNew, const uint8_t* raw, size_t len) {
        (void)raw;
        (void)len;
        onNode(node, isNew);
    }
    virtual void onChannelMessage(const ChannelMessage& message) = 0;
    virtual void onDirectMessage(const DirectMessage& message) { (void)message; }
    virtual void onSendUpdate(const SendUpdate& update) { (void)update; }
    virtual void onPathUpdated(const PublicKey& key) { (void)key; }  // a route to that node was learned (M6)
    virtual void onLogin(const LoginResult& result) { (void)result; }  // M6, Q339
    // The device keeps a password for this room (M6): its "since", kept while it is off the table, is
    // the last to go when more rooms are off it than are kept (a login to it is likely).
    virtual bool keepsPassword(const PublicKey& key) {
        (void)key;
        return false;
    }

    // M7: serving other nodes, and the companion's requests to them. Each does nothing by default.
    // A CLI reply from a node (txtType 1), or a command from one not allowed to run it (txtType 3, Q428).
    virtual void onCliMessage(const DirectMessage& message) { (void)message; }
    // A command from a node allowed kPermCli, past the replay check (Q428, Q429): the reply, sent back
    // after 600 ms as upstream does; "" sends nothing. Cut to MeshNode::kMaxCliReply bytes.
    virtual std::string onCliCommand(const NodeRecord& node, const std::string& text) {
        (void)node;
        (void)text;
        return "";
    }
    // A node asks for telemetry and may have `kinds` (kTelemetry* bits, base always among them, Q424):
    // the CayenneLPP bytes written to `out`, at most `max`; 0 sends no answer.
    virtual size_t onTelemetryRequest(const NodeRecord& node, uint8_t kinds, uint8_t* out, size_t max) {
        (void)node;
        (void)kinds;
        (void)out;
        (void)max;
        return 0;
    }
    // An answer from a node (Q426, Q434): the bytes after the tag, or for Unmatched the whole answer, tag
    // included (`tag` is then its first 4 bytes, 0 if it is shorter). Zeros may follow, up to the
    // cipher's 16-byte block, as upstream hands them to its app.
    virtual void onResponse(const PublicKey& node, uint32_t tag, ResponseKind kind, const uint8_t* data, size_t len) {
        (void)node;
        (void)tag;
        (void)kind;
        (void)data;
        (void)len;
    }
    // Channel data heard on a channel the device follows (Q433): `pathLen` upstream's encoded path length
    // if it came by flood, 0xFF if it came direct.
    virtual void onChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                               size_t len) {
        (void)channel;
        (void)snr;
        (void)pathLen;
        (void)dataType;
        (void)data;
        (void)len;
    }
    // Control data from a neighbour (zero hop, bit 7 of its first byte set, Q435): node discovery's answers.
    virtual void onControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
        (void)snr;
        (void)rssi;
        (void)payload;
        (void)len;
    }

    // M7 step 2: administering a repeater.
    virtual void onTrace(const TraceResult& trace) { (void)trace; }  // Q479
    virtual void onPathDiscovered(const DiscoveredPath& path) { (void)path; }  // Q479
    // Every packet handed to the node, as received, before it is parsed (the RX log, Q480); only while
    // MeshNode::setRawLog(true).
    virtual void onRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) {
        (void)snr;
        (void)rssi;
        (void)raw;
        (void)len;
    }

    // M7 step 3 (Q490): raw data (RAW_CUSTOM) heard direct and not seen before, for this device (its path used
    // up), its payload as sent. Upstream never passes one on, nor does the node.
    virtual void onRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
        (void)snr;
        (void)rssi;
        (void)payload;
        (void)len;
    }
};

// A node's route, as upstream keeps it (M6: the companion app's contact record).
struct Route {
    uint8_t len = 0xFF;  // upstream's encoded path length; 0xFF: none known, sent by flood
    uint8_t path[64] = {};
    uint32_t lastmod = 0;  // when it was last heard of, by upstream's clock for it
};

// The path a node's last advert came by, and when (M6: the companion app's GET_ADVERT_PATH).
struct AdvertRoute {
    uint32_t heardUtc = 0;  // by our clock, 0 when the time wasn't known
    uint8_t len = 0;  // upstream's encoded path length
    uint8_t path[64] = {};
};

struct Counters {
    uint32_t packets = 0;  // handed to the node
    uint32_t unreadable = 0;  // not a MeshCore packet upstream can parse
    uint32_t adverts = 0;  // adverts not seen before (a repeater's copy of one is the same advert)
    uint32_t verified = 0;  // of those, with a good signature
    uint32_t replays = 0;  // of those, no newer than the last from the same node: dropped (Q296)
    uint32_t channelTexts = 0;  // channel messages not seen before
    uint32_t channelRead = 0;  // of those, on a channel the device follows
    uint32_t sendsRefused = 0;  // upstream asked to transmit and the device said no
    uint32_t sent = 0;  // packets handed to the radio
    uint32_t dropped = 0;  // arrived while the queue was full
    uint32_t forged() const { return adverts - verified; }
    uint32_t undecodable() const { return channelTexts - channelRead; }
};

namespace detail {

// Upstream's chat mesh is built on references to these; they are made before it.
class HostRadio : public ::mesh::Radio {
   public:
    static constexpr size_t kQueue = 4;  // as many as the Radio Service's ring keeps for the mesh (Q313)
    explicit HostRadio(Host& host) : host_(host) {}
    struct Frame {
        uint8_t len;
        float rssi, snr;
        uint8_t data[255];
    };
    bool push(const uint8_t* data, size_t len, float rssi, float snr);
    bool pending() const { return !queue_.empty(); }
    int recvRaw(uint8_t* bytes, int sz) override;
    uint32_t getEstAirtimeFor(int len) override { return host_.airtimeFor(static_cast<size_t>(len)); }
    float packetScore(float, int) override { return 1; }
    bool startSendRaw(const uint8_t* bytes, int len) override {
        bool ok = host_.send(bytes, static_cast<size_t>(len));
        ++(ok ? sent : refused);
        return ok;
    }
    bool isSendComplete() override { return host_.sendDone(); }
    void onSendFinished() override {}
    bool isInRecvMode() const override { return true; }
    float getLastRSSI() const override { return lastRssi_; }
    float getLastSNR() const override { return lastSnr_; }
    uint32_t refused = 0, sent = 0;

   private:
    Host& host_;
    std::deque<Frame> queue_;
    float lastRssi_ = 0, lastSnr_ = 0;
};

class HostClock : public ::mesh::MillisecondClock {
   public:
    explicit HostClock(Host& host) : host_(host) {}
    unsigned long getMillis() override { return host_.millis(); }

   private:
    Host& host_;
};

// Upstream orders its contacts by this clock to drop the least recently heard: the real time when
// known, otherwise seconds since start.
class HostRtc : public ::mesh::RTCClock {
   public:
    explicit HostRtc(Host& host) : host_(host) {}
    uint32_t getCurrentTime() override {
        uint32_t t = host_.utc();
        return t ? t : host_.millis() / 1000;
    }
    void setCurrentTime(uint32_t) override {}  // the device's clock is the Clock Service's

   private:
    Host& host_;
};

class HostRng : public ::mesh::RNG {
   public:
    explicit HostRng(Host& host) : host_(host) {}
    void random(uint8_t* dest, size_t sz) override { host_.random(dest, sz); }

   private:
    Host& host_;
};

struct Parts {
    explicit Parts(Host& host) : radio(host), clock(host), rtc(host), rng(host), pool(kPool) {}
    static constexpr int kPool = 4;  // packets upstream holds at once: nothing waits to be relayed (Q313)
    HostRadio radio;
    HostClock clock;
    HostRtc rtc;
    HostRng rng;
    SimpleMeshTables tables;
    StaticPoolPacketManager pool;
};

}  // namespace detail

// What this device decided about a Node, as against what its advert said: kept on the list when it's
// full (Q336), a room's "since" (Q342), and what it may ask of this device (M7, Q422). They ride on its
// line in nodes.log (mergeNodeLines), so a record made from an advert alone must not carry them away.
// One rule brings two records of a Node together: "since" only grows, the larger kept; the favourite and
// the permissions are the known ones, unless chosen on purpose since (setFavourite, setPermissions).
struct OwnMarks {
    bool favourite = false;
    uint32_t since = 0;
    uint8_t permissions = 0;
};
OwnMarks mergeOwnMarks(OwnMarks now, OwnMarks known, bool favouriteChosen, bool permissionsChosen = false);

// A MeshCore chat node that only listens (M4): upstream's BaseChatMesh, given packets the Radio
// Service received on the mesh's settings. It checks adverts' signatures and drops replays, keeps
// the nodes it hears (MAX_CONTACTS, the least recently heard dropped first, Q297, Q313), and reads the
// channels it follows (Q298). It transmits only through Host::send, which says when it may (M5). It
// answers the nodes its owner allows, and asks other nodes for the companion app (M7).
class MeshNode : private detail::Parts, public BaseChatMesh {
   public:
    MeshNode(Host& host, Listener& listener);

    // `identity`: the device's own (M5, Q306); none: one made for this start and never sent (M4).
    void begin(const ::mesh::LocalIdentity* identity = nullptr);
    const ::mesh::LocalIdentity& identity() const { return self_id; }
    void setChannels(const std::vector<ChannelSpec>& channels);
    const std::vector<ChannelSpec>& channels() const { return channels_; }

    // A packet as received; false when the queue is full (the main loop fell behind).
    bool receive(const uint8_t* data, size_t len, float rssi, float snr);
    void loop();  // reads everything queued

    // This device's advert (M5, Q309), signed with its key, carrying `name` and, when given, a
    // position: zero-hop (direct neighbours only) or flood (every repeater passes it on). Queued;
    // it goes out in loop(), if the device's send() takes it. False if no packet could be made.
    bool advertise(bool flood, const std::string& name, bool hasPosition = false, double lat = 0, double lon = 0);

    // Sending (M5, Q310, Q311). The id names the message in onSendUpdate; 0 when it can't go, with why.
    // A channel message goes out flood, as "name: text"; a private one to a chat node heard
    // advertising, direct when its route is known, flood otherwise, one at a time: up to 3 attempts,
    // the route forgotten after a direct one fails.
    static constexpr size_t kMaxText = MAX_TEXT_LEN;  // 160 bytes, upstream's limit
    static constexpr uint8_t kAttempts = 3;
    uint32_t sendChannel(uint8_t channel, const std::string& name, const std::string& text, std::string* why = nullptr);
    uint32_t sendDirect(const PublicKey& key, const std::string& text, std::string* why = nullptr);
    size_t directQueued() const { return dms_.size(); }
    // The mesh is stopping (M5, Q311): each private message waiting or in flight is Failed, with an
    // update, so none stays "sending"; the node is destroyed next and the next one's ids start at 1.
    void stop();

    // From the card at start: no event. A node heard already (the card is read while the node runs) gets
    // the card's own marks by mergeOwnMarks, with a node event when they changed it, so they are saved.
    void restore(const NodeRecord& node);
    // A room's "since" from the card, for a room not among the Nodes restored at start (the table holds
    // MAX_CONTACTS): kept as one overwritten, so its next advert brings it back. One on the list already
    // (heard before the card was read) gets it now by mergeOwnMarks, with a node event when it grew. At
    // most NodePasswords::kMaxNodes are kept, the first given: false when it isn't (full, or since 0).
    // One overwritten later pushes out the oldest kept without a password (Listener::keepsPassword); when
    // all 12 have one, the oldest goes for a room with a password, and one without isn't kept.
    bool keepSince(const PublicKey& key, uint32_t since);
    bool route(const PublicKey& key, Route& out);  // false: not a node in the list
    // Logs in to a room server (M6, Q339), a repeater or a sensor (M7 step 2, Q462): a room's posts newer
    // than the last one received come after a yes (onLogin). The password is sent, at most 15 bytes of it,
    // never kept here. False on refusal, with `why`: not a node in the list, a chat node, or no real time
    // yet for a repeater or sensor (Q465: it would drop the login as a replay).
    bool login(const PublicKey& key, const std::string& password, std::string* why = nullptr);
    bool node(const PublicKey& key, NodeRecord& out) const;  // as nodes() gives it; false: not in the list
    // The node whose key starts with `len` bytes of `prefix` (upstream's match, the first found); false if none.
    bool nodeByPrefix(const uint8_t* prefix, size_t len, NodeRecord& out) const;
    // The list one place at a time, in upstream's table order, without copying it (the companion app's
    // contacts): places 0 to nodeSlots() - 1, nodeAt() false for an empty one; nodeCount() of them are nodes.
    size_t nodeSlots() const;
    bool nodeAt(size_t slot, NodeRecord& out) const;
    size_t nodeCount() const;
    // The last advert's path of the node whose key starts with these 7 bytes (upstream's match); false if no
    // advert of it was heard since the start.
    bool advertRoute(const uint8_t prefix[7], AdvertRoute& out);
    bool forget(const PublicKey& key);  // off the list until its next advert (M6, Q326)
    bool forgetRoute(const PublicKey& key);  // the next message to it floods
    // Kept on the list when it's full, or not (Q336): a node event follows, so it is saved. False: not a node.
    bool setFavourite(const PublicKey& key, bool on);
    // What the node may ask of this device (M7, Q422): the kPermissions bits of `permissions`, the
    // favourite left as it is. A node event follows, so it is saved. False: not a node in the list.
    bool setPermissions(const PublicKey& key, uint8_t permissions);
    std::vector<NodeRecord> nodes() const;  // most recently heard first
    Counters counters() const;
    Stats stats() const;  // M7, Q436

    // Serving others, and the companion's requests to them (M7). Each goes out through Host::send, as
    // every packet does; false when it can't go, with why. A command or a request (not an anonymous one) to
    // a repeater or a sensor is refused without real time, "no real time yet" (M7 step 2, Q465).
    static constexpr size_t kMaxCliReply = 162;  // what one packet carries after its 5-byte header
    static constexpr size_t kMaxRequest = 163;  // a request's bytes after its tag, in one packet
    static constexpr size_t kMaxAnonRequest = 132;  // the same, beside the sender's key
    static constexpr size_t kMaxChannelData = MAX_GROUP_DATA_LENGTH;  // 165
    static constexpr size_t kMaxTelemetry = 64;  // what the device gives (19 bytes), with room by any path
    // A remote command to a node in the list (Q427): txtType 3 a CLI command, 1 CLI data (what a
    // repeater takes). Stamped with this device's clock, as upstream does; no ACK is expected.
    bool sendCli(const PublicKey& key, uint8_t txtType, const std::string& text, Sent& out, std::string* why = nullptr);
    // Requests to a node in the list (Q426): its telemetry, everything it may give; or the bytes of any
    // request (a repeater's status, neighbours, owner). The answer comes by Listener::onResponse.
    bool requestTelemetry(const PublicKey& key, Sent& out, std::string* why = nullptr);
    bool binaryRequest(const PublicKey& key, const uint8_t* data, size_t len, Sent& out, std::string* why = nullptr);
    // An anonymous request (Q434), to a node in the list or not: one not in it is kept in one of upstream's
    // 8 transient slots (the oldest taken again), never on the list or the card, and asked zero hop.
    bool anonRequest(const PublicKey& key, const uint8_t* data, size_t len, Sent& out, std::string* why = nullptr);
    // Data on a channel of the list (Q433): by flood (pathLen 0xFF) or direct by `path` (upstream's
    // encoded pathLen: its bytes are read from `path`). dataType 0 is reserved.
    bool sendChannelData(uint8_t channel, uint8_t pathLen, const uint8_t* path, uint16_t dataType, const uint8_t* data,
                         size_t len, std::string* why = nullptr);
    // Control data to the neighbours, zero hop (Q435): bit 7 of its first byte set, as upstream's discovery.
    bool sendControl(const uint8_t* payload, size_t len, std::string* why = nullptr);

    // M7 step 2: administering a repeater. Each refused without real time to a repeater or sensor (Q465).
    // A repeater's or room's status (Q478): request type 01, its answer by onResponse(kind Status).
    bool requestStatus(const PublicKey& key, Sent& out, std::string* why = nullptr);
    // A trace (Q479): `hashes` the repeaters to go through, out and back, each 1 << (flags & 3) bytes, at
    // most 64 bytes of them (upstream takes more, which TraceResult couldn't hold back); sent direct with an
    // empty path. Its end comes by onTrace, with `tag`.
    bool sendTrace(uint32_t tag, uint32_t authCode, uint8_t flags, const uint8_t* hashes, size_t len, Sent& out,
                   std::string* why = nullptr);
    // A path discovery (Q479): upstream's forced-flood telemetry request, base only; its path out and back
    // come by onPathDiscovered, never stored as the node's route, and no path is sent back for it. One at a
    // time: a second forgets the first.
    bool discoverPath(const PublicKey& key, Sent& out, std::string* why = nullptr);
    // The RX log (Q480): every packet heard to Listener::onRawPacket, while on.
    void setRawLog(bool on) { rawLog_ = on; }

    // M7 step 3. Q481, adverts as bytes, as upstream's companion exports, shares and imports a contact:
    // This device's own advert, fresh and signed (createSelfAdvert), its route flood and its path empty, written
    // raw as it would go out (Packet::writeTo). Nothing is sent. False if no packet could be made.
    bool exportSelf(const std::string& name, bool hasPosition, double lat, double lon, std::vector<uint8_t>& raw,
                    std::string* why = nullptr);
    // An advert as received, sent again zero hop with transport codes {0, 0} ("send this nowhere"), so that
    // repeaters don't pass it on (upstream's shareContactZeroHop). It must be an advert that parses.
    bool shareAdvert(const uint8_t* raw, size_t len, std::string* why = nullptr);
    // An advert as received or exported, handled at the next loop() as if heard by flood (upstream's
    // importContact): its signature checked, then on the list by its rules (Q326), replays dropped, with an
    // onAdvert as any advert's, its RSSI and SNR 0 (nothing was heard). Nothing goes on air. Refused only when
    // it isn't an advert that parses; a forged one is taken here and dropped there, as upstream.
    bool importAdvert(const uint8_t* raw, size_t len, std::string* why = nullptr);
    // Q490. Raw data (upstream's CMD_SEND_RAW_DATA): `payload` unencrypted in a RAW_CUSTOM packet, direct by
    // `path` (upstream's encoded pathLen, its bytes read from `path`; zero hop with 0), 4 to 184 bytes. A flood
    // (0xFF) is refused, as upstream.
    bool sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len, std::string* why = nullptr);
    // A whole packet as it goes on air (upstream's CMD_SEND_RAW_PACKET): sent as it is, only if it parses
    // (Dispatcher::tryParsePacket: version 1, a path that fits, at most 184 bytes of payload).
    bool sendRawPacket(const uint8_t* raw, size_t len, std::string* why = nullptr);
    // Upstream's path hash mode: every flood this device starts asks repeaters for (mode + 1)-byte hashes in
    // its path. 0 (upstream's default) to 2; anything else is taken as 0.
    void setPathHashMode(uint8_t mode) { pathHashMode_ = mode <= 2 ? mode : 0; }
    uint8_t pathHashMode() const { return pathHashMode_; }

   protected:
    // Mesh and BaseChatMesh
    ::mesh::DispatcherAction onRecvPacket(::mesh::Packet* pkt) override;
    void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;  // the RX log (Q480)
    void onTraceRecv(::mesh::Packet* packet, uint32_t tag, uint32_t auth_code, uint8_t flags, const uint8_t* path_snrs,
                     const uint8_t* path_hashes, uint8_t path_len) override;  // Q479
    bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path,
                           uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
    int calcRxDelay(float, uint32_t) const override { return 0; }  // read at once: nothing is relayed
    // MeshCore's own pacing, from the cap (M5, Q305): it waits so as to send at most 10% of the time,
    // and the Radio Service's hard cap is never what stops it.
    float getAirtimeBudgetFactor() const override { return lora::airtimeFactor(); }
    void onAdvertRecv(::mesh::Packet* packet, const ::mesh::Identity& id, uint32_t timestamp,
                      const uint8_t* app_data, size_t app_data_len) override;
    bool shouldOverwriteWhenFull() const override { return true; }
    void onContactOverwrite(const uint8_t* pub_key) override;
    void onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
    ContactInfo* processAck(const uint8_t* data) override;
    void onContactPathUpdated(const ContactInfo& contact) override {
        if (contact.type != ADV_TYPE_NONE)  // a transient slot's isn't a node's (Q434)
            listener_.onPathUpdated(PublicKey::fromBytes(contact.id.pub_key));
    }
    void onMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) override;
    void onCommandDataRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) override;
    void onCLICommandRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text,
                          char* reply) override;
    void onSignedMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const uint8_t* author,
                             const char* text) override;
    uint32_t calcFloodTimeoutMillisFor(uint32_t airtime) const override { return 500 + 16 * airtime; }
    uint32_t calcDirectTimeoutMillisFor(uint32_t airtime, uint8_t hops) const override {
        return 500 + (6 * airtime + 250) * (hops + 1);
    }
    // Upstream's one timer, which its CLI send sets too: a private message keeps its own (dmDeadline_).
    void onSendTimeout() override {}
    void onChannelMessageRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint32_t timestamp,
                              const char* text) override;
    void onChannelDataRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint16_t dataType,
                           const uint8_t* data, size_t len) override;
    void onControlDataRecv(::mesh::Packet* pkt) override;
    void onRawDataRecv(::mesh::Packet* pkt) override;  // Q490
    // Upstream keeps each listed node's advert here (onAdvertRecv); the node only points at it until onAdvert
    // has written it (Q481): nothing more in RAM. Upstream's getBlobByKey stays empty: the card has them.
    bool putBlobByKey(const uint8_t key[], int keyLen, const uint8_t src[], int len) override;
    // Every flood this device starts, with the path hash mode's hashes (Q490), as upstream's companion.
    void sendFloodScoped(const ContactInfo& recipient, ::mesh::Packet* pkt, uint32_t delayMillis) override;
    void sendFloodScoped(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint32_t delayMillis) override;
    uint8_t onContactRequest(const ContactInfo& from, uint32_t timestamp, const uint8_t* data, uint8_t len,
                             uint8_t* reply) override;
    void onContactResponse(const ContactInfo& from, const uint8_t* data, uint8_t len) override;

   private:
    struct Heard {  // what upstream's contacts don't keep
        uint8_t key[4];
        uint32_t heardUtc;
        int16_t rssi;
        float snr;
        uint8_t hops;
        uint8_t advertPathLen = 0;  // upstream's encoding, as advertPath holds it
        std::vector<uint8_t> advertPath;  // its bytes; empty until an advert is heard (not restored from the card)
        bool advertHeard = false;
        bool favouriteChosen = false;  // setFavourite since the start: the card's mark gives way to it
        bool permissionsChosen = false;  // setPermissions, the same
    };
    Heard* heardOf(const uint8_t* key);
    NodeRecord recordOf(const ContactInfo& c) const;
    // A node in the list, never a transient slot (upstream looks there first): by its key, or `len` bytes of it.
    ContactInfo* listed(const uint8_t* key, size_t len = PUB_KEY_SIZE);
    DirectMessage messageOf(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) const;
    bool sent(int result, uint32_t tag, uint32_t timeout, Sent& out, std::string* why);
    bool request(const PublicKey& key, ResponseKind kind, const uint8_t* data, size_t len, Sent& out, std::string* why);
    // Q465: a repeater or a sensor drops what is stamped with an older time than the last it saw from this
    // device, and without real time this device's clock is seconds since start: refused until it is real.
    bool replayRisk(const ContactInfo& c) const;
    void expect(uint32_t tag, ResponseKind kind);

    // Private messages waiting or in flight, the front one in flight. processAck() only notes that its
    // ACK came, and loop() sends the next attempt or message afterwards. The time an ACK may take is
    // kept here (dmDeadline_): upstream's one timer is set again by every CLI send.
    struct PendingDm {
        uint32_t id;
        PublicKey key;
        std::string text;
        uint32_t timestamp;
        uint8_t attempt;
    };
    void pumpDirect();
    void finishFront(SendState state);
    std::deque<PendingDm> dms_;
    bool inFlight_ = false, acked_ = false;
    uint32_t expectedAck_ = 0;
    unsigned long dmDeadline_ = 0;  // when the front message's ACK is late
    // Requests waiting for their answers, by tag (M7): the oldest forgotten past 8; one answered later
    // comes as Unmatched, as upstream's, which waits for one at a time.
    struct PendingRequest {
        uint32_t tag;
        ResponseKind kind;
    };
    std::deque<PendingRequest> requests_;
    // The last command run for each node allowed them, since the start (Q429): only a newer one runs.
    struct LastCommand {
        PublicKey key;
        uint32_t timestamp;
    };
    std::vector<LastCommand> lastCommands_;
    // The last channel messages sent, by packet hash: a repeater's copy of one says it was relayed.
    struct OwnPost {
        uint32_t id;
        uint8_t hash[MAX_HASH_SIZE];
        bool repeated;
    };
    std::deque<OwnPost> posts_;
    // Private messages read lately, by sender and timestamp: a retry (its ACK was lost) is the same
    // message, and is shown once. Upstream answers each with an ACK anyway.
    struct Seen {
        uint8_t key[4];
        uint32_t timestamp;
    };
    std::deque<Seen> seenDms_;
    bool seen(const uint8_t* key, uint32_t timestamp);  // a retry of a message already handed over
    uint8_t pendingLogin_[4] = {};  // the node a login went to, until it answers
    bool rawLog_ = false;  // the RX log is on (M7 step 2, Q480)
    bool loginPending_ = false;
    // The path discovery waiting for its answer (Q479), one at a time as upstream's: a later one replaces it.
    uint32_t discoveryTag_ = 0;
    bool discoveryPending_ = false;
    uint32_t nextId_ = 1;
    // The "since" of rooms overwritten when the list was full (upstream gives one heard again 0): given
    // back when it is heard again. NodePasswords::kMaxNodes, by the key's first 4 bytes: when one more
    // comes, the oldest without a password goes (Listener::keepsPassword); if all have one, the oldest
    // for a room with one too, and a room without isn't kept.
    struct KeptSince {
        uint8_t key[4];
        uint32_t since;
        bool password;
    };
    KeptSince keptSince_[NodePasswords::kMaxNodes] = {};
    uint8_t keptSinceCount_ = 0;

    Host& host_;
    Listener& listener_;
    std::vector<ChannelSpec> channels_;
    std::vector<Heard> heard_;
    Counters counters_;
    // The advert being read: set in onAdvertRecv for onDiscoveredContact.
    bool advertIsNew_ = false;
    uint8_t advertHops_ = 0;
    bool advertImported_ = false;  // looped back by importAdvert, not heard (Q481)
    const uint8_t* advertRaw_ = nullptr;  // upstream's copy of it (putBlobByKey), while it is read
    uint8_t advertRawLen_ = 0;
    // The advert importAdvert handed upstream, until the next loop() has looped it back: told from one heard by
    // its key's first bytes and its timestamp.
    bool importPending_ = false;
    uint8_t importKey_[4] = {};
    uint32_t importTimestamp_ = 0;
    uint8_t pathHashMode_ = 0;  // Q490
    void floodOwn(::mesh::Packet* pkt, uint32_t delayMillis = 0);  // sendFlood with the path hash mode
};

}  // namespace roro::mesh
