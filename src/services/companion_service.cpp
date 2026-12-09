#include "platform/memory_holders.h"
#include "services/companion_service.h"


#include <algorithm>
#include <cmath>
#include <new>
#include <cstring>

#include "mesh_channels.h"
#include "mesh_identity.h"
#include "platform/console.h"
#include "radio_plan.h"
#include "version.h"
#include "platform/clock.h"
#include "platform/sys.h"

namespace roro {

using companion::Err;

namespace {

std::string toHex(const uint8_t* data, size_t len) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < len; i++) {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 15];
    }
    return out;
}

// The app's contact flags beside the favourite are the node's permissions, bit for bit (Q422).
static_assert(companion::kFlagTelemetryBase == mesh::kPermTelemetry && companion::kFlagTelemetryLocation == mesh::kPermLocation &&
              companion::kFlagTelemetryEnvironment == mesh::kPermEnvironment && companion::kFlagRemoteCli == mesh::kPermCli);
// And the kinds of telemetry, the mesh's as the encoding's.
static_assert(companion::kTelemBase == mesh::kTelemetryBase && companion::kTelemLocation == mesh::kTelemetryLocation);

constexpr const char* kFloodScopeKey = "mesh_scope";  // the default flood scope: 32 hex digits of key, then the name

// The first line of a reply, shortened: what the console says a command answered.
std::string firstPart(const std::string& text) {
    std::string out = text.substr(0, text.find('\n'));
    if (out.size() > 48) out = out.substr(0, 45) + "...";
    return out;
}

const char* stateText(BleLink::State s) {
    switch (s) {
        case BleLink::State::Off: return "off";
        case BleLink::State::Advertising: return "waiting for a phone";
        case BleLink::State::Connected: return "a phone connected, not paired yet";
        case BleLink::State::Pairing: return "pairing: the PIN is showing";
        case BleLink::State::Ready: return "connected";
    }
    return "?";
}

}  // namespace

std::string CompanionService::advertisedName() const { return "MeshCore-" + settings_.getString(Setting::LongName); }

void CompanionService::start() {
    if (!settings_.getBool(Setting::Bluetooth)) return;
    if (!BleLink::wanted()) {  // switched on since the controller's memory was given back
        startError_ = "restart to switch it on";
        return;
    }
    uint32_t free = sys::freeHeap();
    if (free < kStartFloor) {
        startError_ = memory::refusal(std::to_string(free / 1024) + " KB free, " + std::to_string(kStartFloor / 1024) + " needed",
                                      memory::holders(), memory::Bluetooth);
        console.printf("bluetooth: not started, %s\n", startError_.c_str());
        return;
    }
    session_.reset(new (std::nothrow) Session(*this));
    if (!session_ || !link_.begin(advertisedName())) {
        session_.reset();
        startError_ = "Bluetooth wouldn't start";
        console.println("bluetooth: the stack wouldn't start");
        return;
    }
    mesh_.setObserver(this);
    contactsWereReady_ = mesh_.nodesRead();
    console.printf("bluetooth: on, as %s\n", advertisedName().c_str());
}

