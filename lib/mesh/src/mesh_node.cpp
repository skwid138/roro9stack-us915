#include "mesh_node.h"

#include <algorithm>
#include <cstring>

namespace roro::mesh {

static_assert(PUB_KEY_SIZE == PublicKey::kSize, "upstream's keys are PublicKey's 32 bytes");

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
    if (flood) sendFlood(pkt);
    else sendZeroHop(pkt);
    return true;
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
    sendFlood(pkt);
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

OwnMarks mergeOwnMarks(OwnMarks now, OwnMarks known, bool favouriteChosen) {
    OwnMarks out;
    out.favourite = favouriteChosen ? now.favourite : known.favourite;
    out.since = std::max(now.since, known.since);
    return out;
}

void MeshNode::stop() {
    while (!dms_.empty()) finishFront(SendState::Failed);
}

void MeshNode::finishFront(SendState state) {
    PendingDm dm = dms_.front();
    dms_.pop_front();
    inFlight_ = acked_ = timedOut_ = false;
    listener_.onSendUpdate({dm.id, state, dm.attempt});
}

// The front private message: its ACK in, its time up, or its turn.
void MeshNode::pumpDirect() {
    if (dms_.empty()) return;
    if (inFlight_ && acked_) {
        finishFront(SendState::Delivered);
        return pumpDirect();
    }
    if (inFlight_ && timedOut_) {
        inFlight_ = timedOut_ = false;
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
    ContactInfo* c = lookupContactByPubKey(dm.key.data(), PUB_KEY_SIZE);
    uint32_t timeout = 0;
    if (!c || sendMessage(*c, dm.timestamp, dm.attempt, dm.text.c_str(), expectedAck_, timeout) == MSG_SEND_FAILED) {
        finishFront(SendState::Failed);
        return pumpDirect();
    }
    inFlight_ = true;
    listener_.onSendUpdate({dm.id, SendState::Sent, dm.attempt});
}

ContactInfo* MeshNode::processAck(const uint8_t* data) {
    if (!inFlight_ || dms_.empty() || std::memcmp(data, &expectedAck_, 4) != 0) return nullptr;
    acked_ = true;  // loop() says Delivered, after upstream has cleared its timer
    return lookupContactByPubKey(dms_.front().key.data(), PUB_KEY_SIZE);
}

void MeshNode::onSendTimeout() {
    if (inFlight_ && !acked_) timedOut_ = true;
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

void MeshNode::onMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp, const char* text) {
    if (seen(from.id.pub_key, timestamp)) return;  // a retry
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
    listener_.onDirectMessage(m);
}

// A room's post (Q339): upstream has already ACKed it and moved the room's "since" past it.
void MeshNode::onSignedMessageRecv(const ContactInfo& from, ::mesh::Packet* pkt, uint32_t timestamp,
                                   const uint8_t* author, const char* text) {
    if (seen(from.id.pub_key, timestamp)) return;  // pushed again: our ACK was lost
    DirectMessage m;
    m.node = PublicKey::fromBytes(from.id.pub_key);
    m.nodeName = from.name;
    m.senderTimestamp = timestamp;
    m.heardUtc = host_.utc();
    m.rssi = static_cast<int16_t>(radio.getLastRSSI());
    m.snr = radio.getLastSNR();
    m.hops = pkt->getPathHashCount();
    m.direct = pkt->isRouteDirect();
    m.roomPost = true;
    std::memcpy(m.author, author, sizeof m.author);
    m.text = text;
    listener_.onDirectMessage(m);
}

bool MeshNode::node(const PublicKey& key, NodeRecord& out) const {
    ContactInfo* c = const_cast<MeshNode*>(this)->lookupContactByPubKey(key.data(), PUB_KEY_SIZE);  // not const upstream
    if (!c || c->type == ADV_TYPE_NONE) return false;
    out = recordOf(*c);
    return true;
}

bool MeshNode::login(const PublicKey& key, const std::string& password, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    ContactInfo* c = lookupContactByPubKey(key.data(), PUB_KEY_SIZE);
    if (!c) return fail("not a node heard advertising");
    if (c->type != ADV_TYPE_ROOM) return fail("not a room");
    uint32_t timeout = 0;
    if (sendLogin(*c, password.c_str(), timeout) == MSG_SEND_FAILED) return fail("no room to send it now");
    std::memcpy(pendingLogin_, key.data(), sizeof pendingLogin_);
    loginPending_ = true;
    return true;
}

// Upstream's answers: "OK" (an older server), or RESP_SERVER_LOGIN_OK (0) then the permissions; anything
// else is a no. Other replies (status, telemetry) aren't asked for here.
void MeshNode::onContactResponse(const ContactInfo& from, const uint8_t* data, uint8_t len) {
    if (!loginPending_ || std::memcmp(pendingLogin_, from.id.pub_key, sizeof pendingLogin_) != 0) return;
    loginPending_ = false;
    LoginResult r;
    r.key = PublicKey::fromBytes(from.id.pub_key);
    r.ok = (len >= 6 && std::memcmp(data + 4, "OK", 2) == 0) || (len >= 5 && data[4] == 0);
    if (r.ok && len >= 7 && data[4] == 0) r.permissions = data[6];
    listener_.onLogin(r);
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
    ContactInfo* known = lookupContactByPubKey(id.pub_key, PUB_KEY_SIZE);
    if (known && timestamp <= known->last_advert_timestamp) {
        ++counters_.replays;  // upstream drops it too, saying nothing
        return;
    }
    advertIsNew_ = known == nullptr;
    advertHops_ = packet->getPathHashCount();
    BaseChatMesh::onAdvertRecv(packet, id, timestamp, app_data, app_data_len);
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
    if (c && c->sync_since && keptSinceCount_ == RoomPasswords::kMaxRooms) {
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
    if (c && c->sync_since && keptSinceCount_ < RoomPasswords::kMaxRooms) {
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
    h->rssi = static_cast<int16_t>(radio.getLastRSSI());
    h->snr = radio.getLastSNR();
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
    listener_.onNode(recordOf(contact), advertIsNew_);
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
    c.flags = node.favourite ? 0x01 : 0;
    c.sync_since = node.syncSince;  // a room sends what came after it (Q342)  // upstream's favourite: never the one overwritten when the list is full
    c.lastmod = node.heardUtc;
    if (node.hasLocation) {
        c.gps_lat = node.lat;
        c.gps_lon = node.lon;
    }
    if (ContactInfo* have = lookupContactByPubKey(node.key.data(), PUB_KEY_SIZE)) {  // heard before the card was read
        if (have->type == ADV_TYPE_NONE) return;
        Heard* h = heardOf(node.key.data());
        OwnMarks now{(have->flags & 0x01) != 0, have->sync_since};
        OwnMarks m = mergeOwnMarks(now, {node.favourite, node.syncSince}, h && h->favouriteChosen);
        if (m.favourite == now.favourite && m.since == now.since) return;
        have->flags = m.favourite ? (have->flags | 0x01) : (have->flags & ~0x01);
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
    if (ContactInfo* have = lookupContactByPubKey(key.data(), PUB_KEY_SIZE)) {  // heard before the card was read
        if (have->type == ADV_TYPE_NONE) return false;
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
    if (keptSinceCount_ == RoomPasswords::kMaxRooms) return false;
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

bool MeshNode::advertRoute(const uint8_t prefix[7], AdvertRoute& out) {
    ContactInfo* c = lookupContactByPubKey(prefix, 7);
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
    ContactInfo* c = const_cast<MeshNode*>(this)->lookupContactByPubKey(prefix, static_cast<int>(len));  // not const upstream
    if (!c || c->type == ADV_TYPE_NONE) return false;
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

}  // namespace roro::mesh
