#pragma once

#include "mesh_tables.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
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
constexpr size_t kMaxNameBytes = 31;  // upstream's node_name, less its NUL: what SET_ADVERT_NAME keeps (Q443)
constexpr uint8_t kFirmwareVerCode = 14;  // upstream's latest release, which is our pin (M7, Q421)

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
    kSetRadioParams = 11,
    kSetRadioTxPower = 12,
    kResetPath = 13,
    kSetAdvertLatLon = 14,
    kRemoveContact = 15,
    kShareContact = 16,
    kExportContact = 17,
    kImportContact = 18,
    kReboot = 19,
    kGetBattAndStorage = 20,
    kSetTuningParams = 21,
    kDeviceQuery = 22,
    kExportPrivateKey = 23,
    kImportPrivateKey = 24,
    kSendRawData = 25,
    kSendLogin = 26,
    kSendStatusReq = 27,
    kHasConnection = 28,
    kLogout = 29,
    kGetContactByKey = 30,
    kGetChannel = 31,
    kSetChannel = 32,
    kSignStart = 33,
    kSignData = 34,
    kSignFinish = 35,
    kSendTracePath = 36,
    kSetDevicePin = 37,
    kSetOtherParams = 38,
    kSendTelemetryReq = 39,
    kGetCustomVars = 40,
    kSetCustomVar = 41,
    kGetAdvertPath = 42,
    kGetTuningParams = 43,
    kSendBinaryReq = 50,
    kFactoryReset = 51,
    kSendPathDiscoveryReq = 52,
    kSetFloodScopeKey = 54,
    kSendControlData = 55,
    kGetStats = 56,
    kSendAnonReq = 57,
    kSetAutoaddConfig = 58,
    kGetAutoaddConfig = 59,
    kGetAllowedRepeatFreq = 60,
    kSetPathHashMode = 61,
    kSendChannelData = 62,
    kSetDefaultFloodScope = 63,
    kGetDefaultFloodScope = 64,
    kSendRawPacket = 65,
    kRunCliCommand = 66,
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
    kContactExport = 11,  // upstream's RESP_CODE_EXPORT_CONTACT
    kBattAndStorage = 12,
    kDeviceInfo = 13,
    kDisabled = 15,
    kContactMsgRecvV3 = 16,
    kChannelMsgRecvV3 = 17,
    kChannelInfo = 18,
    kSignStarted = 19,  // upstream's RESP_CODE_SIGN_START
    kSignature = 20,
    kCustomVars = 21,
    kAdvertPath = 22,
    kTuningParams = 23,
    kStats = 24,
    kAutoaddConfig = 25,
    kAllowedRepeatFreq = 26,
    kChannelDataRecv = 27,
    kDefaultFloodScope = 28,
    kCliReply = 29,
};

enum Push : uint8_t {
    kPushAdvert = 0x80,
    kPushPathUpdated = 0x81,
    kPushSendConfirmed = 0x82,
    kPushMsgWaiting = 0x83,
    kPushRawData = 0x84,
    kPushLoginSuccess = 0x85,
    kPushLoginFail = 0x86,
    kPushStatusResponse = 0x87,
    kPushLogRxData = 0x88,
    kPushTraceData = 0x89,
    kPushTelemetryResponse = 0x8B,
    kPushBinaryResponse = 0x8C,
    kPushPathDiscoveryResponse = 0x8D,
    kPushControlData = 0x8E,
};

// A private message's kind (upstream's TXT_TYPE_*).
enum TxtType : uint8_t { kTxtPlain = 0, kTxtCliData = 1, kTxtSigned = 2, kTxtCliCommand = 3 };

// A node's flags in its contact record: the favourite, and what this device lets that node ask of it (Q422).
enum ContactFlag : uint8_t {
    kFlagFavourite = 0x01,
    kFlagTelemetryBase = 0x02,  // the battery and the chip's temperature
    kFlagTelemetryLocation = 0x04,  // the position too, with base
    kFlagTelemetryEnvironment = 0x08,  // never answered: no such sensor (Q423)
    kFlagRemoteCli = 0x10,
};
constexpr uint8_t kContactFlags = 0x1F;  // the bits the app may set; upstream uses no others
// SELF_INFO's telemetry modes, fixed (Q423): base and location by each node's flags, environment never.
constexpr uint8_t kTelemetryModes = 0x05;

