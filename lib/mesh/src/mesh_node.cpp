#include "mesh_node.h"

#include <algorithm>
#include <cstring>

namespace roro::mesh {

static_assert(PUB_KEY_SIZE == PublicKey::kSize, "upstream's keys are PublicKey's 32 bytes");
// The largest that upstream's createDatagram and createAnonDatagram take, after a 4-byte tag (or the CLI
// reply's 5-byte header); one more byte and no packet is made.
static_assert(5 + MeshNode::kMaxCliReply + CIPHER_MAC_SIZE + CIPHER_BLOCK_SIZE - 1 == MAX_PACKET_PAYLOAD);
static_assert(MeshNode::kMaxCliReply < 169 - 5, "upstream's reply buffer (PATCHES.md), with its NUL");
static_assert(4 + MeshNode::kMaxRequest + CIPHER_MAC_SIZE + CIPHER_BLOCK_SIZE - 1 == MAX_PACKET_PAYLOAD);
static_assert(4 + MeshNode::kMaxAnonRequest + 1 + PUB_KEY_SIZE + CIPHER_BLOCK_SIZE - 1 == MAX_PACKET_PAYLOAD);
// A telemetry answer to a flood request goes back in a PATH, beside the way it came (64 bytes at most).
static_assert(MAX_PATH_SIZE + 4 + MeshNode::kMaxTelemetry + 5 <= MAX_PACKET_PAYLOAD - 2 - CIPHER_BLOCK_SIZE);

namespace {

constexpr uint8_t kReqStatus = 0x01;  // upstream's REQ_TYPE_GET_STATUS (companion_radio/MyMesh.h)
constexpr uint8_t kReqTelemetry = 0x03;  // upstream's REQ_TYPE_GET_TELEMETRY_DATA (companion_radio/MyMesh.h)
constexpr uint8_t kRoleMask = 0x03, kRoleAdmin = 0x03;  // upstream's PERM_ACL_ROLE_MASK, PERM_ACL_ADMIN (ClientACL.h)
constexpr size_t kMaxChannelDataHeard = 167;  // what upstream's companion hands its app (MAX_CHANNEL_DATA_LENGTH)

// Where the payload of an advert's raw bytes starts (Q481), or 0 when they aren't an advert that parses: the
// header (version 1), its transport codes when its route has them, the path, then a payload with the key, the
// timestamp and the signature at least, and no more than a packet's. Upstream's Packet::readFrom checks less,
// and would read past bytes this short.
size_t advertPayload(const uint8_t* raw, size_t len) {
    if (!raw || len < 2 || len > MAX_TRANS_UNIT) return 0;
    uint8_t header = raw[0];
    if (((header >> PH_TYPE_SHIFT) & PH_TYPE_MASK) != PAYLOAD_TYPE_ADVERT) return 0;
    if (((header >> PH_VER_SHIFT) & PH_VER_MASK) > PAYLOAD_VER_1) return 0;
    uint8_t route = header & PH_ROUTE_MASK;
    size_t i = 1 + (route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT ? 4 : 0);
    if (i >= len) return 0;
    uint8_t pathLen = raw[i++];
    if (!::mesh::Packet::isValidPathLen(pathLen)) return 0;
    i += static_cast<size_t>(pathLen & 63) * ((pathLen >> 6) + 1);
    if (i + PUB_KEY_SIZE + 4 + SIGNATURE_SIZE > len || len - i > MAX_PACKET_PAYLOAD) return 0;
    return i;
}

// `len` bytes of `text` at most, not cutting a UTF-8 character.
size_t utf8Prefix(const std::string& text, size_t len) {
    if (text.size() <= len) return text.size();
    while (len > 0 && (static_cast<uint8_t>(text[len]) & 0xC0) == 0x80) --len;
    return len;
}

}  // namespace

namespace detail {

bool HostRadio::push(const uint8_t* data, size_t len, float rssi, float snr) {
    if (queue_.size() >= kQueue || len == 0 || len > sizeof(Frame::data)) return false;
    Frame f;
    f.len = static_cast<uint8_t>(len);
    f.rssi = rssi;
    f.snr = snr;
    std::memcpy(f.data, data, len);
    queue_.push_back(f);
    return true;
}

int HostRadio::recvRaw(uint8_t* bytes, int sz) {
    if (queue_.empty()) return 0;
    const Frame& f = queue_.front();
    int n = std::min<int>(f.len, sz);
    std::memcpy(bytes, f.data, n);
    lastRssi_ = f.rssi;
    lastSnr_ = f.snr;
    queue_.pop_front();
    return n;
}

}  // namespace detail

MeshNode::MeshNode(Host& host, Listener& listener)
    : detail::Parts(host), BaseChatMesh(radio, clock, rng, rtc, pool, tables), host_(host), listener_(listener) {}

void MeshNode::begin(const ::mesh::LocalIdentity* identity) {
    // An identity of its own, which upstream needs to tell packets for it from the rest: the device's
    // (M5), or one made for this start and never sent, which nobody can address (M4, Q288).
    self_id = identity ? *identity : ::mesh::LocalIdentity(&rng);
    Mesh::begin();
    setChannels({publicChannel()});
}

void MeshNode::setChannels(const std::vector<ChannelSpec>& channels) {
    channels_.assign(channels.begin(), channels.begin() + std::min(channels.size(), kMaxChannels));
    for (size_t i = 0; i < kMaxChannels; ++i) {
        ChannelDetails d;
        std::memset(&d, 0, sizeof d);  // an empty name: a free slot, which upstream skips
        if (i < channels_.size()) {
            std::memcpy(d.channel.secret, channels_[i].secret, 16);  // the other 16 bytes stay zero, as upstream has them
            ::mesh::Utils::sha256(d.channel.hash, sizeof d.channel.hash, d.channel.secret, 16);
            std::strncpy(d.name, channels_[i].name.c_str(), sizeof d.name - 1);
        }
        setChannel(static_cast<int>(i), d);
    }
}

bool MeshNode::advertise(bool flood, const std::string& name, bool hasPosition, double lat, double lon) {
    ::mesh::Packet* pkt = hasPosition ? createSelfAdvert(name.c_str(), lat, lon) : createSelfAdvert(name.c_str());
    if (!pkt) return false;
    if (flood) floodOwn(pkt);
    else sendZeroHop(pkt);
    return true;
}

void MeshNode::floodOwn(::mesh::Packet* pkt, uint32_t delayMillis) {
    sendFlood(pkt, delayMillis, static_cast<uint8_t>(pathHashMode_ + 1));
}

void MeshNode::sendFloodScoped(const ContactInfo&, ::mesh::Packet* pkt, uint32_t delayMillis) {
    floodOwn(pkt, delayMillis);
}

void MeshNode::sendFloodScoped(const ::mesh::GroupChannel&, ::mesh::Packet* pkt, uint32_t delayMillis) {
    floodOwn(pkt, delayMillis);
}

bool MeshNode::receive(const uint8_t* data, size_t len, float rssi, float snr) {
    if (!radio.push(data, len, rssi, snr)) {
        ++counters_.dropped;
        return false;
    }
    return true;
}

void MeshNode::loop() {
    // Upstream reads one packet a pass; each pass also runs its timers.
    do {
        BaseChatMesh::loop();
        importPending_ = false;  // looped back at the end of the first pass, if it was taken
    } while (radio.pending());
    pumpDirect();
}

uint32_t MeshNode::sendChannel(uint8_t channel, const std::string& name, const std::string& text, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return 0u;
    };
    ChannelDetails d;
    if (channel >= channels_.size() || !getChannel(channel, d)) return fail("no such channel");
    std::string body = name + ": " + text;
    if (text.empty()) return fail("nothing to send");
    if (body.size() > kMaxText) return fail("too long: 160 bytes with the name");
    uint8_t temp[5 + kMaxText];
    uint32_t timestamp = getRTCClock()->getCurrentTimeUnique();
    std::memcpy(temp, &timestamp, 4);
    temp[4] = 0;  // plain text
    std::memcpy(temp + 5, body.data(), body.size());
    ::mesh::Packet* pkt = createGroupDatagram(PAYLOAD_TYPE_GRP_TXT, d.channel, temp, 5 + body.size());
    if (!pkt) return fail("no packet free: try again");
    OwnPost post{nextId_++, {}, false};
    pkt->calculatePacketHash(post.hash);
    posts_.push_back(post);
    if (posts_.size() > 8) posts_.pop_front();
    floodOwn(pkt);
    listener_.onSendUpdate({post.id, SendState::Sent, 0});
    return post.id;
}