void CompanionService::tick(uint32_t nowMs) {
    if (!link_.running()) return;
    if (!settings_.getBool(Setting::Bluetooth)) {  // off: at once, and its memory back (on again takes a restart)
        mesh_.setObserver(nullptr);
        mesh_.setRawLog(false);
        if (wasReady_) session_->companion.connected(false);
        wasReady_ = false;
        link_.end();
        session_.reset();
        startError_ = "restart to switch it on";
        console.println("bluetooth: off");
        return;
    }
    link_.loop();
    logLink();
    bool ready = link_.state() == BleLink::State::Ready;
    // `reboot` from the phone (Q431): once its reply has left the queue (or the phone went), a second more for
    // the notification to go out over the air, then the restart.
    if (rebootAsked_ && !rebootAtMs_ && (session_->out.empty() || !ready)) rebootAtMs_ = (nowMs + 1000) | 1;
    if (rebootAtMs_ && static_cast<int32_t>(nowMs - rebootAtMs_) >= 0) {
        console.println("bluetooth: restarting, as the phone asked");
        delayMs(100);  // the line out on USB
        sys::restart();
    }
    if (ready != wasReady_) {
        wasReady_ = ready;
        session_->out.clear();
        session_->companion.connected(ready);
        mesh_.setRawLog(ready);  // the RX log only while the app is connected (Q480)
        console.printf("bluetooth: %s\n", ready ? "the app is connected" : "the app went away");
    }
    // The node list read back after a start (Q441): the commands held for it are answered now.
    bool contactsReady = mesh_.nodesRead();
    if (contactsReady && !contactsWereReady_ && ready) {
        uint32_t refused = session_->companion.stats().refused;
        session_->companion.contactsReadyNow();
        logRefusals(refused, 0);
    }
    contactsWereReady_ = contactsReady;
    if (!ready) return;
    uint8_t frame[BleLink::kMaxFrame];
    size_t len = 0;
    for (int i = 0; i < 4 && link_.receive(frame, len); i++) {
        uint32_t refused = session_->companion.stats().refused;
        session_->companion.handle(frame, len);
        logRefusals(refused, len);
    }
    if (session_->out.empty() && session_->companion.streaming()) session_->companion.poll();  // the contacts, one at a time
    if (!session_->out.empty() && nowMs - lastSentMs_ >= kSendGapMs) {
        if (link_.send(session_->out.front().data(), session_->out.front().size())) lastSentMs_ = nowMs;
        else outDropped_++;  // too long for the phone's MTU, or it just went
        session_->out.pop_front();
    }
}

void CompanionService::logRefusals(uint32_t refusedBefore, size_t len) {
    uint32_t n = session_->companion.stats().refused - refusedBefore;
    if (!n) return;
    static const char* const kWhy[] = {"-", "unsupported", "not found", "table full", "bad state", "file error", "illegal argument"};
    const auto& r = session_->companion.lastRefusal();
    uint8_t e = static_cast<uint8_t>(r.err);
    const char* why = e < sizeof kWhy / sizeof *kWhy ? kWhy[e] : "?";
    if (len)
        console.printf("bluetooth: the app's command %u (%u bytes) refused: %s\n", (unsigned)r.command, (unsigned)len, why);
    else  // held for the node list: several may be answered at once
        console.printf("bluetooth: the app's command %u, held for the node list, refused: %s%s\n", (unsigned)r.command, why,
                       n > 1 ? (" (and " + std::to_string(n - 1) + " more)").c_str() : "");
}

// Each step of a phone's connection and pairing, as it happens: what to read when a phone won't pair.
void CompanionService::logLink() {
    BleLink::State st = link_.state();
    if (st != loggedState_) {
        loggedState_ = st;
        console.printf("bluetooth: %s, free heap %u\n", stateText(st), (unsigned)sys::freeHeap());
    }
    static const char* const kNames[] = {"encryption status", "disconnect reason"};
    for (size_t i = 0; i < static_cast<size_t>(BleLink::Diag::kCount); i++) {
        int v = link_.diag(static_cast<BleLink::Diag>(i));
        if (v != loggedDiag_[i]) {
            loggedDiag_[i] = v;
            console.printf("bluetooth: %s %d\n", kNames[i], v);
        }
    }
}

void CompanionService::send(const uint8_t* frame, size_t len) {
    // The RX log (Q480) is dropped when the queue is half full, as upstream drops it when full: so that it never
    // takes the place of an answer the app waits for.
    bool rxLog = len && frame[0] == companion::kPushLogRxData;
    if (session_->out.size() >= (rxLog ? kOutQueue / 2 : kOutQueue)) {
        outDropped_++;
        return;
    }
    session_->out.emplace_back(frame, frame + len);
}

