#pragma once

#include "mesh_tables.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "meshcore_key.h"

// MeshCore's companion protocol (M6, Q321): what the official MeshCore app sends a companion radio, and
// what it expects back, as upstream's companion firmware speaks it at our pin (lib/companion/PROTOCOL.md).
// Ours, written from that specification, on the device's own node (Q320): the app's contacts are the
// node list, its channels the device's, its messages the device's. One frame in is one BLE write, one
// frame out one notification; no transport here, so all of it runs on the host.
namespace roro::companion {

using meshcore::PublicKey;

constexpr size_t kMaxFrame = 176;  // upstream's MAX_FRAME_SIZE: longer writes are dropped, longer replies never made
constexpr size_t kQueue = 16;  // messages waiting for the phone (Q327)
constexpr size_t kMaxChannels = MAX_GROUP_CHANNELS;  // Public and 7 more, as the device follows them (mesh_tables.h)
constexpr size_t kMaxContacts = MAX_CONTACTS;  // the node list (Q326)
constexpr size_t kMaxText = 160;  // upstream's MAX_TEXT_LEN
constexpr uint8_t kFirmwareVerCode = 10;  // the protocol version we answer with: DEVICE_INFO's fields up to v10

enum Cmd : uint8_t {
    kAppStart = 1,
    kSendTxtMsg = 2,
    kSendChannelTxtMsg = 3,
    kGetContacts = 4,
    kGetDeviceTime = 5,
    kSetDeviceTime = 6,
    kSendSelfAdvert = 7,
    kSetAdvertName = 8,
    kAddUpdateContact = 9,
    kSyncNextMessage = 10,
    kResetPath = 13,
    kSetAdvertLatLon = 14,
    kRemoveContact = 15,
    kGetBattAndStorage = 20,
    kDeviceQuery = 22,
    kExportPrivateKey = 23,
    kImportPrivateKey = 24,
    kSendLogin = 26,
    kHasConnection = 28,
    kLogout = 29,
    kGetContactByKey = 30,
    kGetChannel = 31,
    kSetChannel = 32,
    kGetAdvertPath = 42,
};

enum Resp : uint8_t {
    kOk = 0,
    kErr = 1,
    kContactsStart = 2,
    kContact = 3,
    kEndOfContacts = 4,
    kSelfInfo = 5,
    kSent = 6,
    kContactMsgRecv = 7,
    kChannelMsgRecv = 8,
    kCurrTime = 9,
    kNoMoreMessages = 10,
    kBattAndStorage = 12,
    kDeviceInfo = 13,
    kContactMsgRecvV3 = 16,
    kChannelMsgRecvV3 = 17,
    kChannelInfo = 18,
    kAdvertPath = 22,
};

enum Push : uint8_t {
    kPushAdvert = 0x80,
    kPushPathUpdated = 0x81,
    kPushSendConfirmed = 0x82,
    kPushMsgWaiting = 0x83,
    kPushLoginSuccess = 0x85,
    kPushLoginFail = 0x86,
};

// Byte 1 of an error reply.
enum class Err : uint8_t { None = 0, Unsupported = 1, NotFound = 2, TableFull = 3, BadState = 4, FileIo = 5, IllegalArg = 6 };

constexpr uint8_t kPathUnknown = 0xFF;  // no route: sent by flood

// A node, as the app sees it: its record in the node list (M4, Q297).
struct Contact {
    PublicKey key;
    std::string name;
    uint8_t type = 1;  // ADV_TYPE_*: 1 chat, 2 repeater, 3 room server, 4 sensor
    uint8_t flags = 0;
    uint8_t pathLen = kPathUnknown;  // upstream's encoded path length, or kPathUnknown
    uint8_t path[64] = {};
    uint32_t advertTimestamp = 0;  // by the node's clock
    int32_t lat = 0, lon = 0;  // degrees x 1e6, 0 when it sent none
    uint32_t lastmod = 0;  // when we last heard of it, by our clock: what GET_CONTACTS filters on
};

// The path a node's last advert came by, and when we heard it (GET_ADVERT_PATH).
struct AdvertPath {
    uint32_t heardUtc = 0;  // by our clock, 0 when the time wasn't known
    uint8_t pathLen = 0;  // upstream's encoded path length: hash count, and hash size in the top 2 bits
    uint8_t path[64] = {};
};

struct Self {
    std::string name;  // at most 31 bytes go out
    PublicKey key;
    bool sharesPosition = false;  // the position in its adverts (Settings, Mesh position)
    int32_t lat = 0, lon = 0;  // as its adverts carry it (rounded or exact), when shared
    int8_t txPowerDbm = 22;
    uint8_t maxTxPowerDbm = 22;
    uint32_t freqKhz = 0, bwHz = 0;
    uint8_t sf = 0, cr = 0;
};

struct About {
    std::string version;  // ours, at most 19 bytes go out
    std::string buildDate;  // at most 11
    std::string board;  // at most 39
};

struct ChannelSlot {
    std::string name;  // "" for a slot not in use
    uint8_t secret[16] = {};
};

// A private message from the app (CMD_SEND_TXT_MSG), once the device took it.
struct Sending {
    uint32_t id = 0;  // the device's name for it, in delivered()
    bool flood = false;  // no route known: sent to every repeater
    uint32_t timeoutMs = 0;  // how long the app should wait for delivered() before it gives up
};

// What the protocol needs from the device. Every refusal is the device's: the protocol only answers.
class Device {
   public:
    virtual ~Device() = default;
    virtual Self self() = 0;
    virtual About about() = 0;
    // The node list, one record at a time (re-check of 2026-11-19, item 10): copied whole, three times over, it
    // was the largest allocation made when the app connects, when the heap is lowest (ADR 0012). Its places
    // are walked 0 to contactSlots() - 1; contactAt() is false for an empty one.
    virtual size_t contactCount() = 0;
    virtual size_t contactSlots() = 0;
    virtual bool contactAt(size_t slot, Contact& out) = 0;
    virtual bool contactByKey(const PublicKey& key, Contact& out) = 0;
    virtual Err removeContact(const PublicKey& key) = 0;  // until its next advert (Q326)
    // The last advert's path of the node whose key starts with these 7 bytes; false if none was heard.
    virtual bool advertPath(const uint8_t prefix[7], AdvertPath& out) = 0;
    virtual Err setFavourite(const PublicKey& key, bool on) = 0;  // a node's, kept on the list when it's full (Q336)
    // Rooms (M6, Q339): a login on its way (its answer comes by loginResult()), whether one let us in,
    // and forgetting that it did.
    virtual Err login(const PublicKey& key, const std::string& password, Sending& out) = 0;
    virtual bool loggedIn(const PublicKey& key) = 0;
    virtual void logout(const PublicKey& key) = 0;
    virtual Err resetPath(const PublicKey& key) = 0;
    virtual ChannelSlot channel(size_t index) = 0;  // index < kMaxChannels; an unused one has no name
    virtual Err setChannel(size_t index, const ChannelSlot& slot) = 0;  // no name: the channel is left
    // A private message to the contact whose key starts with `prefix`, from the app's clock `timestamp`.
    virtual Err sendDirect(const uint8_t prefix[6], uint32_t timestamp, const std::string& text, Sending& out) = 0;
    virtual Err sendChannel(size_t index, const std::string& text) = 0;
    virtual Err advertise(bool flood) = 0;
    virtual uint32_t utc() = 0;  // 0 while the time isn't known
    virtual Err setTime(uint32_t utc) = 0;  // the phone's clock (Q325)
    virtual uint16_t batteryMv() = 0;
    virtual void storageKb(uint32_t& used, uint32_t& total) = 0;
};

// Where frames go: one call is one notification.
class Sink {
   public:
    virtual ~Sink() = default;
    virtual void send(const uint8_t* frame, size_t len) = 0;
};

// A message the device received, to be offered to the app.
struct Received {
    bool channel = false;
    uint8_t channelIndex = 0;  // channel ones
    uint8_t senderPrefix[6] = {};  // private ones: the first 6 bytes of the sender's key
    uint8_t pathLen = kPathUnknown;  // came by flood: the hops it took; direct: kPathUnknown
    uint32_t timestamp = 0;  // by the sender's clock
    float snr = 0;
    // A room's post (Q339): the sender is the room, `author` the first 4 bytes of who wrote it; the app
    // gets it as signed (txt_type 2), the author before the text.
    bool roomPost = false;
    uint8_t author[4] = {};
    std::string text;  // a channel one as sent: "Name: what they wrote"
};

class Companion {
   public:
    Companion(Device& device, Sink& sink) : device_(device), sink_(sink) {}