// Byte 1 of an error reply.
enum class Err : uint8_t { None = 0, Unsupported = 1, NotFound = 2, TableFull = 3, BadState = 4, FileIo = 5, IllegalArg = 6 };

constexpr uint8_t kPathUnknown = 0xFF;  // no route: sent by flood

// A node, as the app sees it: its record in the node list (M4, Q297).
struct Contact {
    PublicKey key;
    std::string name;
    uint8_t type = 1;  // ADV_TYPE_*: 1 chat, 2 repeater, 3 room server, 4 sensor
    uint8_t flags = 0;  // ContactFlag: the favourite and the node's permissions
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

// A private message or a request from the app, once the device took it.
struct Sending {
    // A message: the device's name for it, in delivered(). A request: its tag, which SENT gives the app and
    // binaryResponse() takes back.
    uint32_t id = 0;
    bool flood = false;  // no route known: sent to every repeater
    uint32_t timeoutMs = 0;  // how long the app should wait for delivered() (or the answer) before it gives up
};

// GET_STATS's counters (Q436), from the device's LoRa driver and mesh.
struct Statistics {
    uint32_t uptimeS = 0;
    uint16_t errFlags = 0;  // as upstream's Dispatcher: 0x01 event queue full, 0x02 CAD timeout, 0x04 RX start timeout
    uint8_t queued = 0;  // packets waiting to go out
    int16_t noiseFloor = 0;  // dBm
    int8_t lastRssi = 0;  // dBm
    float lastSnr = 0;  // dB
    uint32_t txAirS = 0, rxAirS = 0;  // airtime since the start
    uint32_t recv = 0, sent = 0, sentFlood = 0, sentDirect = 0, recvFlood = 0, recvDirect = 0, recvErrors = 0;
};

// A flood scope (Q439): a region's name, and the key its floods would carry. Stored and answered only: every
// flood still goes unscoped.
struct FloodScope {
    std::string name;  // at most 30 bytes; "" for none
    uint8_t key[16] = {};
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
    // Logins (M6, Q339; any node from M7 step 2, Q462): one on its way (its answer comes by loginAnswer()),
    // whether one let us in, and forgetting that it did.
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

    // M7, step 1 (Q420-Q441). Each refuses until the device offers it, so the app is answered as before.
    // A node's flags (ContactFlag), its favourite and its permissions; by default the favourite alone is taken.
    virtual Err setPermissions(const PublicKey& key, uint8_t flags);
    // A command (txtType kTxtCliData or kTxtCliCommand) to the node whose key starts with the 6 bytes given,
    // by the device's clock, with no ACK (Q427).
    virtual Err sendCli(const uint8_t[6], uint8_t /*txtType*/, const std::string&, Sending&) { return Err::Unsupported; }
    // Requests: out.id is their tag. Telemetry and binary requests go to a node on the list; an anonymous one
    // to any node, one off the list through a transient slot (Q434).
    virtual Err requestTelemetry(const PublicKey&, Sending&) { return Err::Unsupported; }
    virtual Err binaryRequest(const PublicKey&, const uint8_t*, size_t, Sending&) { return Err::Unsupported; }
    virtual Err anonRequest(const PublicKey&, const uint8_t*, size_t, Sending&) { return Err::Unsupported; }
    // The device's own telemetry, CayenneLPP (Q425).
    virtual Err selfTelemetry(std::vector<uint8_t>& /*lpp*/) { return Err::Unsupported; }
    // Data on a channel slot (Q433), by flood when pathLen is kPathUnknown, else by the path given (upstream's
    // encoded length, then its bytes).
    virtual Err sendChannelData(size_t /*index*/, uint8_t /*pathLen*/, const uint8_t* /*path*/, uint16_t /*dataType*/,
                                const uint8_t* /*data*/, size_t /*len*/) {
        return Err::Unsupported;
    }
    virtual Err sendControl(const uint8_t* /*payload*/, size_t) { return Err::Unsupported; }  // one hop (Q435)
    virtual Err statistics(Statistics&) { return Err::Unsupported; }
    // The device's mesh name from the app (SET_ADVERT_NAME, Q443), by Settings' rules as the console's
    // `set name`: it goes out in the next advert.
    virtual Err setName(const std::string&) { return Err::Unsupported; }
    // The phone's command, run on the device (Q431). The reply is the device's, "Unknown command" included.
    virtual Err runCli(const std::string& /*command*/, std::string& /*reply*/) { return Err::Unsupported; }
    // The default flood scope, kept on flash (Q439).
    virtual FloodScope defaultScope() { return {}; }
    virtual Err setDefaultScope(const FloodScope&) { return Err::Unsupported; }
    // False after a start until the node list is read back from the card (Q441): commands about nodes wait.
    virtual bool contactsReady() { return true; }