companion::Self CompanionService::self() {
    companion::Self s;
    s.name = settings_.getString(Setting::LongName);
    meshcore::PublicKey::fromHex(mesh_.publicKey(), s.key);  // zeros until the key is made (Mesh first Sending)
    double lat = 0, lon = 0;
    const gnss::GnssState& g = gnss_.state();
    bool known = gnss_.on() && g.positionValid && g.fix != gnss::FixType::None;
    s.sharesPosition = mesh::advertPosition(static_cast<mesh::AdvertPosition>(settings_.getInt(Setting::MeshPosition)), known,
                                            g.latitude, g.longitude, lat, lon);
    if (s.sharesPosition) {
        s.lat = static_cast<int32_t>(lat * 1e6);
        s.lon = static_cast<int32_t>(lon * 1e6);
    }
    lora::RadioSettings r = lora::meshSettings();
    s.freqKhz = r.frequencyHz / 1000;
    s.bwHz = static_cast<uint32_t>(r.bwKHz * 1000);
    s.sf = r.sf;
    s.cr = r.cr;
    return s;
}

companion::About CompanionService::about() {
    return {versionString(), MeshAnswers::date(), MeshAnswers::kBoard};
}

// A node as the app's contact record.
companion::Contact CompanionService::contactOf(const mesh::NodeRecord& n) const {
    companion::Contact c;
    c.key = n.key;
    c.name = n.name;
    c.type = n.type;
    c.advertTimestamp = n.advertTimestamp;
    if (n.hasLocation) {
        c.lat = n.lat;
        c.lon = n.lon;
    }
    c.lastmod = n.heardUtc ? n.heardUtc : n.advertTimestamp;
    c.flags = static_cast<uint8_t>((n.favourite ? companion::kFlagFavourite : 0) | (n.permissions & mesh::kPermissions));
    mesh::Route r;
    if (mesh_.route(n.key, r)) {
        c.pathLen = r.len;
        std::memcpy(c.path, r.path, sizeof c.path);
    }
    return c;
}

size_t CompanionService::contactCount() { return mesh_.nodeCount(); }
size_t CompanionService::contactSlots() { return mesh_.nodeSlots(); }

bool CompanionService::contactAt(size_t slot, companion::Contact& out) {
    mesh::NodeRecord n;
    if (!mesh_.nodeAt(slot, n)) return false;
    out = contactOf(n);
    return true;
}

bool CompanionService::contactByKey(const meshcore::PublicKey& key, companion::Contact& out) {
    mesh::NodeRecord n;
    if (!mesh_.node(key, n)) return false;
    out = contactOf(n);
    return true;
}

Err CompanionService::setFavourite(const meshcore::PublicKey& key, bool on) {
    return mesh_.setFavourite(key, on) ? Err::None : Err::NotFound;
}

Err CompanionService::removeContact(const meshcore::PublicKey& key) { return mesh_.forget(key) ? Err::None : Err::NotFound; }

Err CompanionService::resetPath(const meshcore::PublicKey& key) { return mesh_.forgetRoute(key) ? Err::None : Err::NotFound; }

bool CompanionService::advertPath(const uint8_t prefix[7], companion::AdvertPath& out) {
    mesh::AdvertRoute r;
    if (!mesh_.advertRoute(prefix, r)) return false;
    out.heardUtc = r.heardUtc;
    out.pathLen = r.len;
    std::memcpy(out.path, r.path, sizeof out.path);
    return true;
}

companion::SlotMap& CompanionService::slots() {
    companion::SlotMap& map = session_->slots;
    std::vector<std::string> names;
    for (const mesh::ChannelSpec& c : mesh_.channels()) names.push_back(c.name);
    if (names != map.names()) map.rebind(names);
    return map;
}

companion::ChannelSlot CompanionService::channel(size_t slot) {
    companion::ChannelSlot out;
    std::vector<mesh::ChannelSpec> list = mesh_.channels();
    int i = slots().indexOf(slot);
    if (i >= 0 && static_cast<size_t>(i) < list.size()) {
        out.name = list[i].name;
        std::memcpy(out.secret, list[i].secret, sizeof out.secret);
    }
    return out;
}

