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

namespace roro::mesh {

// What the node needs from the device: time and randomness.
class Host {
   public:
    virtual ~Host() = default;
    virtual uint32_t millis() = 0;
    virtual uint32_t utc() = 0;  // seconds since 1970, or 0 while the time isn't known
    virtual void random(uint8_t* out, size_t len) = 0;
};

// What the node tells the device about.
class Listener {
   public:
    virtual ~Listener() = default;
    virtual void onNode(const NodeRecord& node, bool isNew) = 0;  // a verified advert, not a replay
    virtual void onChannelMessage(const ChannelMessage& message) = 0;
};

struct Counters {
    uint32_t packets = 0;  // handed to the node
    uint32_t unreadable = 0;  // not a MeshCore packet upstream can parse
    uint32_t adverts = 0;  // adverts not seen before (a repeater's copy of one is the same advert)
    uint32_t verified = 0;  // of those, with a good signature
    uint32_t replays = 0;  // of those, no newer than the last from the same node: dropped (Q296)
    uint32_t channelTexts = 0;  // channel messages not seen before
    uint32_t channelRead = 0;  // of those, on a channel the device follows
    uint32_t sendsRefused = 0;  // upstream asked to transmit: M4 never does (Q94)
    uint32_t dropped = 0;  // arrived while the queue was full
    uint32_t forged() const { return adverts - verified; }
    uint32_t undecodable() const { return channelTexts - channelRead; }
};

namespace detail {

// Upstream's chat mesh is built on references to these; they are made before it.
class ReceiveOnlyRadio : public ::mesh::Radio {
   public:
    static constexpr size_t kQueue = 4;  // as many as the Radio Service's ring keeps for the mesh (Q313)
    struct Frame {
        uint8_t len;
        float rssi, snr;
        uint8_t data[255];
    };
    bool push(const uint8_t* data, size_t len, float rssi, float snr);
    bool pending() const { return !queue_.empty(); }
    int recvRaw(uint8_t* bytes, int sz) override;
    uint32_t getEstAirtimeFor(int) override { return 0; }  // nothing is sent, and receive delays are off
    float packetScore(float, int) override { return 1; }
    bool startSendRaw(const uint8_t*, int) override {
        ++refused;
        return false;
    }
    bool isSendComplete() override { return true; }
    void onSendFinished() override {}
    bool isInRecvMode() const override { return true; }
    float getLastRSSI() const override { return lastRssi_; }
    float getLastSNR() const override { return lastSnr_; }
    uint32_t refused = 0;

   private:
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
    explicit Parts(Host& host) : clock(host), rtc(host), rng(host), pool(kPool) {}
    static constexpr int kPool = 4;  // packets upstream holds at once: nothing waits to be relayed (Q313)
    ReceiveOnlyRadio radio;
    HostClock clock;
    HostRtc rtc;
    HostRng rng;
    SimpleMeshTables tables;
    StaticPoolPacketManager pool;
};

}  // namespace detail

// A MeshCore chat node that only listens (M4): upstream's BaseChatMesh, given packets the Radio
// Service received on the mesh's settings. It checks adverts' signatures and drops replays, keeps
// the nodes it hears (MAX_CONTACTS, the least recently heard dropped first, Q297, Q313), and reads the
// channels it follows (Q298). It never transmits: its identity is made at start and never sent.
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

    void restore(const NodeRecord& node);  // from the card at start: no event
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
    ContactInfo* processAck(const uint8_t*) override { return nullptr; }
    void onContactPathUpdated(const ContactInfo&) override {}
    void onMessageRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const char*) override {}
    void onCommandDataRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const char*) override {}
    void onCLICommandRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const char*, char*) override {}
    void onSignedMessageRecv(const ContactInfo&, ::mesh::Packet*, uint32_t, const uint8_t*, const char*) override {}
    uint32_t calcFloodTimeoutMillisFor(uint32_t airtime) const override { return 500 + 16 * airtime; }
    uint32_t calcDirectTimeoutMillisFor(uint32_t airtime, uint8_t hops) const override {
        return 500 + (6 * airtime + 250) * (hops + 1);
    }
    void onSendTimeout() override {}
    void onChannelMessageRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint32_t timestamp,
                              const char* text) override;
    uint8_t onContactRequest(const ContactInfo&, uint32_t, const uint8_t*, uint8_t, uint8_t*) override { return 0; }
    void onContactResponse(const ContactInfo&, const uint8_t*, uint8_t) override {}

   private:
    struct Heard {  // what upstream's contacts don't keep
        uint8_t key[4];
        uint32_t heardUtc;
        int16_t rssi;
        float snr;
        uint8_t hops;
    };
    Heard* heardOf(const uint8_t* key);
    NodeRecord recordOf(const ContactInfo& c) const;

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