    // M7 step 2 (Q462-Q480). login() above takes any node from now on (Q462); without real time, a login or
    // request to a repeater or sensor is refused with BadState (Q465).
    // A repeater's or room's status (Q478): out.id is the tag; the answer comes by statusResponse().
    virtual Err statusRequest(const PublicKey&, Sending&) { return Err::Unsupported; }
    // A trace (Q479): the app's tag and auth code, its flags (hash size) and the hashes, out and back. Always
    // direct; SENT gives the app its own tag back, with out.timeoutMs; the answer by traceData().
    virtual Err tracePath(uint32_t /*tag*/, uint32_t /*auth*/, uint8_t /*flags*/, const uint8_t* /*hashes*/, size_t,
                          Sending&) {
        return Err::Unsupported;
    }
    // A path discovery (Q479), always by flood: out.id is the tag; the answer by pathDiscovered().
    virtual Err discoverPath(const PublicKey&, Sending&) { return Err::Unsupported; }

    // M7 step 3 (Q481-Q490).
    // Q481: a node's last advert as received (`key`), or a fresh advert of the device's own (nullptr), read from
    // the card: None means it is on its way, answered by Companion::contactExported() (which may be called before
    // this returns); anything else is the answer, at once.
    virtual Err exportContact(const PublicKey* /*key*/) { return Err::Unsupported; }
    // Its last advert sent again, zero-hop, with transport codes {0, 0} (NotFound: not on the list; TableFull:
    // no advert kept, or no packet). As exportContact: None means the answer comes by Companion::contactShared().
    virtual Err shareContact(const PublicKey&) { return Err::Unsupported; }
    // A raw advert, as EXPORT gives it: on the node list as an advert heard, once its signature checks out.
    virtual Err importContact(const uint8_t* /*raw*/, size_t) { return Err::Unsupported; }
    // Q482: the radio, under Settings' rules (the region's frequencies, at most +22 dBm), saved as Settings.
    virtual Err setRadio(uint32_t /*freqKhz*/, uint32_t /*bwHz*/, uint8_t /*sf*/, uint8_t /*cr*/) { return Err::Unsupported; }
    virtual Err setTxPower(int8_t /*dbm*/) { return Err::Unsupported; }
    // What GET_TUNING_PARAMS answers: the receive delay and the airtime factor the device uses, each x1000.
    virtual void tuning(uint32_t& rxDelayX1000, uint32_t& airtimeFactorX1000) {
        rxDelayX1000 = 0;
        airtimeFactorX1000 = 1000;
    }
    // Q483: Settings' mesh position, degrees x 1e6, rounded as Settings rounds it.
    virtual Err setPosition(int32_t /*lat*/, int32_t /*lon*/) { return Err::Unsupported; }
    // Q486: a restart, as the `reboot` CLI does (Q431); no reply.
    virtual Err reboot() { return Err::Unsupported; }
    // Q487: asks on the device's screen, Cancel first; None means asked, answered by
    // Companion::factoryResetAnswered() (a yes erases and restarts).
    virtual Err factoryReset() { return Err::Unsupported; }
    // Q488: the device's Ed25519 signature of `data` (at most kMaxSignData bytes).
    virtual Err sign(const uint8_t* /*data*/, size_t, uint8_t /*signature*/[64]) { return Err::Unsupported; }
    // Q489: "gps:1" while the GNSS is on, "gps:0" otherwise; `gps` sets it as Settings does.
    virtual std::string customVars() { return {}; }
    virtual Err setCustomVar(const std::string& /*name*/, const std::string& /*value*/) { return Err::Unsupported; }
    // Q490, under the airtime cap: raw data, direct by the path given (encoded length); a raw packet that parses;
    // the path hash mode of the floods the device starts (0-2).
    virtual Err sendRawData(uint8_t /*pathLen*/, const uint8_t* /*path*/, const uint8_t* /*payload*/, size_t) {
        return Err::Unsupported;
    }
    virtual Err sendRawPacket(const uint8_t* /*raw*/, size_t) { return Err::Unsupported; }
    virtual Err setPathHashMode(uint8_t /*mode*/) { return Err::Unsupported; }
    virtual uint8_t pathHashMode() { return 0; }  // what DEVICE_INFO says: 1-byte hashes until set
};

constexpr size_t kMaxSignData = 2048;  // Q488: upstream's is 8 KB

// A login's answer (Q464), as upstream's 14-byte LOGIN_SUCCESS carries it.
struct LoginAnswer {
    PublicKey key;
    bool ok = false;
    bool admin = false;
    uint8_t permissions = 0;  // the server's ACL permissions
    uint32_t serverClock = 0;  // 0 from an old server
    uint8_t firmwareLevel = 0;
};

// A trace that came back (Q479), for PUSH_CODE_TRACE_DATA.
struct TraceData {
    uint32_t tag = 0, authCode = 0;
    uint8_t flags = 0;
    uint8_t hashLen = 0;
    uint8_t hashes[64] = {};
    uint8_t snrCount = 0;
    int8_t snrs[64] = {};  // x4
    float lastSnr = 0;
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
    // A private one's kind otherwise (Q427, Q428): kTxtCliData for a command's reply, kTxtCliCommand for a
    // command from a node not allowed to run it.
    uint8_t txtType = kTxtPlain;
    std::string text;  // a channel one as sent: "Name: what they wrote"
    // Channel data (channelDataHeard(), Q433): bytes of this type, in `text`.
    bool data = false;
    uint16_t dataType = 0;
};

class Companion {
   public:
    Companion(Device& device, Sink& sink) : device_(device), sink_(sink) {}