// A slot keeps its channel (SlotMap): an empty name leaves the slot's channel, a name puts that channel in the
// slot, in place of the one there or added to the device's list. Public stays in slot 0 (Q324).
Err CompanionService::setChannel(size_t slot, const companion::ChannelSlot& in) {
    if (slot >= mesh::kMaxChannels) return Err::NotFound;
    companion::SlotMap& map = slots();
    std::vector<mesh::ChannelSpec> list = mesh_.channels();
    int i = map.indexOf(slot);
    std::string why;
    mesh::ChannelSpec spec;
    if (in.name.empty()) {
        if (i < 0) return Err::None;  // nothing there
        if (!mesh::removeChannel(list, list[i].name, &why)) return Err::IllegalArg;  // Public stays
    } else {
        bool ok = false;
        if (in.name[0] == '#' && mesh::hashtagChannel(in.name, spec)) ok = std::memcmp(spec.secret, in.secret, 16) == 0;
        if (!ok) ok = mesh::privateChannel(in.name, toHex(in.secret, 16), spec);
        if (!ok || (slot == 0) != spec.isPublic()) return Err::IllegalArg;
        if (i < 0 && list.size() >= mesh::kMaxChannels) return Err::TableFull;
        if (!(i >= 0 ? mesh::replaceChannel(list, i, spec, &why) : mesh::addChannel(list, spec, &why))) return Err::IllegalArg;
    }
    if (!settings_.setString(Setting::MeshChannels, mesh::formatChannelList(list))) return Err::TableFull;
    if (!in.name.empty()) map.bind(slot, spec.name);
    slots();  // the list as it is now, the slot's channel gone or in it
    return Err::None;
}

// What the app waits for SEND_CONFIRMED: the node's three attempts, each as long as MeshNode waits for its ACK.
uint32_t CompanionService::sendTimeoutMs(bool flood, uint8_t hops) const {
    lora::RadioSettings m = lora::meshSettings();
    uint32_t air = lora::airtimeMs(MAX_TRANS_UNIT, m.sf, m.bwKHz, m.cr, m.preamble);
    uint32_t each = flood ? 500 + 16 * air : 500 + (6 * air + 250) * (hops + 1);
    return mesh::MeshNode::kAttempts * each;
}

Err CompanionService::sendDirect(const uint8_t prefix[6], uint32_t, const std::string& text, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(prefix, 6, node)) return Err::NotFound;
    uint32_t id = 0;
    std::string why = mesh_.sendDirect(node.key, text, &id);
    if (!why.empty()) {
        console.printf("bluetooth: the app's message not sent: %s\n", why.c_str());
        return Err::BadState;
    }
    mesh::Route r;
    bool routed = mesh_.route(node.key, r) && r.len != companion::kPathUnknown;
    out.id = id;
    out.flood = !routed;
    out.timeoutMs = sendTimeoutMs(out.flood, routed ? (r.len & 63) : 0);
    session_->pending.push_back({id, nowMs()});
    if (session_->pending.size() > 8) session_->pending.pop_front();
    return Err::None;
}

Err CompanionService::sendChannel(size_t slot, const std::string& text) {
    int index = slots().indexOf(slot);
    if (index < 0) return Err::NotFound;  // an empty slot: never another channel's
    sendingForApp_ = true;  // its own message, which it shows already: not handed back to it
    std::string why = mesh_.sendChannel(static_cast<size_t>(index), text);
    sendingForApp_ = false;
    if (why.empty()) return Err::None;
    console.printf("bluetooth: the app's channel message not sent: %s\n", why.c_str());
    return Err::BadState;
}

Err CompanionService::advertise(bool flood) { return mesh_.advertise(flood).empty() ? Err::None : Err::BadState; }

uint32_t CompanionService::utc() {
    int64_t t = clock_.utcNow();
    return t > 0 ? static_cast<uint32_t>(t) : 0;
}

// The phone's clock (Q325): taken unless Wi-Fi's or a GNSS fix has set it, which are better.
Err CompanionService::setTime(uint32_t t) {
    if (t < 1704067200) return Err::IllegalArg;  // before 2024: a phone that doesn't know either
    if (clock_.set(t, TimeSource::Phone)) console.println("bluetooth: the time from the phone");
    return Err::None;
}

uint16_t CompanionService::batteryMv() {
    int mv = battery_.lastRawMillivolts();
    return mv > 0 ? static_cast<uint16_t>(mv) : 0;
}