uint32_t MeshNode::sendDirect(const PublicKey& key, const std::string& text, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return 0u;
    };
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c) return fail("not a node heard advertising");
    if (c->type != ADV_TYPE_CHAT && c->type != ADV_TYPE_ROOM) return fail("only chat nodes and rooms take private messages");
    if (text.empty()) return fail("nothing to send");
    if (text.size() > kMaxText) return fail("too long: 160 bytes at most");
    if (dms_.size() >= 8) return fail("8 private messages are waiting already");
    PendingDm dm;
    dm.id = nextId_++;
    dm.key = key;
    dm.text = text;
    dm.timestamp = getRTCClock()->getCurrentTimeUnique();
    dm.attempt = 0;
    dms_.push_back(dm);  // loop() sends it: the caller first keeps it under its id
    return dm.id;
}

OwnMarks mergeOwnMarks(OwnMarks now, OwnMarks known, bool favouriteChosen, bool permissionsChosen) {
    OwnMarks out;
    out.favourite = favouriteChosen ? now.favourite : known.favourite;
    out.since = std::max(now.since, known.since);
    out.permissions = permissionsChosen ? now.permissions : known.permissions;
    return out;
}

void MeshNode::stop() {
    while (!dms_.empty()) finishFront(SendState::Failed);
}

void MeshNode::finishFront(SendState state) {
    PendingDm dm = dms_.front();
    dms_.pop_front();
    inFlight_ = acked_ = false;
    listener_.onSendUpdate({dm.id, state, dm.attempt});
}

// The front private message: its ACK in, its time up, or its turn.
void MeshNode::pumpDirect() {
    if (dms_.empty()) return;
    if (inFlight_ && acked_) {
        finishFront(SendState::Delivered);
        return pumpDirect();
    }
    if (inFlight_ && millisHasNowPassed(dmDeadline_)) {  // no ACK in time
        inFlight_ = false;
        PendingDm& dm = dms_.front();
        ContactInfo* c = lookupContactByPubKey(dm.key.data(), PUB_KEY_SIZE);
        if (c && c->out_path_len != OUT_PATH_UNKNOWN) resetPathTo(*c);  // the route failed: flood next
        if (++dm.attempt >= kAttempts) {
            --dm.attempt;
            finishFront(SendState::Failed);
            return pumpDirect();
        }
    }
    if (inFlight_) return;
    PendingDm& dm = dms_.front();
    ContactInfo* c = listed(dm.key.data());  // forgotten while it waited: it fails
    uint32_t timeout = 0;
    if (!c || sendMessage(*c, dm.timestamp, dm.attempt, dm.text.c_str(), expectedAck_, timeout) == MSG_SEND_FAILED) {
        finishFront(SendState::Failed);
        return pumpDirect();
    }
    inFlight_ = true;
    dmDeadline_ = futureMillis(static_cast<int>(timeout));
    listener_.onSendUpdate({dm.id, SendState::Sent, dm.attempt});
}

ContactInfo* MeshNode::processAck(const uint8_t* data) {
    if (!inFlight_ || dms_.empty() || std::memcmp(data, &expectedAck_, 4) != 0) return nullptr;
    acked_ = true;  // loop() says Delivered
    return lookupContactByPubKey(dms_.front().key.data(), PUB_KEY_SIZE);
}

bool MeshNode::seen(const uint8_t* key, uint32_t timestamp) {
    for (const Seen& s : seenDms_)
        if (s.timestamp == timestamp && std::memcmp(s.key, key, sizeof s.key) == 0) return true;
    Seen s;
    std::memcpy(s.key, key, sizeof s.key);
    s.timestamp = timestamp;
    seenDms_.push_back(s);
    if (seenDms_.size() > 16) seenDms_.pop_front();
    return false;
}

DirectMessage MeshNode::messageOf(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp,
                                 const char* text) const {
    DirectMessage m;
    m.node = PublicKey::fromBytes(from.id.pub_key);
    m.nodeName = from.name;
    m.senderTimestamp = timestamp;
    m.heardUtc = host_.utc();
    m.rssi = static_cast<int16_t>(radio.getLastRSSI());
    m.snr = radio.getLastSNR();
    m.hops = pkt->getPathHashCount();
    m.direct = pkt->isRouteDirect();
    m.text = text;
    return m;
}

// What a node sends comes from the list, or from a transient slot (a node asked anonymously, Q434),
// whose messages and commands are dropped: they would put a node on screen that isn't on the list.
// Upstream ACKs a message all the same.
void MeshNode::onMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) {
    if (!listed(from.id.pub_key) || seen(from.id.pub_key, timestamp)) return;  // a retry
    listener_.onDirectMessage(messageOf(from, pkt, timestamp, text));
}