    // A frame from the app. Every one gets its reply now, except GET_CONTACTS's records: poll() sends them.
    void handle(const uint8_t* frame, size_t len);
    // One frame of a contact list being sent, if one is; false when there was nothing to send. The link
    // calls it when it can take another notification.
    bool poll();
    bool streaming() const { return streaming_; }

    // A phone connected, or went away (Q328). Messages keep queuing while it is away (Q327).
    void connected(bool on);
    bool isConnected() const { return connected_; }

    // What the device tells the app about, as it happens.
    void received(const Received& message);  // queued for the app; MSG_WAITING if it is there
    void advertHeard(const PublicKey& key);  // a contact's advert: the app reads it again
    void pathUpdated(const PublicKey& key);
    void delivered(uint32_t id, uint32_t roundTripMs);  // a private message the app sent got its ACK
    // One that failed, or was on its way when the mesh stopped: let go, as the node's ids start again
    // with each start and a new message's delivered() must not reach it. The app's retry is sent again.
    void failed(uint32_t id);
    void loginResult(const PublicKey& key, bool ok, uint8_t permissions);  // a room's answer (Q339)

    size_t waiting() const { return queue_.size(); }
    uint8_t appVersion() const { return appVersion_; }
    struct Stats {
        uint32_t framesIn = 0, framesOut = 0, refused = 0, dropped = 0;
    };
    const Stats& stats() const { return stats_; }
    // The last command refused, and why: for the device's log (what the app asked that the device won't do).
    struct Refusal {
        uint8_t command = 0;
        Err err = Err::None;
    };
    const Refusal& lastRefusal() const { return lastRefusal_; }