    // A frame from the app. Every one gets its reply now, except GET_CONTACTS's records (poll() sends them),
    // and those about nodes while the node list isn't read yet: contactsReadyNow() answers them, in order (Q441).
    void handle(const uint8_t* frame, size_t len);
    void contactsReadyNow();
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
    // A login's answer as M6 gave it (Q339): loginAnswer() with the server's ACL permissions (role in bits 0-1,
    // 3 admin) and nothing else known. Kept until the wiring calls loginAnswer().
    void loginResult(const PublicKey& key, bool ok, uint8_t permissions);
    // Answers to the app's requests (Q426, Q434), pushed while it is connected: telemetry from the node with
    // this key; a binary or anonymous request's by its tag; and a response that matched no request, whole, its
    // own tag first (upstream's v1.18.0).
    void telemetryResponse(const PublicKey& key, const uint8_t* lpp, size_t len);
    void binaryResponse(uint32_t tag, const uint8_t* data, size_t len);
    void strayResponse(const uint8_t* response, size_t len);
    // Channel data heard (Q433): queued as a message is. pathLen as Received's.
    void channelDataHeard(uint8_t channelIndex, uint8_t pathLen, float snr, uint16_t dataType, const uint8_t* data,
                          size_t len);
    // Control data heard one hop away (Q435): to a connected app only, never queued.
    void controlHeard(float snr, int8_t rssi, uint8_t pathLen, const uint8_t* payload, size_t len);

