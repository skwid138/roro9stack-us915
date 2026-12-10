#include "companion.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <new>

#include "roro_sha256.h"

namespace roro::companion {

namespace {

constexpr size_t kAppSends = 4;  // the app's private messages remembered, for its retries
constexpr size_t kHeld = 4;  // commands waiting for the node list (Q441)
constexpr size_t kMaxChannelData = 165;  // upstream's MAX_GROUP_DATA_LENGTH: what one GRP_DATA packet carries
constexpr size_t kMaxCliReply = 165;  // upstream's reply buffer, less its NUL
constexpr uint8_t kAutoadd = 0x1F;  // every kind of node added, the oldest non-favourite overwritten (Q437)
constexpr uint32_t kRepeatFreqKhz[] = {433000, 869495, 918000};  // upstream's default list (Q438)

void put32(uint8_t* p, uint32_t v) {
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
    p[2] = (v >> 16) & 0xFF;
    p[3] = (v >> 24) & 0xFF;
}

uint32_t get32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

// A fixed-width string field: at most width-1 bytes, then zeros.
void putPadded(uint8_t* p, size_t width, const std::string& s) {
    memset(p, 0, width);
    memcpy(p, s.data(), std::min(s.size(), width - 1));
}

// A string field read up to its first zero, at most `width` bytes.
std::string getPadded(const uint8_t* p, size_t width) {
    size_t n = 0;
    while (n < width && p[n]) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

// Bytes after a frame's head at `at`, cut to what a frame holds: the frame's length.
size_t append(uint8_t* frame, size_t at, const uint8_t* data, size_t len) {
    size_t n = std::min(len, kMaxFrame - at);
    if (n) memcpy(frame + at, data, n);
    return at + n;
}

int8_t snrQuarterDb(float snr) {
    float q = std::round(snr * 4);
    return static_cast<int8_t>(std::max(-128.0f, std::min(127.0f, q)));
}

// The commands that name or list nodes: after a start they wait for the node list (Q441).
bool namesNodes(uint8_t command) {
    switch (command) {
        case kSendTxtMsg:
        case kGetContacts:
        case kAddUpdateContact:
        case kResetPath:
        case kRemoveContact:
        case kSendLogin:
        case kSendStatusReq:
        case kGetContactByKey:
        case kGetAdvertPath:
        case kSendTelemetryReq:
        case kSendBinaryReq:
        case kSendPathDiscoveryReq:
        case kSendAnonReq:
        case kShareContact:  // M7 step 3 (Q481): a node of the list, or one going onto it
        case kExportContact:
        case kImportContact:
            return true;
        default:
            return false;
    }
}

// The bytes of a path of upstream's encoded length (PROTOCOL.md 2.5): hashes of 1 to 3 bytes, 64 bytes at
// most. False for a length that isn't valid.
bool pathBytes(uint8_t pathLen, size_t& bytes) {
    bytes = static_cast<size_t>(pathLen & 63) * ((pathLen >> 6) + 1);
    return (pathLen >> 6) != 3 && bytes <= 64;
}

// A whole packet as on air, checked as upstream's tryParsePacket (Dispatcher.cpp:149-189) before SEND_RAW_PACKET
// sends it (Q490): payload version 1 (0 in the header), the transport codes when its route has them, a valid path
// within the bytes, a payload of at most 184. Upstream reads the codes and path length past a short packet; here
// that packet doesn't parse.
bool rawPacketParses(const uint8_t* raw, size_t len) {
    if (len == 0 || (raw[0] >> 6) != 0) return false;
    uint8_t route = raw[0] & 3;
    size_t at = 1 + (route == 0 || route == 3 ? 4 : 0);
    if (at >= len) return false;
    size_t bytes = 0;
    if (!pathBytes(raw[at++], bytes) || at + bytes > len) return false;
    return len - at - bytes <= 184;  // MAX_PACKET_PAYLOAD
}

}  // namespace

// A device without permissions (before M7's wiring) takes the favourite alone, as M6 did (Q336).
Err Device::setPermissions(const PublicKey& key, uint8_t flags) {
    if ((flags & ~kFlagFavourite) != 0) return Err::Unsupported;
    return setFavourite(key, (flags & kFlagFavourite) != 0);
}

uint32_t Companion::ackCode(uint32_t timestamp, uint8_t attempt, const std::string& text, const PublicKey& senderKey) {
    uint8_t head[5];
    put32(head, timestamp);
    head[4] = attempt & 3;
    roro::Sha256 sha;
    sha.update(head, sizeof head);
    sha.update(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    sha.update(senderKey.data(), PublicKey::kSize);
    uint8_t digest[32];
    sha.finish(digest);
    return get32(digest);
}

void Companion::reply(const uint8_t* frame, size_t len) {
    if (len > kMaxFrame) len = kMaxFrame;
    ++stats_.framesOut;
    sink_.send(frame, len);
}

void Companion::ok() {
    uint8_t f[1] = {kOk};
    reply(f, 1);
}

void Companion::error(Err code) {
    ++stats_.refused;
    lastRefusal_ = {command_, code};
    uint8_t f[2] = {kErr, static_cast<uint8_t>(code)};
    reply(f, 2);
}

void Companion::connected(bool on) {
    connected_ = on;
    if (on) return;
    streaming_ = false;  // a list being sent goes with the phone; messages stay for its return
    held_.clear();  // and the commands it was waiting on
    later_ = Later::None;  // and an answer on its way: dropped when it comes
    signData_.reset();  // and what it was signing (Q488)
    signLen_ = 0;
}

void Companion::handle(const uint8_t* f, size_t len) {
    if (len == 0) return;
    if (len > kMaxFrame) {  // as upstream: a frame that long is dropped, unanswered
        ++stats_.dropped;
        return;
    }
    ++stats_.framesIn;
    if (!held_.empty() && device_.contactsReady()) release(true);  // the list was read, and we weren't told yet
    // Behind a held command, or an answer on its way (Q481, Q487), every one waits: the app's order is kept.
    if (!held_.empty() || later_ != Later::None || (namesNodes(f[0]) && !device_.contactsReady())) {
        command_ = f[0];
        if (held_.size() >= kHeld) return error(Err::BadState);  // more than the app sends at once
        held_.emplace_back(f, f + len);
        return;
    }
    dispatch(f, len);
}

void Companion::contactsReadyNow() { release(true); }

// The held commands, in the app's order, until one has to wait again: for an answer on its way, or for the node
// list while it isn't read (`contactsReady` false).
void Companion::release(bool contactsReady) {
    while (!held_.empty() && later_ == Later::None) {
        if (!contactsReady && namesNodes(held_.front()[0])) return;
        std::vector<uint8_t> f = std::move(held_.front());
        held_.erase(held_.begin());
        dispatch(f.data(), f.size());
    }
}

void Companion::dispatch(const uint8_t* f, size_t len) {
    dispatching_ = true;
    run(f, len);
    dispatching_ = false;
}

void Companion::run(const uint8_t* f, size_t len) {
    command_ = f[0];
    switch (f[0]) {
        case kDeviceQuery:
            if (len < 2) break;
            appVersion_ = f[1];
            return deviceInfo();
        case kAppStart:
            if (len < 8) break;
            streaming_ = false;  // as upstream: a list being sent is abandoned
            return selfInfo();
        case kGetContacts:
            if (streaming()) return error(Err::BadState);
            return startContacts(len >= 5 ? get32(f + 1) : 0);
        case kRemoveContact:
            if (len < 33) return error(Err::IllegalArg);
            if (Err e = device_.removeContact(PublicKey::fromBytes(f + 1)); e != Err::None) return error(e);
            return ok();
        case kResetPath:
            if (len < 33) break;
            if (Err e = device_.resetPath(PublicKey::fromBytes(f + 1)); e != Err::None) return error(e);
            return ok();
        case kSyncNextMessage:
            return syncNext();
        case kSendTxtMsg:
            if (len < 14) break;
            return sendTxt(f, len);
        case kSendChannelTxtMsg: {
            if (len < 8) return error(Err::IllegalArg);
            if (f[1] != 0) return error(Err::Unsupported);  // plain text only
            if (f[2] >= kMaxChannels) return error(Err::NotFound);
            std::string text(reinterpret_cast<const char*>(f + 7), len - 7);
            if (Err e = device_.sendChannel(f[2], text); e != Err::None) return error(e);
            return ok();
        }
        case kAddUpdateContact:
            if (len < 36) break;
            return addUpdateContact(f);
        // 1A <key 32> <password>: SENT, its tag the key's first 4 bytes, as upstream. Any node (Q462): a room, a
        // repeater or a sensor; the device refuses what it can't log in to, BadState without real time (Q465).
        case kSendLogin: {
            if (len < 33) break;
            Sending s;
            std::string password(reinterpret_cast<const char*>(f + 33), len - 33);
            if (Err e = device_.login(PublicKey::fromBytes(f + 1), password, s); e != Err::None) return error(e);
            return sent(s.flood, get32(f + 1), s.timeoutMs);
        }
        case kHasConnection:
            if (len < 33) break;
            return device_.loggedIn(PublicKey::fromBytes(f + 1)) ? ok() : error(Err::NotFound);
        case kLogout:
            if (len < 33) break;
            device_.logout(PublicKey::fromBytes(f + 1));
            return ok();
        case kGetContactByKey: {  // upstream reads the key unguarded; a short frame finds nothing here
            Contact c;
            if (len < 33 || !device_.contactByKey(PublicKey::fromBytes(f + 1), c)) return error(Err::NotFound);
            return contactFrame(c);
        }
        case kGetAdvertPath: {  // 2A <reserved> <key>: matched on its first 7 bytes, as upstream
            if (len < 34) break;
            AdvertPath p;
            if (!device_.advertPath(f + 2, p)) return error(Err::NotFound);
            size_t bytes = static_cast<size_t>(p.pathLen & 63) * ((p.pathLen >> 6) + 1);
            if (bytes > sizeof p.path) bytes = 0;  // as upstream's writePath: an invalid length writes no path
            uint8_t r[6 + sizeof p.path] = {kAdvertPath};
            put32(r + 1, p.heardUtc);
            r[5] = p.pathLen;
            memcpy(r + 6, p.path, bytes);
            return reply(r, 6 + bytes);
        }
        case kGetChannel: {
            if (len < 2) break;
            if (f[1] >= kMaxChannels) return error(Err::NotFound);
            ChannelSlot slot = device_.channel(f[1]);
            uint8_t r[50];
            r[0] = kChannelInfo;
            r[1] = f[1];
            putPadded(r + 2, 32, slot.name);
            if (slot.name.empty())
                memset(r + 34, 0, 16);
            else
                memcpy(r + 34, slot.secret, 16);
            return reply(r, sizeof r);
        }
        case kSetChannel: {
            if (len < 50 || len >= 66) break;  // 66 and up: a 256-bit secret, which upstream refuses too
            if (f[1] >= kMaxChannels) return error(Err::NotFound);
            ChannelSlot slot;
            slot.name = getPadded(f + 2, 31);
            memcpy(slot.secret, f + 34, 16);
            if (Err e = device_.setChannel(f[1], slot); e != Err::None) return error(e);
            return ok();
        }
        case kSendSelfAdvert:
            if (Err e = device_.advertise(len >= 2 && f[1] == 1); e != Err::None) return error(e);
            return ok();
        case kGetDeviceTime: {
            uint8_t r[5] = {kCurrTime};
            put32(r + 1, device_.utc());
            return reply(r, sizeof r);
        }
        case kSetDeviceTime:
            if (len < 5) break;
            if (Err e = device_.setTime(get32(f + 1)); e != Err::None) return error(e);
            return ok();
        case kGetBattAndStorage: {
            uint8_t r[11] = {kBattAndStorage};
            uint16_t mv = device_.batteryMv();
            r[1] = mv & 0xFF;
            r[2] = mv >> 8;
            uint32_t used = 0, total = 0;
            device_.storageKb(used, total);
            put32(r + 3, used);
            put32(r + 7, total);
            return reply(r, sizeof r);
        }
        case kSendTelemetryReq:
            return telemetryRequest(f, len);
        case kSendStatusReq: {  // 1B <key 32>: SENT with the request's tag, the answer by statusResponse() (Q478)
            if (len < 33) break;
            Sending s;
            return requestSent(device_.statusRequest(PublicKey::fromBytes(f + 1), s), s);
        }
        case kSendTracePath:
            return tracePath(f, len);
        case kSendPathDiscoveryReq: {  // 34 00 <key 32>: always by flood, the answer by pathDiscovered() (Q479)
            if (len < 34 || f[1] != 0) break;
            Sending s;
            if (Err e = device_.discoverPath(PublicKey::fromBytes(f + 2), s); e != Err::None) return error(e);
            return sent(true, s.id, s.timeoutMs);
        }
        case kSendBinaryReq: {  // 32 <key 32> <request, a byte at least>: its answer by binaryResponse()
            if (len < 34) break;
            Sending s;
            return requestSent(device_.binaryRequest(PublicKey::fromBytes(f + 1), f + 33, len - 33, s), s);
        }
        case kSendAnonReq: {  // 39 <key 32> <data, a byte at least>: the same, to any node (Q434)
            if (len < 34) break;
            Sending s;
            return requestSent(device_.anonRequest(PublicKey::fromBytes(f + 1), f + 33, len - 33, s), s);
        }
        case kSendChannelData:
            return channelData(f, len);
        case kSendControlData:  // 37 <payload>, its first byte's bit 7 set (Q435)
            if (len < 2 || (f[1] & 0x80) == 0) break;
            if (Err e = device_.sendControl(f + 1, len - 1); e != Err::None) return error(e);
            return ok();
        case kGetStats:
            if (len < 2) break;
            return getStats(f[1]);
        case kGetAutoaddConfig: {  // what the device does (Q437): no hop limit
            uint8_t r[3] = {kAutoaddConfig, kAutoadd, 0};
            return reply(r, sizeof r);
        }
        case kSetAutoaddConfig:  // 3A <config> [<max hops>]: only what the device does already (Q437)
            if (len < 2 || f[1] != kAutoadd || (len >= 3 && f[2] != 0)) break;
            return ok();
        case kGetAllowedRepeatFreq: {  // each a point, lower and upper the same; the device doesn't repeat (Q438)
            uint8_t r[1 + 8 * std::size(kRepeatFreqKhz)] = {kAllowedRepeatFreq};
            for (size_t i = 0; i < std::size(kRepeatFreqKhz); ++i) {
                put32(r + 1 + 8 * i, kRepeatFreqKhz[i]);
                put32(r + 5 + 8 * i, kRepeatFreqKhz[i]);
            }
            return reply(r, sizeof r);
        }
        case kSetFloodScopeKey:
            return floodScopeKey(f, len);
        case kSetDefaultFloodScope:
            return setDefaultScope(f, len);
        case kGetDefaultFloodScope:
            return getDefaultScope();
        case kSetOtherParams:
            return otherParams(f, len);
        case kRunCliCommand:
            return runCli(f, len);
        case kSetAdvertName:
            if (len < 2) break;
            return setName(f, len);
        // M7 step 3 (Q481-Q490).
        case kExportContact: {  // 11 alone (shorter than a key): the device's own advert; 11 <key 32>: a node's last
            PublicKey key;
            bool self = len < 1 + PublicKey::kSize;
            if (!self) key = PublicKey::fromBytes(f + 1);
            expect(Later::Export);  // first: the device may answer before it returns
            return askLater(Later::Export, device_.exportContact(self ? nullptr : &key));
        }
        case kShareContact:  // 10 <key 32>: upstream reads the key unguarded; a short frame finds nothing here
            if (len < 33) return error(Err::NotFound);
            expect(Later::Share);
            return askLater(Later::Share, device_.shareContact(PublicKey::fromBytes(f + 1)));
        case kImportContact:  // 12 <raw advert>, longer than an advert's key and signature, as upstream
            if (len <= 2 + 32 + 64) break;
            if (Err e = device_.importContact(f + 1, len - 1); e != Err::None) return error(e);
            return ok();
        case kSetRadioParams:
            return setRadio(f, len);
        case kSetRadioTxPower: {  // 0C <dBm>: upstream's range first (Q482), then the device's
            if (len < 2) return error(Err::IllegalArg);  // upstream reads byte 1 past the frame (quirk 2)
            int8_t dbm = static_cast<int8_t>(f[1]);
            if (dbm < -9 || dbm > device_.self().maxTxPowerDbm) return error(Err::IllegalArg);
            if (Err e = device_.setTxPower(dbm); e != Err::None) return error(e);
            return ok();
        }
        case kSetTuningParams:  // refused (Q482): its airtime factor could lift the device's airtime cap
            break;
        case kGetTuningParams: {  // 2B: what the device uses, each x1000
            uint32_t rx = 0, af = 0;
            device_.tuning(rx, af);
            uint8_t r[9] = {kTuningParams};
            put32(r + 1, rx);
            put32(r + 5, af);
            return reply(r, sizeof r);
        }
        case kSetAdvertLatLon:
            if (len < 9) break;
            return setPosition(f, len);
        case kReboot:  // 13 "reboot", matched on its 6 bytes (upstream compares past a shorter frame): no reply
            if (len < 7 || memcmp(f + 1, "reboot", 6) != 0) break;
            if (Err e = device_.reboot(); e != Err::None) return error(e);  // a device that won't: told so
            return;
        case kFactoryReset:  // 33 "reset" (Q487): the answer is the owner's, on the device's screen
            if (len < 6 || memcmp(f + 1, "reset", 5) != 0) break;
            expect(Later::Reset);
            return askLater(Later::Reset, device_.factoryReset());
        case kExportPrivateKey:  // the key moves only over USB (Q306, Q484): upstream's way to say it is off
            return disabled();
        case kImportPrivateKey:
            if (len < 65) break;  // upstream's guard comes before its build switch
            return disabled();
        case kSetDevicePin:  // the PIN stays random, shown on the device (Q322, Q485)
            break;
        case kSignStart:
            return signStart();
        case kSignData:
            if (len < 2) break;
            return signData(f, len);
        case kSignFinish:
            return signFinish();
        case kGetCustomVars: {  // 28 -> 15 <name>:<value>,... (Q489)
            std::string vars = device_.customVars();
            uint8_t r[kMaxFrame] = {kCustomVars};
            return reply(r, append(r, 1, reinterpret_cast<const uint8_t*>(vars.data()), vars.size()));
        }
        case kSetCustomVar:
            if (len < 4) break;
            return setCustomVar(f, len);
        case kSendRawData:
            return sendRawData(f, len);
        case kSendRawPacket:
            if (len < 4) break;
            return sendRawPacket(f, len);
        case kSetPathHashMode:  // 3D 00 <mode> (Q490): the hash size of the floods the device starts, 1 to 3 bytes
            if (len < 3 || f[1] != 0) break;
            if (f[2] >= 3) return error(Err::IllegalArg);
            if (Err e = device_.setPathHashMode(f[2]); e != Err::None) return error(e);
            return ok();
        default:
            break;
    }
    // Anything else: not a command we take (Q324), its frame too short, or one the device keeps to itself (the
    // PIN, Q485; the tuning, Q482).
    error(Err::Unsupported);
}

void Companion::disabled() {
    ++stats_.refused;
    lastRefusal_ = {command_, Err::None};
    uint8_t r[1] = {kDisabled};
    reply(r, 1);
}

// ---- M7 step 3 (Q481-Q490) ----

// A command whose answer may come later (Q481, Q487): expected before the device is asked, as it may answer
// before it returns. Then None is "answered, or on its way"; anything else is the answer now.
void Companion::expect(Later what) {
    later_ = what;
    laterCommand_ = command_;
}

void Companion::askLater(Later what, Err asked) {
    if (asked == Err::None || later_ != what) return;
    later_ = Later::None;
    error(asked);
}

// The later answer to `what`, if it is the one on its way: taken, and its command's for lastRefusal().
bool Companion::answering(Later what) {
    if (later_ != what) return false;  // none asked, or the app went away meanwhile
    later_ = Later::None;
    command_ = laterCommand_;
    return true;
}

void Companion::contactExported(Err e, const uint8_t* raw, size_t len) {
    if (!answering(Later::Export)) return;
    if (e != Err::None) {
        error(e);
    } else if (1 + len > kMaxFrame) {
        // Over 175 bytes (an advert that came over many hops keeps its path): upstream's writeFrame drops it and
        // the app waits for nothing; here it hears that it can't have it.
        error(Err::TableFull);
    } else {
        uint8_t r[kMaxFrame] = {kContactExport};
        reply(r, append(r, 1, raw, len));
    }
    if (!dispatching_) release(device_.contactsReady());
}

void Companion::contactShared(Err e) {
    if (!answering(Later::Share)) return;
    if (e != Err::None)
        error(e);
    else
        ok();
    if (!dispatching_) release(device_.contactsReady());
}

void Companion::factoryResetAnswered(bool erased) {
    if (!answering(Later::Reset)) return;
    if (erased)
        ok();  // upstream's, which its app rarely gets: it is gone before
    else
        error(Err::Unsupported);  // Cancel, or no answer: nothing erased (Q487)
    if (!dispatching_) release(device_.contactsReady());
}

// 0B <kHz 4> <Hz 4> <sf> <cr> [<client repeat>] (Q482): upstream's checks in its order, then the device's, Settings'
// rules. Upstream reads the fields past a short frame (quirk 2); here that frame is refused.
void Companion::setRadio(const uint8_t* f, size_t len) {
    if (len < 11) return error(Err::IllegalArg);
    uint32_t freq = get32(f + 1), bw = get32(f + 5);
    uint8_t sf = f[9], cr = f[10];
    if (len > 11 && f[11] != 0) return error(Err::IllegalArg);  // client repeat: the device doesn't repeat (Q438)
    if (freq < 150000 || freq > 2500000 || sf < 5 || sf > 12 || cr < 5 || cr > 8 || bw < 7000 || bw > 500000)
        return error(Err::IllegalArg);
    if (Err e = device_.setRadio(freq, bw, sf, cr); e != Err::None) return error(e);
    ok();
}

// 0E <lat 4> <lon 4> [<alt 4>] (Q483), degrees x 1e6; the altitude is ignored, as upstream.
void Companion::setPosition(const uint8_t* f, size_t) {
    int32_t lat = static_cast<int32_t>(get32(f + 1)), lon = static_cast<int32_t>(get32(f + 5));
    if (lat < -90000000 || lat > 90000000 || lon < -180000000 || lon > 180000000) return error(Err::IllegalArg);
    if (Err e = device_.setPosition(lat, lon); e != Err::None) return error(e);
    ok();
}

// 21 -> 13 00 <the most it signs, 4> (Q488): kMaxSignData, not upstream's 8 KB, held only until FINISH. A buffer
// already there goes first; one that can't be had is `01 03`, where upstream's unchecked malloc crashes later.
void Companion::signStart() {
    signData_.reset();
    signLen_ = 0;
    signData_.reset(new (std::nothrow) uint8_t[kMaxSignData]);
    if (!signData_) return error(Err::TableFull);
    uint8_t r[6] = {kSignStarted, 0};
    put32(r + 2, kMaxSignData);
    reply(r, sizeof r);
}

// 22 <bytes>: added to what is signed. No START: `01 04`; past the most: `01 03`, what came before kept.
void Companion::signData(const uint8_t* f, size_t len) {
    if (!signData_) return error(Err::BadState);
    if (signLen_ + (len - 1) > kMaxSignData) return error(Err::TableFull);
    memcpy(signData_.get() + signLen_, f + 1, len - 1);
    signLen_ += len - 1;
    ok();
}

// 23 -> 14 <signature 64>: the device's Ed25519 signature of all of it; the buffer is freed either way.
void Companion::signFinish() {
    if (!signData_) return error(Err::BadState);
    uint8_t r[1 + 64] = {kSignature};
    Err e = device_.sign(signData_.get(), signLen_, r + 1);
    signData_.reset();
    signLen_ = 0;
    if (e != Err::None) return error(e);
    reply(r, sizeof r);
}

// 29 <name>:<value> (Q489), read as upstream's C string: up to a NUL.
void Companion::setCustomVar(const uint8_t* f, size_t len) {
    std::string text(reinterpret_cast<const char*>(f + 1), len - 1);
    text = text.substr(0, text.find('\0'));
    size_t colon = text.find(':');
    if (colon == std::string::npos) return error(Err::IllegalArg);
    if (Err e = device_.setCustomVar(text.substr(0, colon), text.substr(colon + 1)); e != Err::None) return error(e);
    ok();
}

// 19 <path_len> <path> <payload, 4 bytes at least> (Q490): direct by the path given. Flood (0xFF) or a path length
// that isn't valid is `01 01`, upstream's "not supported (yet)".
void Companion::sendRawData(const uint8_t* f, size_t len) {
    size_t bytes = 0;
    if (len < 6 || !pathBytes(f[1], bytes)) return error(Err::Unsupported);
    size_t at = 2 + bytes;
    if (at + 4 > len) return error(Err::IllegalArg);
    if (Err e = device_.sendRawData(f[1], f + 2, f + at, len - at); e != Err::None) return error(e);
    ok();
}

// 41 <priority> <raw packet> (Q490): sent as it is once it parses; the priority is the device's to choose.
void Companion::sendRawPacket(const uint8_t* f, size_t len) {
    if (!rawPacketParses(f + 2, len - 2)) return error(Err::IllegalArg);
    if (Err e = device_.sendRawPacket(f + 2, len - 2); e != Err::None) return error(e);
    ok();
}

void Companion::rawData(float snr, int8_t rssi, const uint8_t* payload, size_t len) {
    if (!connected_ || len + 4 > kMaxFrame) return;  // as upstream: never queued; too long for a frame, dropped
    uint8_t r[kMaxFrame] = {kPushRawData, static_cast<uint8_t>(snrQuarterDb(snr)), static_cast<uint8_t>(rssi), 0xFF};
    reply(r, append(r, 4, payload, len));
}

void Companion::deviceInfo() {
    About a = device_.about();
    uint8_t r[82] = {kDeviceInfo};
    r[1] = kFirmwareVerCode;
    r[2] = kMaxContacts / 2;
    r[3] = kMaxChannels;
    put32(r + 4, 0);  // no PIN set from the app: the device shows a random one (Q322)
    putPadded(r + 8, 12, a.buildDate);
    putPadded(r + 20, 40, a.board);
    putPadded(r + 60, 20, a.version);
    r[80] = 0;  // no client repeat (Q438)
    r[81] = device_.pathHashMode();  // 0: 1-byte path hashes (Q490)
    reply(r, sizeof r);
}

void Companion::selfInfo() {
    Self s = device_.self();
    uint8_t r[58 + 31];
    memset(r, 0, sizeof r);
    r[0] = kSelfInfo;
    r[1] = 1;  // ADV_TYPE_CHAT
    r[2] = static_cast<uint8_t>(s.txPowerDbm);
    r[3] = s.maxTxPowerDbm;
    memcpy(r + 4, s.key.data(), PublicKey::kSize);
    put32(r + 36, s.sharesPosition ? static_cast<uint32_t>(s.lat) : 0);
    put32(r + 40, s.sharesPosition ? static_cast<uint32_t>(s.lon) : 0);
    // Bytes 44 to 47 are what SET_OTHER_PARAMS accepts (otherParams()).
    r[44] = 0;  // multi-acks: no
    r[45] = s.sharesPosition ? 1 : 0;  // advert_loc_policy
    r[46] = kTelemetryModes;  // Q423
    r[47] = 0;  // manual add: no, every node heard is a contact (Q326)
    put32(r + 48, s.freqKhz);
    put32(r + 52, s.bwHz);
    r[56] = s.sf;
    r[57] = s.cr;
    size_t n = std::min<size_t>(s.name.size(), 31);
    memcpy(r + 58, s.name.data(), n);
    reply(r, 58 + n);
}

void Companion::startContacts(uint32_t since) {
    uint8_t r[5] = {kContactsStart};
    put32(r + 1, static_cast<uint32_t>(device_.contactCount()));  // as upstream: all of them, not those that pass `since`
    reply(r, sizeof r);
    streaming_ = true;
    streamSlot_ = 0;
    streamSince_ = since;
    streamNewest_ = 0;
}

void Companion::contactFrame(const Contact& c) {
    uint8_t r[148] = {kContact};
    memcpy(r + 1, c.key.data(), PublicKey::kSize);
    r[33] = c.type;
    r[34] = c.flags;
    r[35] = c.pathLen;
    memcpy(r + 36, c.path, 64);
    putPadded(r + 100, 32, c.name);
    put32(r + 132, c.advertTimestamp);
    put32(r + 136, static_cast<uint32_t>(c.lat));
    put32(r + 140, static_cast<uint32_t>(c.lon));
    put32(r + 144, c.lastmod);
    reply(r, sizeof r);
}

// Upstream's order, its table's (PROTOCOL.md 3.3). A node heard meanwhile in a place already passed comes by its
// own PUSH_ADVERT, as upstream's.
bool Companion::poll() {
    if (!streaming_) return false;
    Contact c;
    while (streamSlot_ < device_.contactSlots())
        if (device_.contactAt(streamSlot_++, c) && c.lastmod > streamSince_) {
            streamNewest_ = std::max(streamNewest_, c.lastmod);
            contactFrame(c);
            return true;
        }
    streaming_ = false;
    uint8_t r[5] = {kEndOfContacts};
    put32(r + 1, streamNewest_);
    reply(r, sizeof r);
    return true;
}

// Only a known node's flags are taken: its favourite (Q336) and its permissions (Q422). The rest is the device's.
void Companion::addUpdateContact(const uint8_t* f) {
    PublicKey key = PublicKey::fromBytes(f + 1);
    Contact c;
    if (!device_.contactByKey(key, c)) return error(Err::Unsupported);  // a new contact: the list is the nodes heard (Q326)
    uint8_t flags = f[34] & kContactFlags;
    if (flags == (c.flags & kContactFlags)) return error(Err::Unsupported);  // some other change
    if (Err e = device_.setPermissions(key, flags); e != Err::None) return error(e);
    ok();
}

// SENT: by flood or not, the ACK code or the request's tag, and how long the app should wait.
void Companion::sent(bool flood, uint32_t tagOrAck, uint32_t timeoutMs) {
    uint8_t r[10] = {kSent};
    r[1] = flood ? 1 : 0;
    put32(r + 2, tagOrAck);
    put32(r + 6, timeoutMs);
    reply(r, sizeof r);
}

void Companion::requestSent(Err e, const Sending& s) {
    if (e != Err::None) return error(e);
    sent(s.flood, s.id, s.timeoutMs);
}

void Companion::sendTxt(const uint8_t* f, size_t len) {
    uint8_t txtType = f[1];
    if (txtType != kTxtPlain && txtType != kTxtCliData && txtType != kTxtCliCommand) return error(Err::Unsupported);
    uint32_t timestamp = get32(f + 3);
    const uint8_t* prefix = f + 7;
    std::string text(reinterpret_cast<const char*>(f + 13), len - 13);
    if (text.size() > kMaxText) return error(Err::TableFull);  // what upstream answers a text too long with
    if (txtType != kTxtPlain) return sendCli(txtType, prefix, text);

    // The app's retry of a message the node is still trying (or has delivered): the same answer.
    for (const AppSend& s : sends_)
        if (s.timestamp == timestamp && memcmp(s.prefix, prefix, 6) == 0) return sent(s.flood, s.ack, s.timeoutMs);

    Sending out;
    if (Err e = device_.sendDirect(prefix, timestamp, text, out); e != Err::None) return error(e);
    Self self = device_.self();
    AppSend s;
    memcpy(s.prefix, prefix, 6);
    s.timestamp = timestamp;
    s.id = out.id;
    s.ack = ackCode(timestamp, 0, text, self.key);
    s.flood = out.flood;
    s.timeoutMs = out.timeoutMs;
    sends_.push_back(s);
    if (sends_.size() > kAppSends) sends_.pop_front();
    sent(s.flood, s.ack, s.timeoutMs);
}

// A command to a node (Q427): it goes with the device's clock, so each is a new one (no retry to recognise),
// and nothing ACKs it: SENT's code is 0, and no SEND_CONFIRMED follows.
void Companion::sendCli(uint8_t txtType, const uint8_t* prefix, const std::string& text) {
    Sending out;
    if (Err e = device_.sendCli(prefix, txtType, text, out); e != Err::None) return error(e);
    sent(out.flood, 0, out.timeoutMs);
}

// 27 <reserved 3> <key 32>: a node's telemetry, its answer by telemetryResponse() (Q426). 27 <reserved 3>
// alone: the device's own, pushed at once with no SENT (Q425).
void Companion::telemetryRequest(const uint8_t* f, size_t len) {
    if (len == 4) {
        std::vector<uint8_t> lpp;
        if (Err e = device_.selfTelemetry(lpp); e != Err::None) return error(e);
        return telemetry(device_.self().key, lpp.data(), lpp.size());
    }
    if (len < 36) return error(Err::Unsupported);
    Sending s;
    requestSent(device_.requestTelemetry(PublicKey::fromBytes(f + 4), s), s);
}

// 24 <tag 4> <auth 4> <flags> <hashes>: the repeaters to go through, out and back, each 1 << (flags & 3) bytes
// (Q479). Upstream's guards: a hash at least (and no more than a packet holds, which a frame never is), then
// whole hashes, at most 64 of them. SENT is always direct and gives the app its own tag back.
void Companion::tracePath(const uint8_t* f, size_t len) {
    if (len <= 10 || len - 10 >= 179) return error(Err::Unsupported);
    size_t n = len - 10;
    uint8_t hashSize = f[9] & 3;
    if (n % (size_t{1} << hashSize) != 0 || (n >> hashSize) > 64) return error(Err::IllegalArg);
    uint32_t tag = get32(f + 1);
    Sending s;
    if (Err e = device_.tracePath(tag, get32(f + 5), f[9], f + 10, n, s); e != Err::None) return error(e);
    sent(false, tag, s.timeoutMs);
}

void Companion::telemetry(const PublicKey& key, const uint8_t* lpp, size_t len) {
    uint8_t r[kMaxFrame] = {kPushTelemetryResponse, 0};
    memcpy(r + 2, key.data(), 6);
    reply(r, append(r, 8, lpp, len));
}

void Companion::telemetryResponse(const PublicKey& key, const uint8_t* lpp, size_t len) {
    if (connected_) telemetry(key, lpp, len);
}

void Companion::binaryResponse(uint32_t tag, const uint8_t* data, size_t len) {
    if (!connected_) return;
    uint8_t r[kMaxFrame] = {kPushBinaryResponse, 0};
    put32(r + 2, tag);
    reply(r, append(r, 6, data, len));
}

void Companion::strayResponse(const uint8_t* response, size_t len) {
    if (!connected_) return;
    uint8_t r[kMaxFrame] = {kPushBinaryResponse, 0};
    reply(r, append(r, 2, response, len));
}

// 3E <slot> <path_len> [<path>] <type 2> <data>, checked in upstream's order (Q433).
void Companion::channelData(const uint8_t* f, size_t len) {
    if (len < 4) return error(Err::IllegalArg);
    uint8_t pathLen = f[2];
    size_t bytes = 0;
    if (pathLen != kPathUnknown && !pathBytes(pathLen, bytes)) return error(Err::IllegalArg);
    size_t at = 3 + bytes;
    if (len < at + 2) return error(Err::IllegalArg);  // upstream reads the path and type past the frame (quirk 2)
    if (f[1] >= kMaxChannels) return error(Err::NotFound);
    uint16_t type = static_cast<uint16_t>(f[at] | f[at + 1] << 8);
    if (type == 0) return error(Err::IllegalArg);  // reserved
    size_t n = len - at - 2;
    if (n > kMaxChannelData) return error(Err::IllegalArg);
    if (Err e = device_.sendChannelData(f[1], pathLen, f + 3, type, f + at + 2, n); e != Err::None) return error(e);
    ok();
}

void Companion::channelDataHeard(uint8_t channelIndex, uint8_t pathLen, float snr, uint16_t dataType,
                                 const uint8_t* data, size_t len) {
    if (len > kMaxFrame - 9) return;  // as upstream: its frame couldn't hold it
    Received m;
    m.channel = true;
    m.channelIndex = channelIndex;
    m.pathLen = pathLen;
    m.snr = snr;
    m.data = true;
    m.dataType = dataType;
    m.text.assign(reinterpret_cast<const char*>(data), len);
    received(m);
}

void Companion::controlHeard(float snr, int8_t rssi, uint8_t pathLen, const uint8_t* payload, size_t len) {
    if (!connected_ || len + 4 > kMaxFrame) return;  // as upstream: never queued; too long for a frame, dropped
    uint8_t r[kMaxFrame] = {kPushControlData, static_cast<uint8_t>(snrQuarterDb(snr)), static_cast<uint8_t>(rssi),
                            pathLen};
    reply(r, append(r, 4, payload, len));
}

// 38 <kind>: 0 core, 1 radio, 2 packets (Q436).
void Companion::getStats(uint8_t type) {
    if (type > 2) return error(Err::IllegalArg);
    Statistics s;
    if (Err e = device_.statistics(s); e != Err::None) return error(e);
    uint8_t r[30] = {kStats, type};
    size_t n = 2;
    auto put = [&](uint32_t v, size_t bytes) {
        for (size_t i = 0; i < bytes; ++i) r[n++] = static_cast<uint8_t>(v >> (8 * i));
    };
    if (type == 0) {
        put(device_.batteryMv(), 2);
        put(s.uptimeS, 4);
        put(s.errFlags, 2);
        put(s.queued, 1);
    } else if (type == 1) {
        put(static_cast<uint16_t>(s.noiseFloor), 2);
        put(static_cast<uint8_t>(s.lastRssi), 1);
        put(static_cast<uint8_t>(snrQuarterDb(s.lastSnr)), 1);
        put(s.txAirS, 4);
        put(s.rxAirS, 4);
    } else {
        for (uint32_t v : {s.recv, s.sent, s.sentFlood, s.sentDirect, s.recvFlood, s.recvDirect, s.recvErrors}) put(v, 4);
    }
    reply(r, n);
}

// 36 00 [<key 16>]: the override set, or cleared when shorter, and scoped again; 36 01: unscoped (Q439).
void Companion::floodScopeKey(const uint8_t* f, size_t len) {
    if (len < 2 || f[1] > 1) return error(Err::Unsupported);
    if (f[1] == 1) {
        scope_.unscoped = true;
        return ok();
    }
    if (len >= 2 + sizeof scope_.key)
        memcpy(scope_.key, f + 2, sizeof scope_.key);
    else
        memset(scope_.key, 0, sizeof scope_.key);
    scope_.unscoped = false;
    ok();
}

// 3F <name 31> <key 16>, the name ended by a zero within its 31 bytes; anything shorter: no scope (Q439).
void Companion::setDefaultScope(const uint8_t* f, size_t len) {
    FloodScope scope;
    if (len >= 1 + 31 + sizeof scope.key) {
        // As upstream's strlen: an empty name, or one not ended within its field, is refused.
        const void* end = memchr(f + 1, 0, 31);
        if (end == nullptr || end == f + 1) return error(Err::IllegalArg);
        scope.name.assign(reinterpret_cast<const char*>(f + 1), static_cast<const uint8_t*>(end) - (f + 1));
        memcpy(scope.key, f + 32, sizeof scope.key);
    }
    if (Err e = device_.setDefaultScope(scope); e != Err::None) return error(e);
    ok();
}

void Companion::getDefaultScope() {
    FloodScope s = device_.defaultScope();
    uint8_t r[1 + 31 + sizeof s.key] = {kDefaultFloodScope};
    if (s.name.empty()) return reply(r, 1);  // none
    putPadded(r + 1, 31, s.name);
    memcpy(r + 32, s.key, sizeof s.key);
    reply(r, sizeof r);
}

// 26 <manual add> [<telemetry modes> [<advert location policy> [<multi-acks>]]]: the device's own settings,
// taken only when they ask for what it does already, as SELF_INFO tells it (Q423).
void Companion::otherParams(const uint8_t* f, size_t len) {
    if (len < 2) return error(Err::Unsupported);  // upstream reads byte 1 past the frame
    const uint8_t does[] = {0, kTelemetryModes, static_cast<uint8_t>(device_.self().sharesPosition ? 1 : 0), 0};
    for (size_t i = 1; i < len && i <= std::size(does); ++i)
        if (f[i] != does[i - 1]) return error(Err::Unsupported);
    ok();
}

// 42 <command, 2 bytes at least>: run on the device (Q431), its reply cut to upstream's.
// Upstream keeps the first 31 bytes (MyMesh.cpp:1259-1265); here they end on a whole UTF-8 character, and
// at a NUL as upstream's C string does.
void Companion::setName(const uint8_t* f, size_t len) {
    std::string name(reinterpret_cast<const char*>(f + 1), len - 1);
    name = name.substr(0, name.find('\0'));
    if (name.size() > kMaxNameBytes) {
        size_t n = kMaxNameBytes;
        while (n > 0 && (static_cast<uint8_t>(name[n]) & 0xC0) == 0x80) --n;  // not inside a character
        name.resize(n);
    }
    if (name.empty()) return error(Err::IllegalArg);
    if (Err e = device_.setName(name); e != Err::None) return error(e);
    ok();
}

void Companion::runCli(const uint8_t* f, size_t len) {
    if (len < 3) return error(Err::Unsupported);
    std::string answer;
    std::string command(reinterpret_cast<const char*>(f + 1), len - 1);
    if (Err e = device_.runCli(command, answer); e != Err::None) return error(e);
    uint8_t r[1 + kMaxCliReply] = {kCliReply};
    size_t n = std::min(answer.size(), kMaxCliReply);
    memcpy(r + 1, answer.data(), n);
    reply(r, 1 + n);
}

void Companion::delivered(uint32_t id, uint32_t roundTripMs) {
    for (auto it = sends_.begin(); it != sends_.end(); ++it) {
        if (it->id != id) continue;
        uint8_t r[9] = {kPushSendConfirmed};
        put32(r + 1, it->ack);
        put32(r + 5, roundTripMs);
        sends_.erase(it);  // once, as upstream
        if (connected_) reply(r, sizeof r);
        return;
    }
}

void Companion::failed(uint32_t id) {
    for (auto it = sends_.begin(); it != sends_.end(); ++it)
        if (it->id == id) {
            sends_.erase(it);  // nothing goes to the app: it gives up by itself at the timeout SENT gave
            return;
        }
}

void Companion::received(const Received& m) {
    queue_.push_back(m);
    if (queue_.size() > kQueue) {  // the oldest goes (Q327)
        queue_.pop_front();
        ++stats_.dropped;
    }
    if (connected_) {
        uint8_t r[1] = {kPushMsgWaiting};
        reply(r, 1);
    }
}

void Companion::syncNext() {
    if (queue_.empty()) {
        uint8_t r[1] = {kNoMoreMessages};
        return reply(r, 1);
    }
    Received m = queue_.front();
    queue_.pop_front();
    if (m.data) return channelDataFrame(m);
    // Made now, in the format the app last asked for: upstream makes it when the message arrives.
    uint8_t r[kMaxFrame];
    size_t n = 0;
    bool v3 = appVersion_ >= 3;
    if (m.channel) {
        r[n++] = v3 ? kChannelMsgRecvV3 : kChannelMsgRecv;
        if (v3) {
            r[n++] = static_cast<uint8_t>(snrQuarterDb(m.snr));
            r[n++] = 0;
            r[n++] = 0;
        }
        r[n++] = m.channelIndex;
    } else {
        r[n++] = v3 ? kContactMsgRecvV3 : kContactMsgRecv;
        if (v3) {
            r[n++] = static_cast<uint8_t>(snrQuarterDb(m.snr));
            r[n++] = 0;
            r[n++] = 0;
        }
        memcpy(r + n, m.senderPrefix, 6);
        n += 6;
    }
    r[n++] = m.pathLen;
    r[n++] = m.roomPost ? static_cast<uint8_t>(kTxtSigned) : m.txtType;
    put32(r + n, m.timestamp);
    n += 4;
    if (m.roomPost) {  // the author, before the text (upstream's queueMessage, MyMesh.cpp:555)
        memcpy(r + n, m.author, 4);
        n += 4;
    }
    size_t t = std::min(m.text.size(), sizeof r - n);
    memcpy(r + n, m.text.data(), t);
    reply(r, n + t);
}

// CHANNEL_DATA_RECV: one form, whatever the app's version.
void Companion::channelDataFrame(const Received& m) {
    uint8_t r[kMaxFrame] = {kChannelDataRecv, static_cast<uint8_t>(snrQuarterDb(m.snr)), 0, 0, m.channelIndex, m.pathLen,
                            static_cast<uint8_t>(m.dataType & 0xFF), static_cast<uint8_t>(m.dataType >> 8),
                            static_cast<uint8_t>(m.text.size())};
    reply(r, append(r, 9, reinterpret_cast<const uint8_t*>(m.text.data()), m.text.size()));
}

void Companion::advertHeard(const PublicKey& key) {
    if (!connected_) return;
    uint8_t r[33] = {kPushAdvert};
    memcpy(r + 1, key.data(), PublicKey::kSize);
    reply(r, sizeof r);
}

void Companion::pathUpdated(const PublicKey& key) {
    if (!connected_) return;
    uint8_t r[33] = {kPushPathUpdated};
    memcpy(r + 1, key.data(), PublicKey::kSize);
    reply(r, sizeof r);
}

// Upstream's newer form for every server, rooms too (Q464): 85 <is admin> <key 6> <the server's clock 4>
// <ACL permissions> <firmware level>, 14 bytes. A refusal by answer: 86 00 <key 6>.
void Companion::loginAnswer(const LoginAnswer& a) {
    if (!connected_) return;  // the app asks again when it comes back
    uint8_t r[14] = {a.ok ? kPushLoginSuccess : kPushLoginFail, static_cast<uint8_t>(a.ok && a.admin ? 1 : 0)};
    memcpy(r + 2, a.key.data(), 6);
    if (!a.ok) return reply(r, 8);
    put32(r + 8, a.serverClock);
    r[12] = a.permissions;
    r[13] = a.firmwareLevel;
    reply(r, sizeof r);
}

void Companion::loginResult(const PublicKey& key, bool ok, uint8_t permissions) {
    LoginAnswer a;
    a.key = key;
    a.ok = ok;
    a.permissions = permissions;
    a.admin = (permissions & 3) == 3;  // the role in bits 0-1, 3 admin
    loginAnswer(a);
}

void Companion::statusResponse(const PublicKey& key, const uint8_t* stats, size_t len) {
    if (!connected_) return;
    uint8_t r[kMaxFrame] = {kPushStatusResponse, 0};
    memcpy(r + 2, key.data(), 6);
    reply(r, append(r, 8, stats, len));
}

// 89 00 <hash bytes> <flags> <tag 4> <auth 4> <hashes> <an SNR x4 per hop> <ours x4 for the last hop>: a hop per
// hash, as upstream counts them (PROTOCOL.md 3.14); longer than a frame, it isn't pushed.
void Companion::traceData(const TraceData& t) {
    size_t n = t.hashLen, hops = n >> (t.flags & 3);
    if (!connected_ || n > sizeof t.hashes || 12 + n + hops + 1 > kMaxFrame) return;
    uint8_t r[kMaxFrame] = {kPushTraceData, 0, t.hashLen, t.flags};
    put32(r + 4, t.tag);
    put32(r + 8, t.authCode);
    memcpy(r + 12, t.hashes, n);
    memcpy(r + 12 + n, t.snrs, hops);
    r[12 + n + hops] = static_cast<uint8_t>(snrQuarterDb(t.lastSnr));
    reply(r, 12 + n + hops + 1);
}

// 8D 00 <key 6> <out length> <out> <in length> <in>: the lengths encoded, their bytes as GET_ADVERT_PATH's.
void Companion::pathDiscovered(const PublicKey& key, uint8_t outLen, const uint8_t* out, uint8_t inLen,
                               const uint8_t* in) {
    size_t outBytes = 0, inBytes = 0;
    if (!connected_ || !pathBytes(outLen, outBytes) || !pathBytes(inLen, inBytes)) return;  // as upstream: dropped
    uint8_t r[8 + 2 * (1 + 64)] = {kPushPathDiscoveryResponse, 0};
    memcpy(r + 2, key.data(), 6);
    size_t n = 8;
    r[n++] = outLen;
    if (outBytes) memcpy(r + n, out, outBytes);
    n += outBytes;
    r[n++] = inLen;
    if (inBytes) memcpy(r + n, in, inBytes);
    n += inBytes;
    reply(r, n);
}

// Every packet heard, as the radio gave it (Q480). As upstream, only to a connected app and never queued; one
// that wouldn't fit a frame isn't cut, it isn't pushed.
void Companion::rxLog(float snr, int8_t rssi, const uint8_t* raw, size_t len) {
    if (!connected_ || len + 3 > kMaxFrame) return;
    uint8_t r[kMaxFrame] = {kPushLogRxData, static_cast<uint8_t>(snrQuarterDb(snr)), static_cast<uint8_t>(rssi)};
    reply(r, append(r, 3, raw, len));
}

}  // namespace roro::companion