void CompanionService::storageKb(uint32_t& used, uint32_t& total) {
    StorageState s = storage_.state();
    used = s.present ? static_cast<uint32_t>(s.usedBytes / 1024) : 0;
    total = s.present ? static_cast<uint32_t>(s.totalBytes / 1024) : 0;
}

// What the device hears on a channel, and what it sends there itself from its own Mesh App, "name: text"
// as a message heard from it would be; not what the app sent, which the app shows already.
void CompanionService::meshChannelMessage(const mesh::ChannelMessage& m) {
    if (m.own && sendingForApp_) return;
    int slot = slots().slotOf(m.channel);  // the slot it's in now, which it keeps while queued
    if (slot < 0) return;
    companion::Received r;
    r.channel = true;
    r.channelIndex = static_cast<uint8_t>(slot);
    r.pathLen = m.hops;
    r.timestamp = m.senderTimestamp;
    r.snr = m.snr;
    r.text = m.text;
    session_->companion.received(r);
}

// Upstream's 14-byte answer, rooms too (Q464): the is-admin byte, the server's clock, its permissions and firmware
// level, 0 from an old server's "OK".
void CompanionService::meshLogin(const mesh::LoginResult& result) {
    companion::LoginAnswer a;
    a.key = result.key;
    a.ok = result.ok;
    a.admin = result.admin;
    a.permissions = result.permissions;
    a.serverClock = result.serverClock;
    a.firmwareLevel = result.firmwareLevel;
    session_->companion.loginAnswer(a);
}

// Rooms (Q339), repeaters and sensors (Q462): the app's password is tried, and kept if the node says yes (Q341,
// Q463). Without real time a repeater's is refused, `01 04` (Q465): the Mesh Service says so. Logged in or not is
// the Mesh Service's, since the mesh started; logging out only forgets that (the node keeps its list).
Err CompanionService::login(const meshcore::PublicKey& key, const std::string& password, companion::Sending& out) {
    mesh::NodeRecord room;
    if (!mesh_.node(key, room)) return Err::NotFound;
    std::string why = mesh_.login(key, password);
    if (!why.empty()) {
        console.printf("bluetooth: the app's login not sent: %s\n", why.c_str());
        return Err::BadState;
    }
    mesh::Route route;
    out.flood = !mesh_.route(key, route) || route.len == companion::kPathUnknown;
    out.timeoutMs = sendTimeoutMs(out.flood, room.hops);
    return Err::None;
}

bool CompanionService::loggedIn(const meshcore::PublicKey& key) { return mesh_.roomState(key) == MeshService::RoomState::In; }

void CompanionService::logout(const meshcore::PublicKey& key) { mesh_.logout(key); }

void CompanionService::meshDirectMessage(const mesh::DirectMessage& m) {
    companion::Received r;
    std::memcpy(r.senderPrefix, m.node.data(), sizeof r.senderPrefix);
    r.pathLen = m.direct ? companion::kPathUnknown : m.hops;
    r.timestamp = m.senderTimestamp;
    r.snr = m.snr;
    r.roomPost = m.roomPost;  // the author's 4 bytes go with it: the app names the author itself
    std::memcpy(r.author, m.author, sizeof r.author);
    r.txtType = m.txtType;  // a command's reply, or a command from a node not allowed it (Q427, Q428)
    r.text = m.text;
    session_->companion.received(r);
}

void CompanionService::meshNode(const mesh::NodeRecord& node) { session_->companion.advertHeard(node.key); }

void CompanionService::meshPathUpdated(const meshcore::PublicKey& key) { session_->companion.pathUpdated(key); }

void CompanionService::meshSendUpdate(const mesh::SendUpdate& update) {
    // Delivered, or failed (after 3 tries, or the mesh stopped): the id is let go either way, as the
    // next start's ids begin at 1 again and a new message's delivered must not reach the old one.
    // Ids are unique within a start, so a Failed reaches the app's entry with that id even when it is
    // no longer pending here (one from before the start is stale anyway).
    bool delivered = update.state == mesh::SendState::Delivered;
    if (!delivered && update.state != mesh::SendState::Failed) return;
    if (!delivered) session_->companion.failed(update.id);
    for (auto it = session_->pending.begin(); it != session_->pending.end(); ++it)
        if (it->id == update.id) {
            if (delivered) session_->companion.delivered(update.id, nowMs() - it->sentMs);
            session_->pending.erase(it);
            return;
        }
}