// A room's post (Q339): upstream has already ACKed it and moved the room's "since" past it.
void MeshNode::onSignedMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp,
                                   const uint8_t* author, const char* text) {
    if (!listed(from.id.pub_key) || seen(from.id.pub_key, timestamp)) return;  // pushed again: our ACK was lost
    DirectMessage m = messageOf(from, pkt, timestamp, text);
    m.roomPost = true;
    std::memcpy(m.author, author, sizeof m.author);
    listener_.onDirectMessage(m);
}

// CLI data (M7, Q427): a node's reply to a command, never run here.
void MeshNode::onCommandDataRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) {
    if (!listed(from.id.pub_key) || seen(from.id.pub_key, timestamp)) return;
    DirectMessage m = messageOf(from, pkt, timestamp, text);
    m.txtType = TXT_TYPE_CLI_DATA;
    listener_.onCliMessage(m);
}

// A command (Q428, Q429): run for a node allowed them, once, newest first; upstream sends `reply` back.
// Without the permission it is handed over as a message upstream's app would see, and gets no answer.
void MeshNode::onCLICommandRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text,
                                char* reply) {
    const ContactInfo* node = listed(from.id.pub_key);
    if (!node) return;
    if (!(node->flags & kPermCli)) {
        if (seen(from.id.pub_key, timestamp)) return;
        DirectMessage m = messageOf(*node, pkt, timestamp, text);
        m.txtType = TXT_TYPE_CLI_COMMAND;
        listener_.onCliMessage(m);
        return;
    }
    PublicKey key = PublicKey::fromBytes(from.id.pub_key);
    auto last = std::find_if(lastCommands_.begin(), lastCommands_.end(), [&](const LastCommand& l) { return l.key == key; });
    if (last == lastCommands_.end()) lastCommands_.push_back({key, timestamp});
    else if (timestamp <= last->timestamp) return;  // the same again is a retry, already answered; older, a replay
    else last->timestamp = timestamp;
    std::string answer = listener_.onCliCommand(recordOf(*node), text);
    size_t n = utf8Prefix(answer, kMaxCliReply);
    std::memcpy(reply, answer.data(), n);
    reply[n] = 0;
}

bool MeshNode::node(const PublicKey& key, NodeRecord& out) const {
    ContactInfo* c = const_cast<MeshNode*>(this)->lookupContactByPubKey(key.data(), PUB_KEY_SIZE);  // not const upstream
    if (!c || c->type == ADV_TYPE_NONE) return false;
    out = recordOf(*c);
    return true;
}

bool MeshNode::replayRisk(const ContactInfo& c) const {
    return (c.type == ADV_TYPE_REPEATER || c.type == ADV_TYPE_SENSOR) && host_.utc() == 0;
}

// Any node but a chat node (Q462): upstream's sendLogin picks the plaintext by the node's type, a room's with
// its "since", a repeater's or a sensor's the timestamp and the password alone (BaseChatMesh::sendLogin).
bool MeshNode::login(const PublicKey& key, const std::string& password, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    ContactInfo* c = listed(key.data());
    if (!c) return fail("not a node heard advertising");
    if (c->type == ADV_TYPE_CHAT) return fail("a chat node takes no login");
    if (replayRisk(*c)) return fail("no real time yet");
    uint32_t timeout = 0;
    if (sendLogin(*c, password.c_str(), timeout) == MSG_SEND_FAILED) return fail("no room to send it now");
    std::memcpy(pendingLogin_, key.data(), sizeof pendingLogin_);
    loginPending_ = true;
    return true;
}

// A node's answer to a login first, as upstream's companion takes it (PROTOCOL.md "For M7 step 2" 2.2): "OK"
// from an old server; RESP_SERVER_LOGIN_OK (0) after the server's clock, then the keep-alive byte, the
// is-admin byte, the permissions, 4 random bytes and the firmware level; anything else is a no. A wrong
// password gets no answer at all. Then the answer to a request waiting, by its tag (M7, Q426); anything else,
// a tag alone included, is handed over whole.
void MeshNode::onContactResponse(const ContactInfo& from, const uint8_t* data, uint8_t len) {
    PublicKey key = PublicKey::fromBytes(from.id.pub_key);
    if (loginPending_ && std::memcmp(pendingLogin_, from.id.pub_key, sizeof pendingLogin_) == 0) {
        loginPending_ = false;
        ContactInfo* c = listed(from.id.pub_key);
        LoginResult r;
        r.key = key;
        r.nodeType = c ? c->type : from.type;
        if (len >= 6 && std::memcmp(data + 4, "OK", 2) == 0) {
            r.ok = true;  // an old server's: nothing more in it
        } else if (len >= 5 && data[4] == 0) {
            r.ok = true;
            std::memcpy(&r.serverClock, data, 4);
            if (len >= 7) r.admin = (data[6] & 0x01) != 0;  // a room sends 2 for a guest
            if (len >= 8) r.permissions = data[7];
            if (len >= 13) r.firmwareLevel = data[12];
        }
        // Q466: a repeater this device administers stays on the full node list (24), saved as a favourite.
        if (r.ok && (r.admin || (r.permissions & kRoleMask) == kRoleAdmin) && c && c->type == ADV_TYPE_REPEATER &&
            !(c->flags & 0x01))
            setFavourite(key, true);
        listener_.onLogin(r);
        return;
    }
    uint32_t tag = 0;
    if (len >= 4) std::memcpy(&tag, data, 4);
    auto waiting = std::find_if(requests_.begin(), requests_.end(), [&](const PendingRequest& r) { return r.tag == tag; });
    if (len > 4 && waiting != requests_.end()) {
        ResponseKind kind = waiting->kind;
        requests_.erase(waiting);
        listener_.onResponse(key, tag, kind, data + 4, len - 4u);
        return;
    }
    listener_.onResponse(key, tag, ResponseKind::Unmatched, data, len);
}

uint8_t MeshNode::onContactRequest(const ContactInfo& from, uint32_t timestamp, const uint8_t* data, uint8_t len,
                                   uint8_t* reply) {
    // Telemetry only (Q432), to a node allowed base (Q424): location with it, environment never, less
    // what the request's inverse mask leaves out. Anyone else gets no answer at all, as upstream.
    const ContactInfo* node = listed(from.id.pub_key);  // a transient slot has no permissions
    if (len < 1 || data[0] != kReqTelemetry || !node || !(node->flags & kPermTelemetry)) return 0;
    uint8_t kinds = kTelemetryBase;
    if (node->flags & kPermLocation) kinds |= kTelemetryLocation;
    if (len >= 2) kinds = static_cast<uint8_t>(kinds & ~data[1]);
    if (!(kinds & kTelemetryBase)) return 0;
    size_t n = listener_.onTelemetryRequest(recordOf(*node), kinds, reply + 4, kMaxTelemetry);
    if (n == 0 || n > kMaxTelemetry) return 0;
    std::memcpy(reply, &timestamp, 4);  // the request's tag, reflected
    return static_cast<uint8_t>(4 + n);
}