    // M7 step 2, pushed while the app is connected, never queued. A login's answer in upstream's 14-byte form,
    // or 86 for a refusal by answer (Q464); a wrong password gets no answer, so no call.
    void loginAnswer(const LoginAnswer& answer);
    // A status (Q478): 87 00 <key prefix 6> <the stats after the tag>.
    void statusResponse(const PublicKey& key, const uint8_t* stats, size_t len);
    void traceData(const TraceData& trace);  // 89 (Q479); dropped when longer than a frame, as upstream
    // A path discovery's answer (Q479): 8D, the paths as upstream's encoded lengths and bytes; dropped when a
    // length isn't valid.
    void pathDiscovered(const PublicKey& key, uint8_t outLen, const uint8_t* out, uint8_t inLen, const uint8_t* in);
    // A packet heard, as received (Q480): 88; one over 173 bytes isn't pushed, as upstream. The link drops what
    // it can't take.
    void rxLog(float snr, int8_t rssi, const uint8_t* raw, size_t len);
    // M7 step 3: the answers that come later. While one is on its way the app gets nothing else, and what it sends
    // meanwhile waits behind it, as behind the node list (Q441); a disconnection drops it, and a late answer
    // with it. Q481: an EXPORT_CONTACT's (`0B <raw>`, or the error; an advert too long for a frame is `01 03`,
    // where upstream sends nothing) and a SHARE_CONTACT's (`00`, or the error). Q487: the question on the device's
    // screen answered: `00` for a yes (the device then erases and restarts), `01 01` otherwise.
    void contactExported(Err error, const uint8_t* raw, size_t len);
    void contactShared(Err error);
    void factoryResetAnswered(bool erased);
    bool answerOnItsWay() const { return later_ != Later::None; }
    // Q490: a direct raw data packet heard, pushed as `84 <SNR x4> <RSSI> FF <payload>` to a connected app only.
    void rawData(float snr, int8_t rssi, const uint8_t* payload, size_t len);
    bool signing() const { return signData_ != nullptr; }  // between SIGN_START and SIGN_FINISH (Q488)

    // SET_FLOOD_SCOPE_KEY's, kept while Bluetooth runs, so until the next start (Q439): stored only, nothing is
    // scoped on air.
    struct ScopeOverride {
        bool unscoped = false;
        uint8_t key[16] = {};  // zeros: none, the default scope's
    };
    const ScopeOverride& floodScope() const { return scope_; }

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
    void dispatch(const uint8_t* frame, size_t len);
    void run(const uint8_t* frame, size_t len);
    void release(bool contactsReady);
    void disabled();
    void sendTxt(const uint8_t* frame, size_t len);
    void sendCli(uint8_t txtType, const uint8_t* prefix, const std::string& text);
    void sent(bool flood, uint32_t tagOrAck, uint32_t timeoutMs);
    void requestSent(Err e, const Sending& s);
    void addUpdateContact(const uint8_t* frame);
    void telemetryRequest(const uint8_t* frame, size_t len);
    void tracePath(const uint8_t* frame, size_t len);
    void channelData(const uint8_t* frame, size_t len);
    void getStats(uint8_t type);
    void floodScopeKey(const uint8_t* frame, size_t len);
    void setDefaultScope(const uint8_t* frame, size_t len);
    void getDefaultScope();
    void otherParams(const uint8_t* frame, size_t len);
    void setName(const uint8_t* frame, size_t len);
    void runCli(const uint8_t* frame, size_t len);
    void telemetry(const PublicKey& key, const uint8_t* lpp, size_t len);
    void syncNext();
    void channelDataFrame(const Received& m);
    // M7 step 3 (Q481-Q490).
    enum class Later : uint8_t { None, Export, Share, Reset };
    void expect(Later what);
    void askLater(Later what, Err asked);
    bool answering(Later what);
    void setRadio(const uint8_t* frame, size_t len);
    void setPosition(const uint8_t* frame, size_t len);
    void signStart();
    void signData(const uint8_t* frame, size_t len);
    void signFinish();
    void setCustomVar(const uint8_t* frame, size_t len);
    void sendRawData(const uint8_t* frame, size_t len);
    void sendRawPacket(const uint8_t* frame, size_t len);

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
    ScopeOverride scope_;
    // Commands waiting for the node list, in the app's order (Q441). The app waits for each reply before it
    // sends the next, so a few are enough.
    std::vector<std::vector<uint8_t>> held_;
    // An answer the device gives later (Q481, Q487), and the command it answers, for lastRefusal().
    Later later_ = Later::None;
    uint8_t laterCommand_ = 0;
    bool dispatching_ = false;  // a later answer given while its command is still being handled
    // What SIGN_DATA gathered since SIGN_START (Q488): kMaxSignData bytes, only while signing.
    std::unique_ptr<uint8_t[]> signData_;
    size_t signLen_ = 0;
};

}  // namespace roro::companion