// The favourite and the permissions (Q422), each through its own path, and only when it changes: each change
// writes the node's line to the card.
Err CompanionService::setPermissions(const meshcore::PublicKey& key, uint8_t flags) {
    mesh::NodeRecord n;
    if (!mesh_.node(key, n)) return Err::NotFound;
    bool favourite = (flags & companion::kFlagFavourite) != 0;
    uint8_t permissions = flags & mesh::kPermissions;
    if (favourite != n.favourite && !mesh_.setFavourite(key, favourite)) return Err::NotFound;
    if (permissions != n.permissions) {
        if (!mesh_.setPermissions(key, permissions)) return Err::NotFound;
        console.printf("bluetooth: %s may now ask: %s%s%s%s\n", n.name.c_str(), permissions ? "" : "nothing",
                       permissions & mesh::kPermTelemetry ? "telemetry " : "", permissions & mesh::kPermLocation ? "location " : "",
                       permissions & mesh::kPermCli ? "commands" : "");
    }
    return Err::None;
}

Err CompanionService::requestSent(const char* what, const std::string& why, const mesh::Sent& sent, companion::Sending& out) {
    if (!why.empty()) {
        console.printf("bluetooth: the app's %s not sent: %s\n", what, why.c_str());
        return Err::BadState;
    }
    out.id = sent.tag;
    out.flood = sent.flood;
    out.timeoutMs = sent.timeoutMs;
    return Err::None;
}

// A command to a node (Q427): in its conversation in the Mesh App too, by the Mesh Service.
Err CompanionService::sendCli(const uint8_t prefix[6], uint8_t txtType, const std::string& text, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(prefix, 6, node)) return Err::NotFound;
    mesh::Sent sent;
    Err e = requestSent("command", mesh_.sendCli(node.key, txtType, text, sent), sent, out);
    if (e == Err::None) console.printf("bluetooth: CLI to %s: %s\n", node.name.c_str(), text.c_str());
    return e;
}

Err CompanionService::requestTelemetry(const meshcore::PublicKey& key, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(key, node)) return Err::NotFound;
    mesh::Sent sent;
    return requestSent("telemetry request", mesh_.requestTelemetry(key, sent), sent, out);
}

Err CompanionService::binaryRequest(const meshcore::PublicKey& key, const uint8_t* data, size_t len, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(key, node)) return Err::NotFound;
    mesh::Sent sent;
    return requestSent("request", mesh_.binaryRequest(key, data, len, sent), sent, out);
}

// To any node (Q434): one off the list goes through the node's transient slots, never onto the list.
Err CompanionService::anonRequest(const meshcore::PublicKey& key, const uint8_t* data, size_t len, companion::Sending& out) {
    mesh::Sent sent;
    return requestSent("anonymous request", mesh_.anonRequest(key, data, len, sent), sent, out);
}

// The phone's own-device page (Q425): everything the device can tell, the position only with a fix.
Err CompanionService::selfTelemetry(std::vector<uint8_t>& lpp) {
    uint8_t buf[mesh::MeshNode::kMaxTelemetry];
    size_t n = companion::encodeTelemetry(mesh_.answers().telemetry(), companion::kTelemBase | companion::kTelemLocation, buf,
                                          sizeof buf);
    lpp.assign(buf, buf + n);
    return Err::None;
}

// The app's slots are the device's channels, as for text (SlotMap).
Err CompanionService::sendChannelData(size_t slot, uint8_t pathLen, const uint8_t* path, uint16_t dataType, const uint8_t* data,
                                      size_t len) {
    int index = slots().indexOf(slot);
    if (index < 0) return Err::NotFound;
    std::string why = mesh_.sendChannelData(static_cast<size_t>(index), pathLen, path, dataType, data, len);
    if (why.empty()) return Err::None;
    console.printf("bluetooth: the app's channel data not sent: %s\n", why.c_str());
    return Err::BadState;
}