bool MeshNode::sent(int result, uint32_t tag, uint32_t timeout, Sent& out, std::string* why) {
    if (result == MSG_SEND_FAILED) {
        if (why) *why = "no packet free: try again";
        return false;
    }
    out.flood = result == MSG_SEND_SENT_FLOOD;
    out.timeoutMs = timeout;
    out.tag = tag;
    return true;
}

void MeshNode::expect(uint32_t tag, ResponseKind kind) {
    requests_.push_back({tag, kind});
    if (requests_.size() > 8) requests_.pop_front();
}

bool MeshNode::sendCli(const PublicKey& key, uint8_t txtType, const std::string& text, Sent& out, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    ContactInfo* c = listed(key.data());
    if (!c) return fail("not a node in the list");
    if (replayRisk(*c)) return fail("no real time yet");
    if (txtType != TXT_TYPE_CLI_DATA && txtType != TXT_TYPE_CLI_COMMAND)
        return fail("a remote command is CLI data (1) or a CLI command (3)");
    if (text.empty()) return fail("nothing to send");
    if (text.size() > kMaxText) return fail("too long: 160 bytes at most");
    uint32_t timeout = 0;
    // The device's clock, strictly increasing, so that the node's replay check takes each one (Q427).
    int r = sendCommandData(*c, getRTCClock()->getCurrentTimeUnique(), 0, txtType, text.c_str(), timeout);
    return sent(r, 0, timeout, out, why);
}

bool MeshNode::request(const PublicKey& key, ResponseKind kind, const uint8_t* data, size_t len, Sent& out,
                       std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    ContactInfo* c = listed(key.data());
    if (!c) return fail("not a node in the list");
    if (replayRisk(*c)) return fail("no real time yet");
    if (len == 0) return fail("nothing to send");
    if (len > kMaxRequest) return fail("too long: 163 bytes at most");
    uint32_t tag = 0, timeout = 0;
    int r = sendRequest(*c, data, static_cast<uint8_t>(len), tag, timeout);
    if (!sent(r, tag, timeout, out, why)) return false;
    expect(tag, kind);
    return true;
}

bool MeshNode::requestTelemetry(const PublicKey& key, Sent& out, std::string* why) {
    // Upstream's layout: the type, the inverse mask (0: all it may give), 3 reserved bytes, then 4 random
    // ones so that the packet's hash is new.
    uint8_t data[9] = {kReqTelemetry, 0, 0, 0, 0};
    host_.random(data + 5, 4);
    return request(key, ResponseKind::Telemetry, data, sizeof data, out, why);
}

bool MeshNode::binaryRequest(const PublicKey& key, const uint8_t* data, size_t len, Sent& out, std::string* why) {
    return request(key, ResponseKind::Binary, data, len, out, why);
}

bool MeshNode::anonRequest(const PublicKey& key, const uint8_t* data, size_t len, Sent& out, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    if (len == 0) return fail("nothing to send");
    if (len > kMaxAnonRequest) return fail("too long: 132 bytes at most");
    // A node in the list is asked as itself; another goes into a transient slot, as upstream's companion
    // does: zero hop, so only a neighbour hears it, and never onto the list (Q326, Q434).
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c) {
        ContactInfo anon{};
        std::memcpy(anon.id.pub_key, key.data(), PUB_KEY_SIZE);
        anon.type = ADV_TYPE_NONE;
        anon.out_path_len = 0;
        anon.lastmod = getRTCClock()->getCurrentTime();
        addContact(anon);  // the slot least recently taken
        c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    }
    if (!c) return fail("not a node's key");  // all zeros: upstream never matches it
    uint32_t tag = 0, timeout = 0;
    int r = sendAnonReq(*c, data, static_cast<uint8_t>(len), tag, timeout);
    if (!sent(r, tag, timeout, out, why)) return false;
    expect(tag, ResponseKind::Anon);
    return true;
}

bool MeshNode::sendChannelData(uint8_t channel, uint8_t pathLen, const uint8_t* path, uint16_t dataType,
                               const uint8_t* data, size_t len, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    ChannelDetails d;
    if (channel >= channels_.size() || !getChannel(channel, d)) return fail("no such channel");
    if (dataType == 0) return fail("data type 0 is reserved");
    if (len > kMaxChannelData) return fail("too long: 165 bytes at most");
    uint8_t route[MAX_PATH_SIZE] = {};
    if (pathLen != OUT_PATH_UNKNOWN) {
        if (!::mesh::Packet::isValidPathLen(pathLen)) return fail("not a path");
        size_t bytes = static_cast<size_t>(pathLen & 63) * ((pathLen >> 6) + 1);
        if (bytes && !path) return fail("not a path");
        if (bytes) std::memcpy(route, path, bytes);
    }
    if (!sendGroupData(d.channel, route, pathLen, dataType, data, static_cast<int>(len)))
        return fail("no packet free: try again");
    return true;
}

bool MeshNode::sendControl(const uint8_t* payload, size_t len, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    // Bit 7 set: the only control data a node takes from a neighbour (upstream's Mesh::onRecvPacket).
    if (len == 0 || !(payload[0] & 0x80)) return fail("control data starts with bit 7 set");
    if (len > MAX_PACKET_PAYLOAD) return fail("too long: 184 bytes at most");
    ::mesh::Packet* pkt = createControlData(payload, len);
    if (!pkt) return fail("no packet free: try again");
    sendZeroHop(pkt);
    return true;
}

void MeshNode::onChannelDataRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint16_t dataType,
                                 const uint8_t* data, size_t len) {
    int idx = findChannelIdx(channel);
    if (idx < 0 || len > kMaxChannelDataHeard) return;
    listener_.onChannelData(static_cast<uint8_t>(idx), pkt->getSNR(), pkt->isRouteFlood() ? pkt->path_len : OUT_PATH_UNKNOWN,
                            dataType, data, len);
}

void MeshNode::onControlDataRecv(::mesh::Packet* pkt) {
    listener_.onControlData(pkt->getSNR(), static_cast<int16_t>(radio.getLastRSSI()), pkt->payload, pkt->payload_len);
}

