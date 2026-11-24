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
#include "mesh_rooms.h"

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
    std::string text;
};

// The answer to a login (M6, Q339): a room server let this device in, or not.
struct LoginResult {
    PublicKey key;
    bool ok = false;
    uint8_t permissions = 0;  // the server's: admin and the like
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
// full (Q336), and a room's "since" (Q342). Both ride on its line in nodes.log (mergeNodeLines), so
// a record made from an advert alone must not carry them away. One rule brings two records of a Node
// together: "since" only grows, the larger kept; the favourite is the known one's, unless it was chosen
// on purpose since (setFavourite).
struct OwnMarks {
    bool favourite = false;
    uint32_t since = 0;
};
OwnMarks mergeOwnMarks(OwnMarks now, OwnMarks known, bool favouriteChosen);

// A MeshCore chat node that only listens (M4): upstream's BaseChatMesh, given packets the Radio
// Service received on the mesh's settings. It checks adverts' signatures and drops replays, keeps
// the nodes it hears (MAX_CONTACTS, the least recently heard dropped first, Q297, Q313), and reads the
// channels it follows (Q298). It transmits only through Host::send, which says when it may (M5).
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
    // most RoomPasswords::kMaxRooms are kept, the first given: false when it isn't (full, or since 0).
    // One overwritten later pushes out the oldest kept without a password (Listener::keepsPassword); when
    // all 12 have one, the oldest goes for a room with a password, and one without isn't kept.
    bool keepSince(const PublicKey& key, uint32_t since);
    bool route(const PublicKey& key, Route& out);  // false: not a node in the list
    // Logs in to a room server (M6, Q339): its posts newer than the last one received come after a yes
    // (onLogin). The password is sent, at most 15 bytes of it, never kept here. 0 on refusal, with `why`.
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
    std::vector<NodeRecord> nodes() const;  // most recently heard first
    Counters counters() const;

   protected:
    // Mesh and BaseChatMesh
    ::mesh::DispatcherAction onRecvPacket(::mesh::Packet* pkt) override;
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
        listener_.onPathUpdated(PublicKey::fromBytes(contact.id.pub_key));
    }
    void onMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) override;
    void onCommandDataRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const char*) override {}
    void onCLICommandRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const char*, char*) override {}
    void onSignedMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const uint8_t* author,
                             const char* text) override;
    uint32_t calcFloodTimeoutMillisFor(uint32_t airtime) const override { return 500 + 16 * airtime; }
    uint32_t calcDirectTimeoutMillisFor(uint32_t airtime, uint8_t hops) const override {
        return 500 + (6 * airtime + 250) * (hops + 1);
    }
    void onSendTimeout() override;
    void onChannelMessageRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint32_t timestamp,
                              const char* text) override;
    uint8_t onContactRequest(const ContactInfo&, uint32_t, const uint8_t*, uint8_t, uint8_t*) override { return 0; }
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
    };
    Heard* heardOf(const uint8_t* key);
    NodeRecord recordOf(const ContactInfo& c) const;

    // Private messages waiting or in flight, the front one in flight. Upstream has one timer, which
    // it clears after calling processAck() and onSendTimeout(): those only note what happened, and
    // loop() sends the next attempt or message afterwards.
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
    bool inFlight_ = false, acked_ = false, timedOut_ = false;
    uint32_t expectedAck_ = 0;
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
    uint8_t pendingLogin_[4] = {};  // the room a login went to, until it answers
    bool loginPending_ = false;
    uint32_t nextId_ = 1;
    // The "since" of rooms overwritten when the list was full (upstream gives one heard again 0): given
    // back when it is heard again. RoomPasswords::kMaxRooms, by the key's first 4 bytes: when one more
    // comes, the oldest without a password goes (Listener::keepsPassword); if all have one, the oldest
    // for a room with one too, and a room without isn't kept.
    struct KeptSince {
        uint8_t key[4];
        uint32_t since;
        bool password;
    };
    KeptSince keptSince_[RoomPasswords::kMaxRooms] = {};
    uint8_t keptSinceCount_ = 0;

    Host& host_;
    Listener& listener_;
    std::vector<ChannelSpec> channels_;
    std::vector<Heard> heard_;
    Counters counters_;
    // The advert being read: set in onAdvertRecv for onDiscoveredContact.
    bool advertIsNew_ = false;
    uint8_t advertHops_ = 0;
};

}  // namespace roro::mesh