Err CompanionService::sendControl(const uint8_t* payload, size_t len) {
    std::string why = mesh_.sendControl(payload, len);
    if (why.empty()) return Err::None;
    console.printf("bluetooth: the app's control data not sent: %s\n", why.c_str());
    return Err::TableFull;  // upstream's answer when it can't go
}

// The node's counts, the radio's noise floor and bad packets, and the time since the start (Q436).
Err CompanionService::statistics(companion::Statistics& s) {
    mesh::Stats n = mesh_.nodeStats();
    s.uptimeS = mesh_.answers().upSeconds();
    s.errFlags = n.errors;
    s.queued = n.queued;
    s.noiseFloor = static_cast<int16_t>(std::lround(mesh_.noiseFloor()));
    s.lastRssi = static_cast<int8_t>(std::clamp<int>(n.lastRssi, -128, 127));
    s.lastSnr = n.lastSnr;
    s.txAirS = n.txAirMs / 1000;
    s.rxAirS = n.rxAirMs / 1000;
    s.recv = n.received;
    s.sent = n.sent;
    s.sentFlood = n.sentFlood;
    s.sentDirect = n.sentDirect;
    s.recvFlood = n.receivedFlood;
    s.recvDirect = n.receivedDirect;
    s.recvErrors = mesh_.badPackets();
    return Err::None;
}

// The owner's console on the device (Q431): the read-only set and the owner's few changes; logged.
// As the console's `set name` (Q443): Settings' rules, out in the next advert.
Err CompanionService::setName(const std::string& name) {
    std::string why = mesh_.answers().setMeshName(name);
    if (!why.empty()) {
        console.printf("bluetooth: the phone's name refused: %s\n", why.c_str());
        return Err::IllegalArg;
    }
    console.println("bluetooth: the mesh name from the phone");
    return Err::None;
}

Err CompanionService::runCli(const std::string& command, std::string& reply) {
    companion::CliReply r = mesh_.runCli(command, companion::CliCaller::Owner);
    console.printf("bluetooth: CLI from the phone: %s -> %s\n", command.c_str(), firstPart(r.text).c_str());
    reply = r.text;
    if (r.reboot) rebootAsked_ = true;  // tick() restarts once the reply has gone out
    return Err::None;
}

// Kept on flash and given back as set (Q439); nothing is scoped on air.
companion::FloodScope CompanionService::defaultScope() {
    companion::FloodScope scope;
    std::string text;
    if (!store_.getString(kFloodScopeKey, text) || text.size() <= 2 * sizeof scope.key) return scope;
    auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < sizeof scope.key; ++i) {
        int hi = digit(text[2 * i]), lo = digit(text[2 * i + 1]);
        if (hi < 0 || lo < 0) return {};  // not ours: none
        scope.key[i] = static_cast<uint8_t>(hi << 4 | lo);
    }
    scope.name = text.substr(2 * sizeof scope.key);
    return scope;
}

Err CompanionService::setDefaultScope(const companion::FloodScope& scope) {
    if (scope.name.empty()) {
        store_.remove(kFloodScopeKey);
        return Err::None;
    }
    store_.putString(kFloodScopeKey, toHex(scope.key, sizeof scope.key) + scope.name);
    return Err::None;
}

void CompanionService::meshResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind,
                                    const uint8_t* data, size_t len) {
    switch (kind) {
        case mesh::ResponseKind::Telemetry: return session_->companion.telemetryResponse(node, data, len);
        case mesh::ResponseKind::Binary:
        case mesh::ResponseKind::Anon: return session_->companion.binaryResponse(tag, data, len);
        case mesh::ResponseKind::Unmatched: return session_->companion.strayResponse(data, len);
        case mesh::ResponseKind::Status: return session_->companion.statusResponse(node, data, len);  // Q478
    }
}

void CompanionService::meshChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                                       size_t len) {
    int slot = slots().slotOf(channel);
    if (slot < 0) return;
    session_->companion.channelDataHeard(static_cast<uint8_t>(slot), pathLen, snr, dataType, data, len);
}