// Upstream calls it for a direct RAW_CUSTOM not seen before (Mesh::onRecvPacket): one still on its way along a
// path is passed on or dropped before, so this one is for this device.
void MeshNode::onRawDataRecv(::mesh::Packet* pkt) {
    listener_.onRawData(pkt->getSNR(), static_cast<int16_t>(radio.getLastRSSI()), pkt->payload, pkt->payload_len);
}

// As upstream's companion exports itself (CMD_EXPORT_CONTACT without a key): its route set to flood, the way an
// advert goes, the path empty, then written and the packet given back unsent.
bool MeshNode::exportSelf(const std::string& name, bool hasPosition, double lat, double lon, std::vector<uint8_t>& raw,
                          std::string* why) {
    ::mesh::Packet* pkt = hasPosition ? createSelfAdvert(name.c_str(), lat, lon) : createSelfAdvert(name.c_str());
    if (!pkt) {
        if (why) *why = "no packet free: try again";
        return false;
    }
    pkt->header = static_cast<uint8_t>((pkt->header & ~PH_ROUTE_MASK) | ROUTE_TYPE_FLOOD);
    pkt->path_len = 0;
    raw.resize(MAX_TRANS_UNIT);
    raw.resize(pkt->writeTo(raw.data()));
    releasePacket(pkt);
    return true;
}

bool MeshNode::shareAdvert(const uint8_t* raw, size_t len, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    if (!advertPayload(raw, len)) return fail("not an advert");
    ::mesh::Packet* pkt = obtainNewPacket();
    if (!pkt) return fail("no packet free: try again");
    if (!tryParsePacket(pkt, raw, static_cast<int>(len))) {
        releasePacket(pkt);
        return fail("not an advert");
    }
    uint16_t codes[2] = {0, 0};  // "send this nowhere": repeaters don't pass it on
    sendZeroHop(pkt, codes);
    return true;
}

// Upstream's importContact, given a copy of the advert already set to flood, without the transport codes of a
// transport route: upstream parses it first, then ORs the flood bit into its route, which makes a direct one a
// transport direct one, routed as such.
bool MeshNode::importAdvert(const uint8_t* raw, size_t len, std::string* why) {
    size_t at = advertPayload(raw, len);
    if (!at) {
        if (why) *why = "not an advert";
        return false;
    }
    uint8_t flood[MAX_TRANS_UNIT];
    uint8_t route = raw[0] & PH_ROUTE_MASK;
    bool codes = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT;
    flood[0] = static_cast<uint8_t>((raw[0] & ~PH_ROUTE_MASK) | ROUTE_TYPE_FLOOD);
    size_t from = codes ? 5 : 1;
    std::memcpy(flood + 1, raw + from, len - from);
    size_t n = len - from + 1;
    if (!importContact(flood, static_cast<uint8_t>(n))) {
        if (why) *why = "no packet free: try again";
        return false;
    }
    std::memcpy(importKey_, raw + at, sizeof importKey_);
    std::memcpy(&importTimestamp_, raw + at + PUB_KEY_SIZE, 4);
    importPending_ = true;
    return true;
}

bool MeshNode::sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    if (pathLen == OUT_PATH_UNKNOWN) return fail("raw data goes direct: a flood isn't supported");
    if (!::mesh::Packet::isValidPathLen(pathLen)) return fail("not a path");
    size_t bytes = static_cast<size_t>(pathLen & 63) * ((pathLen >> 6) + 1);
    if (bytes && !path) return fail("not a path");
    if (len < 4 || !payload) return fail("too short: 4 bytes at least");
    if (len > MAX_PACKET_PAYLOAD) return fail("too long: 184 bytes at most");
    ::mesh::Packet* pkt = createRawData(payload, len);
    if (!pkt) return fail("no packet free: try again");
    uint8_t route[MAX_PATH_SIZE] = {};
    if (bytes) std::memcpy(route, path, bytes);
    ::mesh::Mesh::sendDirect(pkt, route, pathLen);
    return true;
}

// As upstream's companion: no seen-table mark, no path built, no scope. Its priority is the one upstream gives
// a flood of its own (1); the app's own priority byte isn't asked for.
bool MeshNode::sendRawPacket(const uint8_t* raw, size_t len, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    // Dispatcher::tryParsePacket reads the header, the transport codes and the path's length unchecked.
    if (!raw || len < 2) return fail("too short to be a packet");
    if (len > MAX_TRANS_UNIT) return fail("too long: 255 bytes at most");
    uint8_t route = raw[0] & PH_ROUTE_MASK;
    if ((route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT) && len < 6)
        return fail("too short to be a packet");
    ::mesh::Packet* pkt = obtainNewPacket();
    if (!pkt) return fail("no packet free: try again");
    if (!tryParsePacket(pkt, raw, static_cast<int>(len))) {
        releasePacket(pkt);
        return fail("not a packet that parses");
    }
    sendPacket(pkt, 1);
    return true;
}

// Upstream's hook, before the packet is parsed (Dispatcher::checkRecv): the bytes as the radio gave them.
void MeshNode::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
    if (rawLog_ && len > 0) listener_.onRawPacket(snr, rssi, raw, static_cast<size_t>(len));
}

::mesh::DispatcherAction MeshNode::onRecvPacket(::mesh::Packet* pkt) {
    ++counters_.packets;
    uint8_t type = pkt->getPayloadType();
    if (type == PAYLOAD_TYPE_GRP_TXT && !posts_.empty()) {  // one of ours, passed on by a repeater?
        uint8_t hash[MAX_HASH_SIZE];
        pkt->calculatePacketHash(hash);
        for (OwnPost& p : posts_)
            if (!p.repeated && std::memcmp(p.hash, hash, MAX_HASH_SIZE) == 0) {
                p.repeated = true;
                listener_.onSendUpdate({p.id, SendState::Repeated, 0});
            }
    }
    if (!tables.wasSeen(pkt)) {  // as upstream counts them: a repeater's copy is the same packet
        if (type == PAYLOAD_TYPE_ADVERT) ++counters_.adverts;
        if (type == PAYLOAD_TYPE_GRP_TXT) ++counters_.channelTexts;
    }
    return Mesh::onRecvPacket(pkt);
}

