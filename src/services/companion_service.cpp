#include "platform/memory_holders.h"
#include "services/companion_service.h"


#include <algorithm>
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

// "Nov 13 2026" (__DATE__) as upstream writes its build date: "13 Nov 2026".
std::string buildDate() {
    const char* d = __DATE__;
    std::string day(d + 4, 2);
    if (day[0] == ' ') day.erase(0, 1);
    return day + " " + std::string(d, 3) + " " + std::string(d + 7, 4);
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
    console.printf("bluetooth: on, as %s\n", advertisedName().c_str());
}

void CompanionService::tick(uint32_t nowMs) {
    if (!link_.running()) return;
    if (!settings_.getBool(Setting::Bluetooth)) {  // off: at once, and its memory back (on again takes a restart)
        mesh_.setObserver(nullptr);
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
    if (ready != wasReady_) {
        wasReady_ = ready;
        session_->out.clear();
        session_->companion.connected(ready);
        console.printf("bluetooth: %s\n", ready ? "the app is connected" : "the app went away");
    }
    if (!ready) return;
    uint8_t frame[BleLink::kMaxFrame];
    size_t len = 0;
    for (int i = 0; i < 4 && link_.receive(frame, len); i++) {
        uint32_t refused = session_->companion.stats().refused;
        session_->companion.handle(frame, len);
        if (session_->companion.stats().refused != refused) {
            static const char* const kWhy[] = {"-", "unsupported", "not found", "table full", "bad state", "file error", "illegal argument"};
            const auto& r = session_->companion.lastRefusal();
            uint8_t e = static_cast<uint8_t>(r.err);
            console.printf("bluetooth: the app's command %u (%u bytes) refused: %s\n", (unsigned)r.command, (unsigned)len,
                           e < sizeof kWhy / sizeof *kWhy ? kWhy[e] : "?");
        }
    }
    if (session_->out.empty() && session_->companion.streaming()) session_->companion.poll();  // the contacts, one at a time
    if (!session_->out.empty() && nowMs - lastSentMs_ >= kSendGapMs) {
        if (link_.send(session_->out.front().data(), session_->out.front().size())) lastSentMs_ = nowMs;
        else outDropped_++;  // too long for the phone's MTU, or it just went
        session_->out.pop_front();
    }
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
    if (session_->out.size() >= kOutQueue) {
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
    return {versionString(), buildDate(), "M5Stack Cardputer ADV (roro9stack)"};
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
    c.flags = n.favourite ? 0x01 : 0;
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

void CompanionService::meshLogin(const mesh::LoginResult& result) {
    session_->companion.loginResult(result.key, result.ok, result.permissions);
}

// Rooms (Q339): the app's password is tried, and kept if the room says yes (Q341). Logged in or not is
// the Mesh Service's, since the mesh started; logging out only forgets that (the room keeps its list).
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