    // Upstream's ACK code for a private message: the first 4 bytes of SHA-256 over its timestamp, its
    // attempt (0 to 3), its text and the sender's key. The app matches SEND_CONFIRMED on it.
    static uint32_t ackCode(uint32_t timestamp, uint8_t attempt, const std::string& text, const PublicKey& senderKey);

   private:
    void reply(const uint8_t* frame, size_t len);
    void ok();
    void error(Err code);
    void selfInfo();
    void deviceInfo();
    void startContacts(uint32_t since);
    void contactFrame(const Contact& c);
    void sendTxt(const uint8_t* frame, size_t len);
    void syncNext();

    Device& device_;
    Sink& sink_;
    bool connected_ = false;
    uint8_t appVersion_ = 0;  // DEVICE_QUERY's: 3 and up reads the _V3 message frames
    std::deque<Received> queue_;
    // The contact list being sent: the next place in the node list, and what the app already has.
    bool streaming_ = false;
    size_t streamSlot_ = 0;
    uint32_t streamSince_ = 0, streamNewest_ = 0;
    // Private messages the app sent lately: a retry of one (same contact, same timestamp) is answered
    // as the first was, and not sent again (our node retries by itself, M5, Q311).
    struct AppSend {
        uint8_t prefix[6];
        uint32_t timestamp;
        uint32_t id;
        uint32_t ack;  // what SENT told the app
        bool flood;
        uint32_t timeoutMs;
    };
    std::deque<AppSend> sends_;
    Stats stats_;
    uint8_t command_ = 0;  // the one being handled
    Refusal lastRefusal_;
};

}  // namespace roro::companion