void MeshNode::onAdvertRecv(::mesh::Packet* packet, const ::mesh::Identity& id, uint32_t timestamp,
                            const uint8_t* app_data, size_t app_data_len) {
    ++counters_.verified;  // upstream calls this only once the signature checks out
    ContactInfo* known = listed(id.pub_key);  // a transient slot's node is new to the list (upstream clears the slot)
    if (known && timestamp <= known->last_advert_timestamp) {
        ++counters_.replays;  // upstream drops it too, saying nothing
        return;
    }
    advertIsNew_ = known == nullptr;
    advertHops_ = packet->getPathHashCount();
    advertImported_ = importPending_ && timestamp == importTimestamp_ &&
                      std::memcmp(id.pub_key, importKey_, sizeof importKey_) == 0;
    if (advertImported_) importPending_ = false;
    advertRaw_ = nullptr;
    BaseChatMesh::onAdvertRecv(packet, id, timestamp, app_data, app_data_len);
    advertRaw_ = nullptr;  // upstream's buffer: it holds something else next
    advertImported_ = false;
}

bool MeshNode::putBlobByKey(const uint8_t[], int, const uint8_t src[], int len) {
    advertRaw_ = len > 0 ? src : nullptr;
    advertRawLen_ = static_cast<uint8_t>(len);
    return true;
}

MeshNode::Heard* MeshNode::heardOf(const uint8_t* key) {
    for (Heard& h : heard_)
        if (std::memcmp(h.key, key, sizeof h.key) == 0) return &h;
    return nullptr;
}

void MeshNode::onContactOverwrite(const uint8_t* pub_key) {
    // Still intact here: a room's "since" is kept for its next advert (forget() calls this after the
    // removal, so a node forgotten on purpose keeps nothing).
    ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    bool password = c && c->sync_since && listener_.keepsPassword(PublicKey::fromBytes(pub_key));
    if (c && c->sync_since && keptSinceCount_ == NodePasswords::kMaxNodes) {
        // Full: the oldest without a password goes; if all have one, the oldest, but only for a room with
        // one too (one without isn't kept).
        uint8_t i = 0;
        while (i < keptSinceCount_ && keptSince_[i].password) ++i;
        if (i == keptSinceCount_ && password) i = 0;
        if (i < keptSinceCount_) {
            std::memmove(keptSince_ + i, keptSince_ + i + 1, (keptSinceCount_ - i - 1) * sizeof keptSince_[0]);
            --keptSinceCount_;
        }
    }
    if (c && c->sync_since && keptSinceCount_ < NodePasswords::kMaxNodes) {
        KeptSince& k = keptSince_[keptSinceCount_++];
        std::memcpy(k.key, pub_key, sizeof k.key);
        k.since = c->sync_since;
        k.password = password;
    }
    heard_.erase(std::remove_if(heard_.begin(), heard_.end(),
                                [&](const Heard& h) { return std::memcmp(h.key, pub_key, sizeof h.key) == 0; }),
                 heard_.end());
}

void MeshNode::onDiscoveredContact(ContactInfo& contact, bool, uint8_t path_len, const uint8_t* path) {
    Heard* h = heardOf(contact.id.pub_key);
    if (!h) {
        heard_.push_back({});
        h = &heard_.back();
        std::memcpy(h->key, contact.id.pub_key, sizeof h->key);
    }
    h->heardUtc = host_.utc();
    // An imported advert wasn't heard: the last packet's signal isn't its (Q481).
    h->rssi = advertImported_ ? 0 : static_cast<int16_t>(radio.getLastRSSI());
    h->snr = advertImported_ ? 0 : radio.getLastSNR();
    h->hops = advertHops_;
    if (path && ::mesh::Packet::isValidPathLen(path_len)) {  // as upstream's table of advert paths
        size_t bytes = static_cast<size_t>(path_len & 63) * ((path_len >> 6) + 1);
        h->advertPath.assign(path, path + bytes);
        h->advertPath.shrink_to_fit();
        h->advertPathLen = path_len;
        h->advertHeard = true;
    }
    if (lookupContactByPubKey(contact.id.pub_key, PUB_KEY_SIZE) == &contact)  // on the list, not only shown
        for (uint8_t i = 0; i < keptSinceCount_; ++i)
            if (std::memcmp(keptSince_[i].key, contact.id.pub_key, sizeof keptSince_[i].key) == 0) {
                contact.sync_since = mergeOwnMarks({false, contact.sync_since}, {false, keptSince_[i].since}, true).since;
                std::memmove(keptSince_ + i, keptSince_ + i + 1, (keptSinceCount_ - i - 1) * sizeof keptSince_[0]);
                --keptSinceCount_;
                break;
            }
    listener_.onAdvert(recordOf(contact), advertIsNew_, advertRaw_, advertRaw_ ? advertRawLen_ : 0);
}

void MeshNode::onChannelMessageRecv(const ::mesh::GroupChannel& channel, ::mesh::Packet* pkt, uint32_t timestamp,
                                    const char* text) {
    ++counters_.channelRead;
    int idx = findChannelIdx(channel);
    if (idx < 0) return;
    ChannelMessage m;
    m.channel = static_cast<uint8_t>(idx);
    m.senderTimestamp = timestamp;
    m.heardUtc = host_.utc();
    m.rssi = static_cast<int16_t>(radio.getLastRSSI());
    m.snr = radio.getLastSNR();
    m.hops = pkt->getPathHashCount();
    m.text = text;
    listener_.onChannelMessage(m);
}

NodeRecord MeshNode::recordOf(const ContactInfo& c) const {
    NodeRecord n;
    n.key = PublicKey::fromBytes(c.id.pub_key);
    n.name = c.name;
    n.type = c.type;
    n.lat = c.gps_lat;
    n.lon = c.gps_lon;
    n.hasLocation = c.gps_lat != 0 || c.gps_lon != 0;
    n.advertTimestamp = c.last_advert_timestamp;
    n.favourite = (c.flags & 0x01) != 0;
    n.syncSince = c.sync_since;
    n.permissions = c.flags & kPermissions;
    for (const Heard& h : heard_)
        if (std::memcmp(h.key, c.id.pub_key, sizeof h.key) == 0) {
            n.heardUtc = h.heardUtc;
            n.rssi = h.rssi;
            n.snr = h.snr;
            n.hops = h.hops;
        }
    return n;
}