// Zero hop always (Q435): no path.
void CompanionService::meshControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
    session_->companion.controlHeard(snr, static_cast<int8_t>(std::clamp<int>(rssi, -128, 127)), 0, payload, len);
}

// M7 step 2: the status (Q478), a trace and a path discovery (Q479), as the other requests: refused by the Mesh
// Service without real time or while Listening, `01 04`.
Err CompanionService::statusRequest(const meshcore::PublicKey& key, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(key, node)) return Err::NotFound;
    mesh::Sent sent;
    return requestSent("status request", mesh_.requestStatus(key, sent), sent, out);
}

Err CompanionService::tracePath(uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* hashes, size_t len,
                                companion::Sending& out) {
    mesh::Sent sent;  // SENT gives the app its own tag back (the protocol's)
    return requestSent("trace", mesh_.sendTrace(tag, auth, flags, hashes, len, sent), sent, out);
}

Err CompanionService::discoverPath(const meshcore::PublicKey& key, companion::Sending& out) {
    mesh::NodeRecord node;
    if (!mesh_.node(key, node)) return Err::NotFound;
    mesh::Sent sent;
    return requestSent("path discovery", mesh_.discoverPath(key, sent), sent, out);
}

void CompanionService::meshTrace(const mesh::TraceResult& t) {
    companion::TraceData d;
    d.tag = t.tag;
    d.authCode = t.authCode;
    d.flags = t.flags;
    d.hashLen = t.hashLen;
    std::memcpy(d.hashes, t.hashes, sizeof d.hashes);
    d.snrCount = t.snrCount;
    std::memcpy(d.snrs, t.snrs, sizeof d.snrs);
    d.lastSnr = t.lastSnr;
    session_->companion.traceData(d);
}

void CompanionService::meshPathDiscovered(const mesh::DiscoveredPath& p) {
    session_->companion.pathDiscovered(p.node, p.outLen, p.out, p.inLen, p.in);
}

// The RX log (Q480): only while the app is connected, as the Mesh Service is told (setRawLog).
void CompanionService::meshRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) {
    session_->companion.rxLog(snr, static_cast<int8_t>(std::clamp<int>(static_cast<int>(std::lround(rssi)), -128, 127)), raw, len);
}

void CompanionService::printStatus(Out& out) const {
    if (!link_.running()) {
        out.printf("bluetooth: off%s%s\n", startError_.empty() ? "" : ": ", startError_.c_str());
        return;
    }
    out.printf("bluetooth: %s, as %s\n", stateText(link_.state()), advertisedName().c_str());
    std::string peer = link_.peer(), bonded = link_.bondedPhone();
    out.printf("bluetooth: phone %s, MTU %u; bonded: %s\n", peer.empty() ? "-" : peer.c_str(), (unsigned)link_.mtu(),
               bonded.empty() ? "none" : bonded.c_str());
    const BleLink::Stats& s = link_.stats();
    const companion::Companion::Stats& c = session_->companion.stats();
    out.printf("bluetooth: %lu connections, %lu pairings (%lu failed); frames in %lu, out %lu, dropped in %lu, out %lu\n",
               (unsigned long)s.connects.load(), (unsigned long)s.pairings.load(), (unsigned long)s.pairingsFailed.load(),
               (unsigned long)s.framesIn.load(), (unsigned long)s.framesOut.load(), (unsigned long)s.droppedIn.load(),
               (unsigned long)outDropped_);
    out.printf("bluetooth: last encryption status %d, disconnect reason %d (NimBLE's codes)\n",
               link_.diag(BleLink::Diag::EncChange), link_.diag(BleLink::Diag::Disconnect));
    out.printf("bluetooth: app protocol v%u; %lu commands, %lu refused; %u messages waiting for it (%lu dropped)\n",
               (unsigned)session_->companion.appVersion(), (unsigned long)c.framesIn, (unsigned long)c.refused,
               (unsigned)session_->companion.waiting(), (unsigned long)c.dropped);
}

}  // namespace roro
