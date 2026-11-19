#include "companion.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sha256.h"

namespace roro::companion {

namespace {

constexpr size_t kAppSends = 4;  // the app's private messages remembered, for its retries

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

int8_t snrQuarterDb(float snr) {
    float q = std::round(snr * 4);
    return static_cast<int8_t>(std::max(-128.0f, std::min(127.0f, q)));
}

}  // namespace

uint32_t Companion::ackCode(uint32_t timestamp, uint8_t attempt, const std::string& text, const uint8_t senderKey[32]) {
    uint8_t head[5];
    put32(head, timestamp);
    head[4] = attempt & 3;
    roro::Sha256 sha;
    sha.update(head, sizeof head);
    sha.update(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    sha.update(senderKey, 32);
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
    if (!on) {  // a list being sent goes with the phone; messages stay for its return
        stream_.clear();
        streamPos_ = 0;
        streamEndDue_ = false;
    }
}

void Companion::handle(const uint8_t* f, size_t len) {
    if (len == 0) return;
    if (len > kMaxFrame) {  // as upstream: a frame that long is dropped, unanswered
        ++stats_.dropped;
        return;
    }
    ++stats_.framesIn;
    command_ = f[0];
    switch (f[0]) {
        case kDeviceQuery:
            if (len < 2) break;
            appVersion_ = f[1];
            return deviceInfo();
        case kAppStart:
            if (len < 8) break;
            stream_.clear();  // as upstream: a list being sent is abandoned
            streamPos_ = 0;
            streamEndDue_ = false;
            return selfInfo();
        case kGetContacts:
            if (streaming()) return error(Err::BadState);
            return startContacts(len >= 5 ? get32(f + 1) : 0);
        case kRemoveContact:
            if (len < 33) return error(Err::IllegalArg);
            if (Err e = device_.removeContact(f + 1); e != Err::None) return error(e);
            return ok();
        case kResetPath:
            if (len < 33) break;
            if (Err e = device_.resetPath(f + 1); e != Err::None) return error(e);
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
        case kAddUpdateContact: {  // only a known node's favourite flag is taken (Q336): the rest is the device's
            if (len < 36) break;
            for (const Contact& c : device_.contacts())
                if (memcmp(c.key, f + 1, 32) == 0) {
                    bool favourite = (f[34] & 0x01) != 0;
                    if (favourite == ((c.flags & 0x01) != 0)) return error(Err::Unsupported);  // another change
                    if (Err e = device_.setFavourite(f + 1, favourite); e != Err::None) return error(e);
                    return ok();
                }
            return error(Err::Unsupported);  // a new contact: the list is the nodes heard (Q326)
        }
        case kSendLogin: {  // 1A <key 32> <password>: SENT, its tag the key's first 4 bytes, as upstream
            if (len < 33) break;
            Sending s;
            std::string password(reinterpret_cast<const char*>(f + 33), len - 33);
            if (Err e = device_.login(f + 1, password, s); e != Err::None) return error(e);
            uint8_t r[10] = {kSent};
            r[1] = s.flood ? 1 : 0;
            memcpy(r + 2, f + 1, 4);
            put32(r + 6, s.timeoutMs);
            return reply(r, sizeof r);
        }
        case kHasConnection:
            if (len < 33) break;
            return device_.loggedIn(f + 1) ? ok() : error(Err::NotFound);
        case kLogout:
            if (len < 33) break;
            device_.logout(f + 1);
            return ok();
        case kGetContactByKey: {  // upstream reads the key unguarded; a short frame finds nothing here
            if (len < 33) return error(Err::NotFound);
            for (const Contact& c : device_.contacts())
                if (memcmp(c.key, f + 1, 32) == 0) return contactFrame(c);
            return error(Err::NotFound);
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
        default:
            break;
    }
    // Anything else: not a command we take (Q324), its frame too short, or one the device keeps to itself
    // (the key, Q306; the radio settings, the name and position, which Settings own, Q323).
    error(Err::Unsupported);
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
    r[80] = 0;  // the companion doesn't repeat (roles: M7)
    r[81] = 0;  // 1-byte path hashes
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
    memcpy(r + 4, s.key, 32);
    put32(r + 36, s.sharesPosition ? static_cast<uint32_t>(s.lat) : 0);
    put32(r + 40, s.sharesPosition ? static_cast<uint32_t>(s.lon) : 0);
    r[44] = 0;  // multi-acks: no
    r[45] = s.sharesPosition ? 1 : 0;  // advert_loc_policy
    r[46] = 0;  // telemetry: none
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
    std::vector<Contact> all = device_.contacts();
    uint8_t r[5] = {kContactsStart};
    put32(r + 1, static_cast<uint32_t>(all.size()));  // as upstream: all of them, not those that pass `since`
    reply(r, sizeof r);
    stream_.clear();
    streamPos_ = 0;
    streamNewest_ = 0;
    for (auto& c : all)
        if (c.lastmod > since) stream_.push_back(c);
    streamEndDue_ = true;
}

void Companion::contactFrame(const Contact& c) {
    uint8_t r[148] = {kContact};
    memcpy(r + 1, c.key, 32);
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

bool Companion::poll() {
    if (streamPos_ < stream_.size()) {
        const Contact& c = stream_[streamPos_++];
        streamNewest_ = std::max(streamNewest_, c.lastmod);
        contactFrame(c);
        return true;
    }
    if (streamEndDue_) {
        streamEndDue_ = false;
        stream_.clear();
        streamPos_ = 0;
        uint8_t r[5] = {kEndOfContacts};
        put32(r + 1, streamNewest_);
        reply(r, sizeof r);
        return true;
    }
    return false;
}

void Companion::sendTxt(const uint8_t* f, size_t len) {
    uint8_t txtType = f[1];
    if (txtType != 0) return error(Err::Unsupported);  // plain text only: no remote commands (M7)
    uint32_t timestamp = get32(f + 3);
    const uint8_t* prefix = f + 7;
    std::string text(reinterpret_cast<const char*>(f + 13), len - 13);
    if (text.size() > kMaxText) return error(Err::TableFull);  // what upstream answers a text too long with

    auto sendReply = [this](const AppSend& s) {
        uint8_t r[10] = {kSent};
        r[1] = s.flood ? 1 : 0;
        put32(r + 2, s.ack);
        put32(r + 6, s.timeoutMs);
        reply(r, sizeof r);
    };
    // The app's retry of a message the node is still trying (or has delivered): the same answer.
    for (const AppSend& s : sends_)
        if (s.timestamp == timestamp && memcmp(s.prefix, prefix, 6) == 0) return sendReply(s);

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
    sendReply(s);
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
    r[n++] = m.roomPost ? 2 : 0;  // TXT_TYPE_SIGNED_PLAIN, or TXT_TYPE_PLAIN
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

void Companion::loginResult(const uint8_t key[32], bool ok, uint8_t permissions) {
    if (!connected_) return;  // the app asks again when it comes back
    uint8_t r[8] = {ok ? kPushLoginSuccess : kPushLoginFail, ok ? permissions : static_cast<uint8_t>(0)};
    memcpy(r + 2, key, 6);  // as upstream's older form: the app takes it from any server
    reply(r, sizeof r);
}

void Companion::advertHeard(const uint8_t key[32]) {
    if (!connected_) return;
    uint8_t r[33] = {kPushAdvert};
    memcpy(r + 1, key, 32);
    reply(r, sizeof r);
}

void Companion::pathUpdated(const uint8_t key[32]) {
    if (!connected_) return;
    uint8_t r[33] = {kPushPathUpdated};
    memcpy(r + 1, key, 32);
    reply(r, sizeof r);
}

}  // namespace roro::companion