void MeshNode::restore(const NodeRecord& node) {
    ContactInfo c{};  // every field zero, its constructor run (not a memset over it)
    std::memcpy(c.id.pub_key, node.key.data(), PUB_KEY_SIZE);
    std::strncpy(c.name, node.name.c_str(), sizeof c.name - 1);
    c.type = node.type;
    c.out_path_len = OUT_PATH_UNKNOWN;
    c.last_advert_timestamp = node.advertTimestamp;  // so an older advert of it is still a replay
    // Upstream's favourite (never the one overwritten when the list is full) and permissions (Q422).
    c.flags = static_cast<uint8_t>((node.favourite ? 0x01 : 0) | (node.permissions & kPermissions));
    c.sync_since = node.syncSince;  // a room sends what came after it (Q342)
    c.lastmod = node.heardUtc;
    if (node.hasLocation) {
        c.gps_lat = node.lat;
        c.gps_lon = node.lon;
    }
    if (ContactInfo* have = lookupContactByPubKey(node.key.data(), PUB_KEY_SIZE); have && have->type == ADV_TYPE_NONE)
        *have = ContactInfo{};  // asked anonymously before the card was read: the list has it now
    if (ContactInfo* have = listed(node.key.data())) {  // heard before the card was read
        Heard* h = heardOf(node.key.data());
        OwnMarks now{(have->flags & 0x01) != 0, have->sync_since, static_cast<uint8_t>(have->flags & kPermissions)};
        OwnMarks m = mergeOwnMarks(now, {node.favourite, node.syncSince, static_cast<uint8_t>(node.permissions & kPermissions)},
                                   h && h->favouriteChosen, h && h->permissionsChosen);
        if (m.favourite == now.favourite && m.since == now.since && m.permissions == now.permissions) return;
        have->flags = static_cast<uint8_t>((have->flags & ~(0x01 | kPermissions)) | (m.favourite ? 0x01 : 0) | m.permissions);
        have->sync_since = m.since;
        listener_.onNode(recordOf(*have), false);  // so its newest line on the card carries them again
        return;
    }
    if (!addContact(c)) return;
    Heard h;
    std::memcpy(h.key, node.key.data(), sizeof h.key);
    h.heardUtc = node.heardUtc;
    h.rssi = node.rssi;
    h.snr = node.snr;
    h.hops = node.hops;
    heard_.push_back(h);
}

bool MeshNode::keepSince(const PublicKey& key, uint32_t since) {
    if (!since) return false;
    if (ContactInfo* have = listed(key.data())) {  // heard before the card was read
        uint32_t s = mergeOwnMarks({false, have->sync_since}, {false, since}, true).since;
        if (s != have->sync_since) {
            have->sync_since = s;
            listener_.onNode(recordOf(*have), false);  // so its newest line on the card carries it again
        }
        return true;
    }
    for (uint8_t i = 0; i < keptSinceCount_; ++i)
        if (key.startsWith(keptSince_[i].key, sizeof keptSince_[i].key)) {
            keptSince_[i].since = std::max(keptSince_[i].since, since);
            return true;
        }
    if (keptSinceCount_ == NodePasswords::kMaxNodes) return false;
    KeptSince& k = keptSince_[keptSinceCount_++];
    std::memcpy(k.key, key.data(), sizeof k.key);
    k.since = since;
    k.password = listener_.keepsPassword(key);
    return true;
}

bool MeshNode::setFavourite(const PublicKey& key, bool on) {
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c || c->type == ADV_TYPE_NONE) return false;
    c->flags = on ? (c->flags | 0x01) : (c->flags & ~0x01);
    if (Heard* h = heardOf(key.data())) h->favouriteChosen = true;
    listener_.onNode(recordOf(*c), false);
    return true;
}

bool MeshNode::setPermissions(const PublicKey& key, uint8_t permissions) {
    ContactInfo* c = listed(key.data());
    if (!c) return false;
    c->flags = static_cast<uint8_t>((c->flags & ~kPermissions) | (permissions & kPermissions));
    if (Heard* h = heardOf(key.data())) h->permissionsChosen = true;
    listener_.onNode(recordOf(*c), false);
    return true;
}

ContactInfo* MeshNode::listed(const uint8_t* key, size_t len) {
    if (len == PUB_KEY_SIZE) {  // a key is in one place only: on the list or in a transient slot
        ContactInfo* c = lookupContactByPubKey(key, PUB_KEY_SIZE);
        return c && c->type != ADV_TYPE_NONE ? c : nullptr;
    }
    ContactInfo c;
    for (int i = MAX_ANON_CONTACTS; i < getTotalContactSlots(); ++i)
        if (getContactByIdx(i, c) && c.type != ADV_TYPE_NONE && std::memcmp(c.id.pub_key, key, len) == 0)
            return lookupContactByPubKey(c.id.pub_key, PUB_KEY_SIZE);
    return nullptr;
}

bool MeshNode::advertRoute(const uint8_t prefix[7], AdvertRoute& out) {
    ContactInfo* c = listed(prefix, 7);
    if (!c) return false;
    Heard* h = heardOf(c->id.pub_key);
    if (!h || !h->advertHeard || h->advertPath.size() > sizeof out.path) return false;
    out.heardUtc = h->heardUtc;
    out.len = h->advertPathLen;
    std::memcpy(out.path, h->advertPath.data(), h->advertPath.size());
    return true;
}

bool MeshNode::route(const PublicKey& key, Route& out) {
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c || c->type == ADV_TYPE_NONE) return false;
    out.len = c->out_path_len;
    std::memcpy(out.path, c->out_path, sizeof out.path);
    out.lastmod = c->lastmod;
    return true;
}

bool MeshNode::forget(const PublicKey& key) {
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c || c->type == ADV_TYPE_NONE) return false;
    // A message to it still waiting goes on without it, and fails: it can't be sent to a node not listed.
    if (!removeContact(*c)) return false;
    onContactOverwrite(key.data());
    return true;
}

bool MeshNode::forgetRoute(const PublicKey& key) {
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c || c->type == ADV_TYPE_NONE) return false;
    resetPathTo(*c);
    return true;
}

bool MeshNode::nodeByPrefix(const uint8_t* prefix, size_t len, NodeRecord& out) const {
    if (len == 0 || len > PUB_KEY_SIZE) return false;
    ContactInfo* c = const_cast<MeshNode*>(this)->listed(prefix, len);  // upstream's lookups aren't const
    if (!c) return false;
    out = recordOf(*c);
    return true;
}

size_t MeshNode::nodeSlots() const {
    int total = const_cast<MeshNode*>(this)->getTotalContactSlots();
    return total > MAX_ANON_CONTACTS ? static_cast<size_t>(total - MAX_ANON_CONTACTS) : 0;
}

bool MeshNode::nodeAt(size_t slot, NodeRecord& out) const {
    ContactInfo c;
    if (slot >= nodeSlots() || !const_cast<MeshNode*>(this)->getContactByIdx(MAX_ANON_CONTACTS + slot, c) ||
        c.type == ADV_TYPE_NONE)
        return false;
    out = recordOf(c);
    return true;
}

size_t MeshNode::nodeCount() const {
    size_t n = 0;
    ContactInfo c;
    for (size_t i = 0; i < nodeSlots(); ++i)
        if (const_cast<MeshNode*>(this)->getContactByIdx(MAX_ANON_CONTACTS + i, c) && c.type != ADV_TYPE_NONE) ++n;
    return n;
}

std::vector<NodeRecord> MeshNode::nodes() const {
    // By upstream's own clock for them (the real time, or seconds since start before it is known).
    std::vector<std::pair<uint32_t, NodeRecord>> found;
    auto* self = const_cast<MeshNode*>(this);  // upstream's accessor isn't const
    ContactInfo c;
    for (int i = MAX_ANON_CONTACTS; i < self->getTotalContactSlots(); ++i)
        if (self->getContactByIdx(i, c) && c.type != ADV_TYPE_NONE) found.emplace_back(c.lastmod, recordOf(c));
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<NodeRecord> out;
    for (auto& f : found) out.push_back(std::move(f.second));
    return out;
}

Counters MeshNode::counters() const {
    Counters c = counters_;
    c.sendsRefused = radio.refused;
    c.sent = radio.sent;
    return c;
}

Stats MeshNode::stats() const {
    Stats s;
    s.received = counters_.packets;
    s.sent = radio.sent;
    s.sentFlood = getNumSentFlood();
    s.sentDirect = getNumSentDirect();
    s.receivedFlood = getNumRecvFlood();
    s.receivedDirect = getNumRecvDirect();
    s.txAirMs = static_cast<uint32_t>(getTotalAirTime());
    s.rxAirMs = static_cast<uint32_t>(getReceiveAirTime());
    s.lastRssi = static_cast<int16_t>(radio.getLastRSSI());
    s.lastSnr = radio.getLastSNR();
    s.errors = _err_flags;
    s.queued = static_cast<uint8_t>(pool.getOutboundTotal());
    return s;
}

bool MeshNode::requestStatus(const PublicKey& key, Sent& out, std::string* why) {
    // As upstream's companion sends it (sendRequest with REQ_TYPE_GET_STATUS): 4 reserved bytes, then 4
    // random ones so that the packet's hash is new. A repeater answers its RepeaterStats, a room its own.
    uint8_t data[9] = {kReqStatus, 0, 0, 0, 0};
    host_.random(data + 5, 4);
    return request(key, ResponseKind::Status, data, sizeof data, out, why);
}

// As upstream's companion (CMD_SEND_TRACE_PATH): no node is asked, so no clock is needed, and the repeaters
// on the list each add their SNR and pass it on. Ours never passes one on (allowPacketForward).
bool MeshNode::sendTrace(uint32_t tag, uint32_t authCode, uint8_t flags, const uint8_t* hashes, size_t len, Sent& out,
                         std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    uint8_t size = flags & 0x03;
    if (len == 0 || !hashes || len % (1u << size) != 0) return fail("not a list of hashes");
    // Within what its answer can be kept in (TraceResult), so a trace sent always comes back whole.
    if (len > sizeof(TraceResult::hashes)) return fail("too long: 64 bytes of hashes at most");
    ::mesh::Packet* pkt = createTrace(tag, authCode, flags);
    if (!pkt) return fail("no packet free: try again");
    ::mesh::Mesh::sendDirect(pkt, hashes, static_cast<uint8_t>(len));  // the hashes after the payload, the path empty
    out.flood = false;
    out.tag = tag;
    uint32_t airtime = radio.getEstAirtimeFor(pkt->getRawLength());
    out.timeoutMs = calcDirectTimeoutMillisFor(airtime, static_cast<uint8_t>(len >> size));  // one hop a hash
    return true;
}

// A trace at the end of its list (Mesh::onRecvPacket): ours come back, and so do others' heard here.
void MeshNode::onTraceRecv(::mesh::Packet* packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                           const uint8_t* path_snrs, const uint8_t* path_hashes, uint8_t path_len) {
    TraceResult t;
    if (path_len > sizeof t.hashes) return;  // longer than any this device sends, and than TraceResult holds
    t.tag = tag;
    t.authCode = auth_code;
    t.flags = flags;
    t.hashLen = path_len;
    std::memcpy(t.hashes, path_hashes, path_len);
    // One SNR a hash, as upstream's companion reads them: the packet holds at least that many to be here.
    t.snrCount = static_cast<uint8_t>(path_len >> (flags & 0x03));  // at most 64, as the hashes
    std::memcpy(t.snrs, path_snrs, t.snrCount);
    t.lastSnr = packet->getSNR();
    listener_.onTrace(t);
}

bool MeshNode::discoverPath(const PublicKey& key, Sent& out, std::string* why) {
    ContactInfo* c = listed(key.data());
    if (!c) {
        if (why) *why = "not a node in the list";
        return false;
    }
    if (replayRisk(*c)) {
        if (why) *why = "no real time yet";
        return false;
    }
    // Upstream's companion (CMD_SEND_PATH_DISCOVERY_REQ): a telemetry request, base only (inverse mask 0xFE),
    // forced to flood so that the answer comes back in a PATH holding both ways. The route stays as it was.
    uint8_t data[9] = {kReqTelemetry, static_cast<uint8_t>(~kTelemetryBase), 0, 0, 0};
    host_.random(data + 5, 4);
    uint8_t route = c->out_path_len;
    c->out_path_len = OUT_PATH_UNKNOWN;
    uint32_t tag = 0, timeout = 0;
    int r = sendRequest(*c, data, sizeof data, tag, timeout);
    c->out_path_len = route;
    if (!sent(r, tag, timeout, out, why)) return false;
    discoveryTag_ = tag;
    discoveryPending_ = true;
    return true;
}

// A path discovery's answer is taken here, as upstream's companion does: its telemetry dropped, the route not
// stored and no path sent back (false). Every other PATH goes on as upstream's.
bool MeshNode::onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path,
                                 uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
    if (discoveryPending_ && extra_type == PAYLOAD_TYPE_RESPONSE && extra_len > 4 &&
        std::memcmp(extra, &discoveryTag_, 4) == 0) {
        discoveryPending_ = false;
        if (::mesh::Packet::isValidPathLen(in_path_len) && ::mesh::Packet::isValidPathLen(out_path_len)) {
            DiscoveredPath d;
            d.node = PublicKey::fromBytes(from.id.pub_key);
            d.outLen = out_path_len;
            ::mesh::Packet::writePath(d.out, out_path, out_path_len);
            d.inLen = in_path_len;
            ::mesh::Packet::writePath(d.in, in_path, in_path_len);
            listener_.onPathDiscovered(d);
        }
        return false;
    }
    return BaseChatMesh::onContactPathRecv(from, in_path, in_path_len, out_path, out_path_len, extra_type, extra,
                                           extra_len);
}

}  // namespace roro::mesh
