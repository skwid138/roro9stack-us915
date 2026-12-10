#include "services/mesh_service.h"

#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <functional>
#include <cstring>
#include <map>
#include <new>

#include "mesh_identity.h"
#include "mesh_passwords.h"
#include "mesh_view.h"
#include "platform/console.h"
#include "radio_plan.h"
#include "repeater_catalog.h"
#include "platform/clock.h"
#include "platform/sys.h"
#include "platform/card.h"

namespace roro {

namespace {

using mesh::kFolder;
using mesh::kNodesFile;
using mesh::Restored;
constexpr size_t kPerChannel = mesh::Conversations::kPerChannel;
constexpr size_t kNodesRead = 256;  // distinct nodes kept while reading the card; the best go to RAM

// The chip's hardware generator, for making the device's key.
struct EspRng : ::mesh::RNG {
    void random(uint8_t* dest, size_t len) override { esp_fill_random(dest, len); }
};

// Sets readBackEnded_ to its start's generation when the read-back job is gone: run, or dropped by the storage
// task without a card. Held by the job alone, so it goes with the job's last copy.
struct ReadBackEnd {
    ReadBackEnd(std::atomic<uint32_t>& ended, uint32_t generation) : ended(ended), generation(generation) {}
    ~ReadBackEnd() {  // never back to an earlier start's: the newest generation ended stays
        uint32_t seen = ended.load(std::memory_order_relaxed);
        while (seen < generation && !ended.compare_exchange_weak(seen, generation, std::memory_order_release))
            ;
    }
    std::atomic<uint32_t>& ended;
    uint32_t generation;
};

// The first line of a reply, shortened: what the console says a command answered.
std::string firstPart(const std::string& text) {
    std::string out = text.substr(0, text.find('\n'));
    if (out.size() > 48) out = out.substr(0, 45) + "...";
    return out;
}

// nodes.log's lines in order, one at a time, never the whole file: it grows with every advert. A line longer
// than any the device writes (about 700 bytes with an advert, Q481) is skipped, not cut. Storage task only.
void forEachNodeLine(const std::function<void(const std::string&)>& each) {
    constexpr size_t kMaxLine = 1024;
    File f = card::open(kNodesFile, "r");
    if (!f) return;
    std::string line;
    bool tooLong = false;
    while (f.available()) {
        int c = f.read();
        if (c < 0) break;
        if (c != '\n') {
            if (line.size() < kMaxLine) line += static_cast<char>(c);
            else tooLong = true;
            continue;
        }
        if (!tooLong) each(line);
        line.clear();
        tooLong = false;
    }
    f.close();
}

bool onMeshSettings(const lora::RxInfo& rx) {
    lora::RadioSettings m = lora::meshSettings();
    return rx.frequencyHz == m.frequencyHz && rx.bandwidthKHz == m.bwKHz && rx.spreadingFactor == m.sf &&
           rx.syncWord == m.syncWord;
}

}  // namespace

// Nothing here: the first tick starts the mesh. start() runs inside setup(), already deep in the
// main loop's stack, and making the node's key there left 536 bytes of it (1,796 from a tick).
void MeshService::start() {}

// Only with room to spare (Q314); otherwise again every 30 s, saying so once.
void MeshService::enable(uint32_t nowMs) {
    if (node_ || !radio_.present()) return;
    // A read-back of a start gone, handed over after its stop (past its last check): freed before the
    // heap is measured, as it would be held while the mesh is off.
    dropLoaded();
    if (lastTryMs_ && nowMs - lastTryMs_ < kRetryMs) return;
    lastTryMs_ = nowMs ? nowMs : 1;
    uint32_t free = sys::freeHeap();
    if (free < kStartFloor || sys::largestBlock() < sizeof(mesh::MeshNode) + 1024)
        node_.reset();
    else
        node_.reset(new (std::nothrow) mesh::MeshNode(*this, *this));
    if (!node_) {
        if (!short_)
            console.printf("mesh: not started, %u B free (%u B needed): trying again every 30 s\n", (unsigned)free,
                           (unsigned)kStartFloor);
        short_ = true;
        return;
    }
    short_ = false;
    lastTryMs_ = 0;
    ::mesh::LocalIdentity own;
    keyed_ = storedIdentity(own);
    node_->begin(keyed_ ? &own : nullptr);
    node_->setRawLog(rawLog_);  // the phone may be connected already (Q480)
    node_->setPathHashMode(pathHashMode());  // before anything floods (Q490)
    channelText_.clear();
    applyChannels();
    readSeq_ = radio_.received();  // from now on
    advertised_ = false;
    restored_ = false;
    nodesRead_ = false;
    std::vector<mesh::ChannelSpec> channels = node_->channels();
    // The private conversations are read back once a boot: after an off and on (or a key imported) they
    // are still in RAM, as without a card, and read again they would show twice. A boot without the card
    // reads them at the first start after it is in (the job runs only with a card); what came meanwhile
    // stays, after them ("restored, then live": DirectHistory::restore).
    bool directToo = !directRestored_;
    // The node lines this start writes before the job runs reach the node live: the job leaves them out,
    // so that an advert's line (no favourite, since 0) can't stand for the node's own marks. A message's
    // line it reads, and the history leaves it out if it has the message (sameAsCard).
    uint32_t startUtc = utc();
    // The job is this start's: one queued by an earlier start (enable() then restart() at the first
    // Sending queue two back to back) reads nothing, or drops what it read (Loaded).
    uint32_t generation = generation_.load(std::memory_order_relaxed) + 1;
    generation_.store(generation, std::memory_order_release);
    auto ended = std::make_shared<ReadBackEnd>(readBackEnded_, generation);
    storage_.runJob([this, channels, directToo, startUtc, generation, ended]() {
        if (generation_.load(std::memory_order_acquire) != generation) return;
        std::unique_ptr<Loaded> out(new (std::nothrow) Loaded);
        if (!out) return;
        out->generation = generation;
        out->directToo = directToo;
        loadNodes(*out, channels, startUtc);
        if (generation_.load(std::memory_order_acquire) != generation) return;  // stopped or started again
        // Handed over whole; one this replaces was never taken (a stale one): freed here, as its owner.
        delete loaded_.exchange(out.release(), std::memory_order_acq_rel);
    });
    radio_.listen(RadioService::Mesh, true);
    console.printf("mesh: listening (MeshCore)%s\n", keyed_ ? ", with this device's key" : ", receive only");
}

// Runs `job` on a task of its own with an 8 KB stack, and waits: upstream's key check and making a
// key take more stack than the main loop has to spare (M5 step 2: it overflowed). As the SSH App
// makes its key.
static bool onOwnStack(const std::function<void()>& job) {
    struct Ctx {
        std::function<void()> job;
        SemaphoreHandle_t done;
    };
    Ctx* ctx = new (std::nothrow) Ctx{job, xSemaphoreCreateBinary()};
    if (!ctx || !ctx->done) return false;
    auto entry = [](void* p) {
        Ctx* c = static_cast<Ctx*>(p);
        c->job();
        xSemaphoreGive(c->done);
        vTaskDelete(nullptr);
    };
    if (xTaskCreatePinnedToCore(entry, "meshkey", 8192, ctx, 1, nullptr, 1) != pdPASS) {
        vSemaphoreDelete(ctx->done);
        delete ctx;
        return false;
    }
    xSemaphoreTake(ctx->done, portMAX_DELAY);
    vSemaphoreDelete(ctx->done);
    delete ctx;
    return true;
}

// The main loop's: the read-back handed over and not applied, if any, is taken and freed.
void MeshService::dropLoaded() { delete loaded_.exchange(nullptr, std::memory_order_acquire); }

bool MeshService::storedIdentity(::mesh::LocalIdentity& out) const {
    const std::string& hex = settings_.getString(Setting::MeshKey);
    if (hex.empty()) return false;
    std::string why;
    if (mesh::decodeIdentity(hex, out, &why, false)) return true;
    console.printf("mesh: the stored key can't be used (%s)\n", why.c_str());
    return false;
}

void MeshService::restart() {
    if (!node_) return;
    disable();
    enable(nowMs());
}

bool MeshService::sending() const {
    return node_ && settings_.getBool(Setting::MeshSend) && settings_.canTransmit();
}

std::string MeshService::publicKey() const { return mesh::storedPublicKey(settings_.getString(Setting::MeshKey)); }

std::string MeshService::exportKey() const { return settings_.getString(Setting::MeshKey); }

std::string MeshService::importKey(const std::string& hex) {
    ::mesh::LocalIdentity id;
    std::string why;
    bool ok = false;
    if (!onOwnStack([&]() { ok = mesh::decodeIdentity(hex, id, &why); })) return "not enough memory to check it";
    if (!ok) return why;
    if (!settings_.setString(Setting::MeshKey, mesh::encodeIdentity(id))) return "it couldn't be kept";
    console.printf("mesh: this device is now %s\n", mesh::publicKeyHex(id).substr(0, 16).c_str());
    restart();
    return "";
}

void MeshService::disable() {
    if (!node_) return;
    node_->stop();  // private messages on their way: Failed, their status lines written (onSendUpdate)
    radio_.listen(RadioService::Mesh, false);
    node_.reset();
    // A read-back under way is this start's: dropped, so it isn't held while the mesh is off.
    generation_.store(generation_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    dropLoaded();
    rooms_.clear();  // logged in or not, as the next start finds out
    conversations_.stop();
    ++revision_;
    console.println("mesh: off");
}

void MeshService::applyChannels() {
    const std::string& text = settings_.getString(Setting::MeshChannels);
    channelText_ = text;
    std::vector<mesh::ChannelSpec> list;
    if (!mesh::parseChannelList(text, list, &channelError_)) {
        console.printf("mesh: the channel list can't be used (%s): Public only\n", channelError_.c_str());
        list = {mesh::publicChannel()};
    } else {
        channelError_.clear();
    }
    node_->setChannels(list);
    conversations_.setChannels(node_->channels());  // each channel keeps its messages by name
    ++revision_;
}

// nodes.log has a line per advert; the lines of each node come together by mergeNodeLines (the newest
// advert's, a room's "since" the largest), and the most recently heard of them (as many as upstream's
// table holds) are given to the node. A room left out of the table hands over its "since" apart.
void MeshService::loadNodes(Loaded& loaded, const std::vector<mesh::ChannelSpec>& channels, uint32_t startUtc) {
    std::map<std::string, mesh::NodeRecord> found;
    forEachNodeLine([&](const std::string& line) {
        mesh::NodeRecord n;
        if (!mesh::parseNodeLine(line, n)) return;
        std::string key = n.keyHex();
        auto it = found.find(key);
        if (it == found.end()) {
            found[key] = n;
        } else {
            // A line heard since this start began was written by this start's node, before the
            // card was read (its lines are flushed before the job runs): it can't know the marks,
            // so it doesn't clear a favourite or permissions the card holds (mergeCardNodeLines).
            it->second = mesh::mergeCardNodeLines(it->second, n, startUtc);
        }
        if (found.size() > kNodesRead) {  // forget the least recently heard, a favourite last (Q336)
            auto oldest = std::min_element(found.begin(), found.end(), [](const auto& a, const auto& b) {
                if (a.second.favourite != b.second.favourite) return !a.second.favourite;
                return a.second.heardUtc < b.second.heardUtc;
            });
            found.erase(oldest);
        }
    });
    std::vector<mesh::NodeRecord> out;
    for (auto& kv : found) out.push_back(kv.second);
    // The favourites first (Q336), then the most recently heard, to fill the table.
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.favourite != b.favourite) return a.favourite;
        return a.heardUtc > b.heardUtc;
    });
    // The rooms that don't make the table keep their "since" for their next advert (Q342), the most
    // recently heard first: the main loop picks which, those with a password kept before the others.
    std::vector<KeptSince> since;
    for (size_t i = MAX_CONTACTS; i < out.size(); ++i)
        if (out[i].syncSince) {
            KeptSince k;
            k.key = out[i].key;
            k.since = out[i].syncSince;
            since.push_back(k);
        }
    if (out.size() > MAX_CONTACTS) out.resize(MAX_CONTACTS);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.heardUtc < b.heardUtc; });  // oldest first: upstream fills its table in order
    loaded.nodes = std::move(out);
    loaded.since = std::move(since);
    loadHistory(loaded, channels, found);
}

namespace {

// The lines of a file's last `tail` bytes, in order, to `each`: a conversation's newest messages.
void readTail(const std::string& path, size_t tail, const std::function<void(const std::string&)>& each) {
    File f = card::open(path.c_str(), "r");
    if (!f) return;
    size_t size = f.size();
    bool partial = size > tail;
    if (partial) f.seek(size - tail);
    std::string line;
    while (f.available()) {
        int c = f.read();
        if (c < 0) break;
        if (c != '\n') {
            if (line.size() < 400) line += static_cast<char>(c);
            continue;
        }
        if (!partial) each(line);
        partial = false;  // the first line of a tail is cut: skipped
        line.clear();
    }
    f.close();
}

}  // namespace

void MeshService::loadHistory(Loaded& loaded, const std::vector<mesh::ChannelSpec>& channels,
                              const std::map<std::string, mesh::NodeRecord>& known) {
    constexpr size_t kTail = 12 * 1024;  // 50 messages of up to 160 bytes and their status lines, and room
    mesh::RestoredList out;
    for (size_t i = 0; i < channels.size(); ++i) {
        mesh::HistoryReader reader(static_cast<uint8_t>(i), kPerChannel);
        readTail(mesh::channelPath(channels[i]), kTail,
                 [&](const std::string& line) { reader.line(line); });
        for (mesh::ChannelMessage& m : reader.messages()) {
            Restored r;
            r.channel = channels[i].name;
            r.message = std::move(m);
            out.push_back(std::move(r));
        }
        mesh::keepNewest(out, mesh::Conversations::kHistoryBytes, mesh::Conversations::kDirectBytes);
    }
    // The private conversations most recently written to, as many as are kept in RAM; each named by the
    // node on the card whose key starts as its file's name.
    std::vector<std::pair<time_t, std::string>> files;
    if (loaded.directToo)
        card::forEachEntry(kFolder, 500, [&](File& e) {  // more than the nodes kept: the newest are what's wanted
            std::string name = e.name();
            size_t slash = name.rfind('/');
            if (slash != std::string::npos) name = name.substr(slash + 1);
            if (!mesh::directFilePrefix(name).empty()) files.emplace_back(e.getLastWrite(), name);
            return true;
        });
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (files.size() > mesh::DirectHistory::kThreads) files.resize(mesh::DirectHistory::kThreads);
    for (const auto& file : files) {
        const mesh::NodeRecord* node = nullptr;
        for (const auto& kv : known)
            if (kv.first.compare(0, 8, mesh::directFilePrefix(file.second)) == 0) node = &kv.second;
        if (!node) continue;  // no node with that key on the card: its messages stay in the file
        mesh::HistoryReader reader(0, kPerChannel);
        readTail(std::string(kFolder) + "/" + file.second, kTail, [&](const std::string& line) { reader.line(line); });
        for (mesh::ChannelMessage& m : reader.messages()) {
            Restored r;
            r.node = node->key;
            r.nodeName = node->name;
            r.message = std::move(m);
            out.push_back(std::move(r));
        }
        mesh::keepNewest(out, mesh::Conversations::kHistoryBytes, mesh::Conversations::kDirectBytes);
    }
    mesh::keepNewest(out, mesh::Conversations::kHistoryBytes, mesh::Conversations::kDirectBytes);  // oldest first
    loaded.messages = std::move(out);
}

void MeshService::tick(uint32_t nowMs) {
    answerAdverts();  // the card's, read with the mesh on or off
    bool want = settings_.getBool(Setting::MeshEnabled);
    if (want && !node_) enable(nowMs);
    if (!want) {
        if (node_) disable();
        lastTryMs_ = 0;
        short_ = false;
    }
    if (!node_) {
        dropLoaded();  // one handed over after the stop: not held while the mesh is off
        return;
    }
    if (settings_.getString(Setting::MeshChannels) != channelText_) applyChannels();
    node_->setPathHashMode(pathHashMode());  // Q490: however Settings got it
    // The first time Mesh is "Sending" (Q306, Q316): the device's key is made, kept, and used from now on.
    if (sending() && !hasIdentity()) {
        ::mesh::LocalIdentity id;
        if (!onOwnStack([&]() {
                EspRng rng;
                id = mesh::makeIdentity(rng);
            }))
            return;  // no memory for the task now: next tick
        settings_.setString(Setting::MeshKey, mesh::encodeIdentity(id));
        console.printf("mesh: this device's key made: %s\n", mesh::publicKeyHex(id).substr(0, 16).c_str());
        restart();
        return;
    }
    if (node_ && hasIdentity() && !keyed_) {  // a key came in some other way while running
        restart();
        return;
    }
    // The read-back, once its job has handed it over (Loaded): one of an earlier start is only freed.
    if (!restored_) {
        // Whether the job has ended is read first: a hand-over it made before it ended is then seen below.
        bool ended = readBackEnded_.load(std::memory_order_acquire) == generation_.load(std::memory_order_relaxed);
        if (std::unique_ptr<Loaded> done{loaded_.exchange(nullptr, std::memory_order_acquire)};
            done && done->generation == generation_.load(std::memory_order_relaxed))
            applyLoaded(*done);
        else if (ended && !nodesRead_)
            nodesRead_ = true;  // nothing read (no card, or no memory for it): the list is what was heard
    }
    // This start's advert (Q309): zero-hop, once Sending with a key and the time known, and the radio listening
    // on the mesh's settings: queued before that, after `mesh on`, the radio refused it and it was never sent.
    if (!advertised_ && keyed_ && sending() && utc() != 0 && radio_.onMesh()) advertised_ = advertise(false).empty();
    readRadio();
    node_->loop();
}

void MeshService::applyLoaded(Loaded& done) {
    for (const mesh::NodeRecord& n : done.nodes) node_->restore(n);
    if (!done.nodes.empty()) console.printf("mesh: %u nodes from the card\n", (unsigned)done.nodes.size());
    // The rooms left out: those with a password kept first (a login is likely), as many as the node keeps.
    mesh::NodePasswords passwords(settings_.getString(Setting::MeshRooms));
    std::stable_partition(done.since.begin(), done.since.end(), [&](const KeptSince& k) { return passwords.has(k.key); });
    for (const KeptSince& k : done.since) node_->keepSince(k.key, k.since);
    if (done.directToo) directRestored_ = true;  // the job ran: a card was there
    // The history, oldest first, as it came, "restored, then live": what came since the start goes after it,
    // as it is, and one of its messages on the card too isn't read twice (MessageHistory::restore). Each
    // channel by name (the list may have changed meanwhile); the private conversations by the same rule
    // (DirectHistory::restore), those kept since a boot without the card or heard since the start after them.
    size_t restored = conversations_.restore(done.messages);
    if (restored) console.printf("mesh: %u messages from the card\n", (unsigned)restored);
    ++revision_;
    restored_ = true;
    nodesRead_ = true;
}

bool MeshService::keepsPassword(const meshcore::PublicKey& key) {
    return mesh::NodePasswords(settings_.getString(Setting::MeshRooms)).has(key);
}

void MeshService::readRadio() {
    uint32_t newest = radio_.received();
    if (newest - readSeq_ > radio_.ringSize()) readSeq_ = newest - radio_.ringSize();  // the rest has left the ring
    for (uint32_t seq = readSeq_ + 1; seq <= newest; ++seq) {
        RadioPacket p;
        if (!radio_.packet(seq, p)) continue;
        if (!p.crcOk) {
            ++badCrc_;
            continue;
        }
        if (!onMeshSettings(p.rx)) {  // the Scanner's, on other settings
            ++wrongSettings_;
            continue;
        }
        node_->receive(p.data, p.len, p.rx.rssi, p.rx.snr);
    }
    readSeq_ = newest;
}

// What upstream would transmit: only while Mesh is Sending (Q316), never without the time (Q308: a
// node that thinks it is 1970 is ignored, then looks like a replay), and through the Radio Service,
// which holds the hour's airtime (Q305).
bool MeshService::send(const uint8_t* data, size_t len) {
    if (!sending()) return false;
    if (utc() == 0) {
        ++clockRefused_;
        return false;
    }
    uint32_t wait = 0;
    RadioService::TxResult r = radio_.transmit(data, len, &wait);
    if (r != RadioService::TxResult::Queued)
        console.printf("mesh: not sent, %s\n", RadioService::txResultText(r));
    return r == RadioService::TxResult::Queued;
}

bool MeshService::sendDone() { return !radio_.txBusy(); }

uint32_t MeshService::airtimeFor(size_t len) {
    lora::RadioSettings m = lora::meshSettings();
    return lora::airtimeMs(len, m.sf, m.bwKHz, m.cr, m.preamble);
}

std::string MeshService::advertise(bool flood) {
    // The same answer as a message's (re-check item 11): an advert queued while the Scanner had the radio, or
    // with the hour's airtime spent, was refused by the radio and never sent.
    if (std::string why = sendable(); !why.empty()) return why;
    double lat = 0, lon = 0;
    bool hasPosition = advertPosition(lat, lon);
    if (!node_->advertise(flood, settings_.getString(Setting::LongName), hasPosition, lat, lon))
        return "no packet free: try again";
    console.printf("mesh: advert queued, %s%s\n", flood ? "flood (every repeater passes it on)" : "zero-hop",
                   hasPosition ? ", with a position" : "");
    return "";
}

uint32_t MeshService::millis() { return nowMs(); }

uint32_t MeshService::utc() {
    int64_t t = clock_.utcNow();
    return t > 0 ? static_cast<uint32_t>(t) : 0;
}

void MeshService::random(uint8_t* out, size_t len) { esp_fill_random(out, len); }

bool MeshService::advertPosition(double& lat, double& lon) const {
    const gnss::GnssState& g = gnss_.state();
    bool known = gnss_.on() && g.positionValid && g.fix != gnss::FixType::None;
    return mesh::advertPosition(static_cast<mesh::AdvertPosition>(settings_.getInt(Setting::MeshPosition)), known,
                                g.latitude, g.longitude, lat, lon);
}

void MeshService::onNode(const mesh::NodeRecord& node, bool isNew) { onAdvert(node, isNew, nullptr, 0); }

// A node's line, with its advert as received when it comes from one (Q481): only on the card.
void MeshService::onAdvert(const mesh::NodeRecord& node, bool isNew, const uint8_t* raw, size_t len) {
    ++revision_;
    storage_.appendLine(kNodesFile, mesh::formatNodeLine(node, raw, len));
    ++nodesSaved_;
    if (observer_) observer_->meshNode(node);
    if (echo_ || isNew)
        console.printf("mesh: %s %s \"%s\" (%s), %d dBm, SNR %.1f, %u hops%s\n", isNew ? "new node" : "node",
                       node.shortKey().c_str(), node.name.c_str(), mesh::nodeTypeName(node.type), node.rssi, node.snr,
                       node.hops, node.hasLocation ? ", with a position" : "");
}

void MeshService::notify(const std::string& text) {
    NotificationLevel level = settings_.getBool(Setting::MeshSound) ? NotificationLevel::Message : NotificationLevel::Quiet;
    bus_.publish(Event::notification(text.c_str(), level, NotificationSource::Mesh));
}

void MeshService::onChannelMessage(const mesh::ChannelMessage& message) {
    std::string notice = conversations_.heard(message);
    ++revision_;
    if (observer_) observer_->meshChannelMessage(message);
    if (!notice.empty()) notify(notice);
    const std::vector<mesh::ChannelSpec>& list = conversations_.channels();
    if (echo_ && message.channel < list.size())
        console.printf("mesh: [%s] %s (%d dBm, %u hops)\n", list[message.channel].name.c_str(), message.text.c_str(),
                       message.rssi, message.hops);
}

void MeshService::viewing(int channel) {
    if (conversations_.viewing(channel)) ++revision_;
}

bool MeshService::saving() const {
    StorageState card = storage_.state();
    return card.present && card.logsAllowed;
}

void MeshService::onDirectMessage(const mesh::DirectMessage& message) {
    if (message.roomPost) {  // the room's "since" moved past it: kept with the node (Q342)
        mesh::NodeRecord room;
        if (node_->node(message.node, room)) storage_.appendLine(kNodesFile, mesh::formatNodeLine(room));
    }
    std::string notice = conversations_.heard(message, message.roomPost ? authorName(message.author) : "");
    ++revision_;
    if (!notice.empty()) notify(notice);
    if (observer_) observer_->meshDirectMessage(message);
    if (echo_)
        console.printf("mesh: [private from %s] %s (%d dBm, %u hops)\n", message.nodeName.c_str(), message.text.c_str(),
                       message.rssi, message.hops);
}

// A node's reply to a command the phone sent it (Q427): in its conversation, never unread and no Notification;
// or a command from a node not allowed to run one here (Q428): for the phone only, and said on the console.
// The reply of a command sent from the Repeater Admin App goes to the App alone (Q474), without its prefix in the
// conversation; a password in it is masked there whoever asked (Q473).
void MeshService::onCliMessage(const mesh::DirectMessage& message) {
    if (message.txtType == 1) {
        const CliSent* sent = cliSentFor(message);
        bool fromApp = sent && sent->fromApp;
        mesh::DirectMessage shown = message;
        shown.text = rpt::maskReply(sent ? std::string_view(sent->text) : std::string_view(), message.text);
        std::string_view prefix, rest;
        if (fromApp && rpt::splitPrefix(shown.text, prefix, rest)) shown.text = std::string(rest);
        conversations_.commandReply(shown);
        ++revision_;
        if (fromApp) {  // the App's, even when it has closed since: never the phone's
            if (admin_ && message.node == adminKey_) admin_->meshDirectMessage(message);
            return;
        }
    } else {
        console.printf("mesh: a command from %s, not allowed commands here: %s\n", message.nodeName.c_str(),
                       message.text.c_str());
    }
    if (observer_) observer_->meshDirectMessage(message);
}

// A command from a node allowed them (Q428-Q430), past the replay check: the read-only set, logged.
std::string MeshService::onCliCommand(const mesh::NodeRecord& node, const std::string& text) {
    companion::CliReply reply = runCli(text, companion::CliCaller::Node);
    console.printf("mesh: CLI from %s: %s -> %s\n", node.name.c_str(), text.c_str(), firstPart(reply.text).c_str());
    return reply.text;
}

// What a node allowed telemetry is given (Q424, Q432): the kinds the node may have, the position only with a fix.
size_t MeshService::onTelemetryRequest(const mesh::NodeRecord& node, uint8_t kinds, uint8_t* out, size_t max) {
    companion::Telemetry t = answers_.telemetry();
    size_t n = companion::encodeTelemetry(t, kinds, out, max);
    bool position = (kinds & mesh::kTelemetryLocation) && t.fix;
    console.printf("mesh: telemetry for %s: the battery and the temperature%s\n", node.name.c_str(),
                   position ? ", and the position" : "");
    return n;
}

// An answer to the Repeater Admin App's request goes to the App alone, by its tag (Q474).
void MeshService::onResponse(const meshcore::PublicKey& node, uint32_t tag, mesh::ResponseKind kind,
                             const uint8_t* data, size_t len) {
    if (adminTag(tag, true)) {
        if (admin_) admin_->meshResponse(node, tag, kind, data, len);
        return;
    }
    if (observer_) observer_->meshResponse(node, tag, kind, data, len);
}

void MeshService::onTrace(const mesh::TraceResult& trace) {
    if (adminTag(trace.tag, true)) {
        if (admin_) admin_->meshTrace(trace);
        return;
    }
    if (observer_) observer_->meshTrace(trace);
}

void MeshService::onPathDiscovered(const mesh::DiscoveredPath& path) {
    if (observer_) observer_->meshPathDiscovered(path);
}

void MeshService::onRawPacket(float snr, float rssi, const uint8_t* raw, size_t len) {
    if (observer_) observer_->meshRawPacket(snr, rssi, raw, len);
}

void MeshService::onRawData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
    if (observer_) observer_->meshRawData(snr, rssi, payload, len);
}

void MeshService::setRawLog(bool on) {
    rawLog_ = on;
    if (node_) node_->setRawLog(on);
}

// Bytes, not text (Q433): for the phone's app only, never in the Mesh App.
void MeshService::onChannelData(uint8_t channel, float snr, uint8_t pathLen, uint16_t dataType, const uint8_t* data,
                                size_t len) {
    if (observer_) observer_->meshChannelData(channel, snr, pathLen, dataType, data, len);
}

void MeshService::onControlData(float snr, int16_t rssi, const uint8_t* payload, size_t len) {
    if (observer_) observer_->meshControlData(snr, rssi, payload, len);
}

std::string MeshService::authorName(const uint8_t prefix[4]) const {
    for (const mesh::NodeRecord& n : node_->nodes())
        if (n.key.startsWith(prefix, 4)) return n.name;
    char hex[9];
    std::snprintf(hex, sizeof hex, "%02x%02x%02x%02x", prefix[0], prefix[1], prefix[2], prefix[3]);
    return hex;
}

std::string MeshService::nameOf(const meshcore::PublicKey& key) const {
    mesh::NodeRecord n;
    return node(key, n) ? n.name : "";
}

MeshService::Room* MeshService::roomOf(const meshcore::PublicKey& key) {
    for (Room& r : rooms_)
        if (r.key == key) return &r;
    return nullptr;
}

MeshService::RoomState MeshService::roomState(const meshcore::PublicKey& key) const {
    for (const Room& r : rooms_)
        if (r.key == key) return r.state;
    return RoomState::Out;
}

bool MeshService::roomPasswordKept(const meshcore::PublicKey& key) const {
    return mesh::NodePasswords(settings_.getString(Setting::MeshRooms)).has(key);
}

std::string MeshService::login(const meshcore::PublicKey& key, const std::string& password) {
    std::string why = sendable();
    if (!why.empty()) return why;
    std::string pw = password;
    if (pw.empty() && !mesh::NodePasswords(settings_.getString(Setting::MeshRooms)).find(key, pw)) return "no password kept";
    // Cut to 15, as upstream's sendLogin does, not refused: a repeater keeps only the first 15 of what `password`
    // set (its prefs hold 16 bytes), and the phone's app sends the password as it was typed (2026-12-10: 28).
    if (pw.size() > mesh::NodePasswords::kMaxPassword) pw.resize(mesh::NodePasswords::kMaxPassword);
    if (!node_->login(key, pw, &why)) return why;
    Room* r = roomOf(key);
    if (!r) {
        rooms_.push_back({});
        r = &rooms_.back();
        r->key = key;
    }
    r->state = RoomState::LoggingIn;
    r->password = pw;
    ++revision_;
    return "";
}

void MeshService::logout(const meshcore::PublicKey& key) {
    Room* r = roomOf(key);
    if (r) r->state = RoomState::Out;
    ++revision_;
}

void MeshService::forgetRoomPassword(const meshcore::PublicKey& key) {
    mesh::NodePasswords p(settings_.getString(Setting::MeshRooms));
    p.forget(key);
    settings_.setString(Setting::MeshRooms, p.text());
}

// A room's answer is a Notification (M6); a repeater's or a sensor's isn't (the App or the phone shows it), and
// the Repeater Admin App's own login is answered to the App alone.
void MeshService::onLogin(const mesh::LoginResult& result) {
    Room* r = roomOf(result.key);
    bool forApp = adminLogin_ && result.key == adminKey_;
    if (forApp) adminLogin_ = false;
    bool room = result.nodeType == 3 || result.nodeType == 0;
    std::string name = nameOf(result.key);
    if (name.empty()) name = room ? "the room" : "the repeater";
    if (r) {
        r->state = result.ok ? RoomState::In : RoomState::Refused;
        if (result.ok && !r->password.empty()) {  // the password that worked is kept (Q341)
            mesh::NodePasswords p(settings_.getString(Setting::MeshRooms));
            if (p.set(result.key, r->password)) settings_.setString(Setting::MeshRooms, p.text());
        }
        r->password.clear();
    }
    ++revision_;
    if (room) notify(name + (result.ok ? ": logged in" : ": the password was refused"));
    else
        console.printf("mesh: %s: %s\n", name.c_str(), !result.ok ? "the login was refused" : result.admin ? "logged in as admin" : "logged in");
    if (forApp) {
        if (admin_) admin_->meshLogin(result);
    } else if (observer_) {
        observer_->meshLogin(result);
    }
}

void MeshService::onSendUpdate(const mesh::SendUpdate& update) {
    mesh::MessageState s = update.state == mesh::SendState::Sent        ? mesh::MessageState::Sent
                           : update.state == mesh::SendState::Delivered ? mesh::MessageState::Delivered
                           : update.state == mesh::SendState::Failed    ? mesh::MessageState::Failed
                                                                        : mesh::MessageState::Repeated;
    if (conversations_.update(update, utc())) ++revision_;  // a status line on the card too (Q338)
    if (observer_) observer_->meshSendUpdate(update);
    if (echo_ || s == mesh::MessageState::Failed)
        console.printf("mesh: message %lu %s%s\n", (unsigned long)update.id, mesh::messageStateText(s),
                       s == mesh::MessageState::Sent && update.attempt ? (", attempt " + std::to_string(update.attempt + 1)).c_str() : "");
}

void MeshService::onPathUpdated(const meshcore::PublicKey& key) {
    if (observer_) observer_->meshPathUpdated(key);
}

bool MeshService::route(const meshcore::PublicKey& key, mesh::Route& out) const { return node_ && node_->route(key, out); }

bool MeshService::advertRoute(const uint8_t prefix[7], mesh::AdvertRoute& out) const {
    return node_ && node_->advertRoute(prefix, out);
}

bool MeshService::forget(const meshcore::PublicKey& key) {
    if (!node_ || !node_->forget(key)) return false;
    ++revision_;
    return true;
}

bool MeshService::forgetRoute(const meshcore::PublicKey& key) { return node_ && node_->forgetRoute(key); }

void MeshService::viewingDirect(const meshcore::PublicKey* node) {
    if (conversations_.viewingDirect(node)) ++revision_;
}

std::string MeshService::sendable() const {
    if (!node_) return "the mesh is off";
    if (!settings_.getBool(Setting::MeshSend)) return "Mesh is Listening: choose Sending in Settings";
    if (!sending()) return "confirm the Region in Settings first";
    if (!keyed_) return "no key yet";
    if (const_cast<MeshService*>(this)->utc() == 0) return "waiting for the time (Wi-Fi or a GNSS fix)";
    if (radio_.meshPaused()) return "the LoRa Scanner has the radio";
    // Q305: when the hour's airtime is spent, sending waits, and says how long. Asked for the
    // longest message, so a message that goes now doesn't stop at the Radio Service after all.
    uint32_t wait = radio_.airtimeWaitMs(const_cast<MeshService*>(this)->airtimeFor(MAX_TRANS_UNIT));
    if (wait) {
        uint32_t minutes = (wait + 59999) / 60000;
        return "the hour's airtime is spent: " + std::to_string(minutes) + (minutes == 1 ? " minute" : " minutes") + " to wait";
    }
    return "";
}

std::string MeshService::sendChannel(size_t channel, const std::string& text) {
    std::string why = sendable();
    if (!why.empty()) return why;
    const std::string& name = settings_.getString(Setting::LongName);
    uint32_t id = node_->sendChannel(static_cast<uint8_t>(channel), name, text, &why);
    if (!id) return why;
    mesh::ChannelMessage sent = conversations_.sentChannel(channel, id, name + ": " + text, utc());
    ++revision_;
    // The companion app shows the channel too: told of this device's own, as of what it hears (the app
    // leaves out what it sent itself, which it shows already).
    if (observer_) observer_->meshChannelMessage(sent);
    return "";
}

std::string MeshService::sendDirect(const meshcore::PublicKey& node, const std::string& text, uint32_t* idOut) {
    std::string why = sendable();
    if (!why.empty()) return why;
    uint32_t id = node_->sendDirect(node, text, &why);  // queued: it goes at the next loop()
    if (!id) return why;
    if (idOut) *idOut = id;
    conversations_.sentDirect(node, nameOf(node), id, text, utc());
    ++revision_;
    return "";
}

std::string MeshService::sendCli(const meshcore::PublicKey& node, uint8_t txtType, const std::string& text,
                                 mesh::Sent& out) {
    std::string why = sendable();
    if (!why.empty()) return why;
    if (!node_->sendCli(node, txtType, text, out, &why)) return why.empty() ? "not sent" : why;
    conversations_.commandSent(node, nameOf(node), rpt::maskCommand(text), utc());  // Q473
    rememberCli(node, text, false);
    ++revision_;
    return "";
}

std::string MeshService::requestStatus(const meshcore::PublicKey& node, mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->requestStatus(node, out, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::sendTrace(uint32_t tag, uint32_t authCode, uint8_t flags, const uint8_t* hashes, size_t len,
                                   mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->sendTrace(tag, authCode, flags, hashes, len, out, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::discoverPath(const meshcore::PublicKey& node, mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->discoverPath(node, out, &why) && why.empty()) why = "not sent";
    return why;
}

// The Repeater Admin App (Q467-Q475).
void MeshService::setAdmin(MeshObserver* admin, const meshcore::PublicKey* repeater) {
    admin_ = admin;
    if (repeater && *repeater != adminKey_) {
        adminKey_ = *repeater;
        adminLogin_ = false;
    }
    if (!admin) adminLogin_ = false;
}

std::string MeshService::realTime() const {
    if (const_cast<MeshService*>(this)->utc()) return "";
    return "No real time yet: the repeater would drop it as a replay. Wi-Fi, a GNSS fix or the phone sets the clock";
}

std::string MeshService::adminLogin(const meshcore::PublicKey& node, const std::string& password) {
    std::string why = node_ ? realTime() : "the mesh is off";
    if (why.empty()) why = login(node, password);
    if (why.empty()) adminLogin_ = node == adminKey_;
    return why;
}

std::string MeshService::adminCli(const meshcore::PublicKey& node, const std::string& text, const std::string& shown,
                                  mesh::Sent& out) {
    std::string why = node_ ? realTime() : "the mesh is off";
    if (why.empty()) why = sendable();
    if (!why.empty()) return why;
    if (!node_->sendCli(node, 1, text, out, &why)) return why.empty() ? "not sent" : why;
    conversations_.commandSent(node, nameOf(node), shown, utc());
    rememberCli(node, text, true);
    ++revision_;
    return "";
}

std::string MeshService::adminRequest(const meshcore::PublicKey& node, AdminAsk ask, const uint8_t* data, size_t len,
                                      mesh::Sent& out) {
    std::string why = node_ ? realTime() : "the mesh is off";
    if (why.empty()) why = sendable();
    if (!why.empty()) return why;
    bool ok = ask == AdminAsk::Status      ? node_->requestStatus(node, out, &why)
              : ask == AdminAsk::Telemetry ? node_->requestTelemetry(node, out, &why)
                                           : node_->binaryRequest(node, data, len, out, &why);
    if (!ok) return why.empty() ? "not sent" : why;
    adminTags_.push_back(out.tag);
    if (adminTags_.size() > 8) adminTags_.erase(adminTags_.begin());
    return "";
}

std::string MeshService::adminTrace(uint8_t flags, const uint8_t* hashes, size_t len, mesh::Sent& out) {
    std::string why = sendable();
    if (!why.empty()) return why;
    uint32_t tag = 0, auth = 0;
    esp_fill_random(&tag, sizeof tag);
    esp_fill_random(&auth, sizeof auth);
    if (!node_->sendTrace(tag, auth, flags, hashes, len, out, &why)) return why.empty() ? "not sent" : why;
    adminTags_.push_back(tag);
    if (adminTags_.size() > 8) adminTags_.erase(adminTags_.begin());
    return "";
}

bool MeshService::adminTag(uint32_t tag, bool take) {
    auto it = std::find(adminTags_.begin(), adminTags_.end(), tag);
    if (it == adminTags_.end()) return false;
    if (take) adminTags_.erase(it);
    return true;
}

bool MeshService::keepPassword(const meshcore::PublicKey& node, const std::string& password) {
    mesh::NodePasswords p(settings_.getString(Setting::MeshRooms));
    return p.set(node, password) && settings_.setString(Setting::MeshRooms, p.text());
}

uint32_t MeshService::answerTimeoutMs(const meshcore::PublicKey& node) const {
    lora::RadioSettings m = lora::meshSettings();
    uint32_t air = lora::airtimeMs(MAX_TRANS_UNIT, m.sf, m.bwKHz, m.cr, m.preamble);
    mesh::Route r;
    if (route(node, r) && r.len != 0xFF) return 500 + (6 * air + 250) * ((r.len & 63) + 1);
    return 500 + 16 * air;
}

void MeshService::rememberCli(const meshcore::PublicKey& key, const std::string& text, bool fromApp) {
    cliSent_.push_back({key, text, fromApp});
    if (cliSent_.size() > 8) cliSent_.erase(cliSent_.begin());
}

// The command a reply answers: the one with its prefix, or the node's last.
const MeshService::CliSent* MeshService::cliSentFor(const mesh::DirectMessage& reply) const {
    std::string_view prefix, rest;
    bool prefixed = rpt::splitPrefix(reply.text, prefix, rest);
    const CliSent* last = nullptr;
    for (const CliSent& c : cliSent_) {
        if (c.key != reply.node) continue;
        if (prefixed && c.text.size() > 2 && std::string_view(c.text).substr(0, 3) == reply.text.substr(0, 3)) return &c;
        last = &c;
    }
    return last;
}

// The requests below: "" when it went; why not otherwise, never "" for one that didn't.
std::string MeshService::requestTelemetry(const meshcore::PublicKey& node, mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->requestTelemetry(node, out, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::binaryRequest(const meshcore::PublicKey& node, const uint8_t* data, size_t len,
                                       mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->binaryRequest(node, data, len, out, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::anonRequest(const meshcore::PublicKey& node, const uint8_t* data, size_t len,
                                     mesh::Sent& out) {
    std::string why = sendable();
    if (why.empty() && !node_->anonRequest(node, data, len, out, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::sendChannelData(size_t channel, uint8_t pathLen, const uint8_t* path, uint16_t dataType,
                                         const uint8_t* data, size_t len) {
    std::string why = sendable();
    if (why.empty() && !node_->sendChannelData(static_cast<uint8_t>(channel), pathLen, path, dataType, data, len, &why) &&
        why.empty())
        why = "not sent";
    return why;
}

std::string MeshService::sendControl(const uint8_t* payload, size_t len) {
    std::string why = sendable();
    if (why.empty() && !node_->sendControl(payload, len, &why) && why.empty()) why = "not sent";
    return why;
}

std::vector<mesh::ChannelSpec> MeshService::channels() const {
    // The list as kept, even before the next tick hands it to the node: a channel just added is in it.
    if (node_ && settings_.getString(Setting::MeshChannels) == channelText_) return node_->channels();
    std::vector<mesh::ChannelSpec> list;
    if (!mesh::parseChannelList(settings_.getString(Setting::MeshChannels), list)) list = {mesh::publicChannel()};
    return list;
}

std::vector<mesh::NodeRecord> MeshService::nodes() const {
    return node_ ? node_->nodes() : std::vector<mesh::NodeRecord>{};
}

std::string MeshService::addChannel(const std::string& name, const std::string& secretHex) {
    std::vector<mesh::ChannelSpec> list = channels();
    mesh::ChannelSpec c;
    std::string why;
    bool ok = secretHex.empty() ? mesh::hashtagChannel(name, c, &why) : mesh::privateChannel(name, secretHex, c, &why);
    if (!ok || !mesh::addChannel(list, c, &why)) return why;
    if (!settings_.setString(Setting::MeshChannels, mesh::formatChannelList(list))) return "the list is too long to keep";
    return "";
}

std::string MeshService::removeChannel(const std::string& name) {
    std::vector<mesh::ChannelSpec> list = channels();
    std::string why;
    if (!mesh::removeChannel(list, name, &why)) return why;
    settings_.setString(Setting::MeshChannels, mesh::formatChannelList(list));
    return "";
}

void MeshService::printStatus(Out& out) const {
    if (!node_) {
        if (short_) out.printf("mesh: waiting for memory: %u B free, %u B needed\n", (unsigned)sys::freeHeap(), (unsigned)kStartFloor);
        else out.printf("mesh: off%s\n", radio_.present() ? " (Settings > Mesh)" : ", no radio");
        return;
    }
    mesh::Counters c = node_->counters();
    out.printf("mesh: %s on MeshCore%s\n", sending() ? "sending and listening" : "listening, receive only",
               radio_.meshPaused() ? "; PAUSED, the Scanner has the radio" : "");
    std::string key = publicKey();
    const char* where[] = {"no position", "its exact position", "its position rounded to 0.01 degree"};
    out.printf("mesh: this device: %s, \"%s\", adverts give %s\n",
               key.empty() ? "no key yet (made when Mesh is first Sending)" : ("key " + key.substr(0, 16) + "...").c_str(),
               settings_.getString(Setting::LongName).c_str(), where[settings_.getInt(Setting::MeshPosition) % 3]);
    out.printf("mesh: %lu packets, %lu not MeshCore's settings, %lu bad CRC, %lu dropped (queue full)\n",
               (unsigned long)c.packets, (unsigned long)wrongSettings_, (unsigned long)badCrc_, (unsigned long)c.dropped);
    out.printf("mesh: adverts %lu, verified %lu, forged %lu, replays %lu\n", (unsigned long)c.adverts,
               (unsigned long)c.verified, (unsigned long)c.forged(), (unsigned long)c.replays);
    out.printf("mesh: channel messages %lu, read %lu, on channels not followed %lu\n", (unsigned long)c.channelTexts,
               (unsigned long)c.channelRead, (unsigned long)c.undecodable());
    out.printf("mesh: airtime %.1f s of %.1f s in the last hour%s\n", radio_.airtimeUsedMs() / 1000.0,
               lora::kAirtimeBudgetMs / 1000.0, sendable().rfind("the hour's", 0) == 0 ? ": spent, sending waits" : "");
    out.printf("mesh: %u nodes in RAM (at most %d); sent %lu, refused %lu (%lu for want of the time)\n",
               (unsigned)node_->nodes().size(), MAX_CONTACTS, (unsigned long)c.sent, (unsigned long)c.sendsRefused,
               (unsigned long)clockRefused_);
    StorageState card = storage_.state();
    out.printf("mesh: history %s; %lu node lines and %lu messages written this session; %u B of messages in RAM\n",
               card.present ? (card.logsAllowed ? "on the card, /mesh/" : "NOT SAVED: the card is over 90 % full")
                            : "NOT SAVED: no card",
               (unsigned long)nodesSaved_, (unsigned long)conversations_.heardOnChannels(), (unsigned)history().bytes());
    if (!channelError_.empty()) out.printf("mesh: the channel list can't be used: %s\n", channelError_.c_str());
}

void MeshService::printNodes(Out& out) const {
    std::vector<mesh::NodeRecord> all = nodes();
    if (all.empty()) return (void)out.println("mesh: no nodes heard yet");
    int64_t now = clock_.utcNow();
    for (const mesh::NodeRecord& n : all) {
        out.printf("%s %-9s %5s ago %4d dBm %5.1f dB %2u hops", n.shortKey().c_str(), mesh::nodeTypeName(n.type),
                   mesh::ago(n.heardUtc, now).c_str(), n.rssi, n.snr, n.hops);
        if (n.hasLocation) out.printf(" %.4f,%.4f", n.lat / 1e6, n.lon / 1e6);
        out.printf("  %s", n.name.c_str());
        if (n.permissions)  // what it may ask of this device (Q422)
            out.printf("  [may ask:%s%s%s]", n.permissions & mesh::kPermTelemetry ? " telemetry" : "",
                       n.permissions & mesh::kPermLocation ? " location" : "", n.permissions & mesh::kPermCli ? " commands" : "");
        out.printf("\n");
    }
}

void MeshService::printChannels(Out& out) const {
    std::vector<mesh::ChannelSpec> list = channels();
    for (size_t i = 0; i < list.size(); ++i) {
        const mesh::ChannelSpec& c = list[i];
        size_t kept = i < history().channels() ? history().of(i).size() : 0;
        out.printf("%u %-20s hash %02x, %s, %u messages in RAM, /mesh/%s\n", (unsigned)i, c.name.c_str(),
                   mesh::channelHash(c.secret), c.isPublic() ? "public" : c.isHashtag() ? "hashtag" : "private",
                   (unsigned)kept, mesh::channelFileName(c).c_str());
    }
}

// Q481: read on the storage task, a line at a time (LastAdvert), never in the caller's pass. `done` is called
// from a later tick, never from here, with or without a card, the mesh on or off.
void MeshService::lastAdvert(const meshcore::PublicKey& node, std::function<void(std::vector<uint8_t>)> done) {
    auto read = std::make_shared<AdvertRead>();
    adverts_.push_back({read, std::move(done)});
    if (!storage_.state().present) {  // nothing to read: answered empty
        read->ended.store(true, std::memory_order_release);
        return;
    }
    // Held by the job alone: it ends the read when the job is gone, run or dropped (the card taken out since).
    struct End {
        explicit End(std::shared_ptr<AdvertRead> r) : read(std::move(r)) {}
        ~End() { read->ended.store(true, std::memory_order_release); }
        std::shared_ptr<AdvertRead> read;
    };
    auto end = std::make_shared<End>(read);
    storage_.runJob([end, node]() {
        mesh::LastAdvert last(node);
        forEachNodeLine([&](const std::string& line) { last.line(line); });
        end->read->advert = std::move(last.advert());
        end->read->ended.store(true, std::memory_order_release);  // now, not when the job is freed after a wait
    });
}

void MeshService::answerAdverts() {
    if (adverts_.empty()) return;
    // Taken out first: a `done` may ask again.
    std::vector<AdvertAsk> ready;
    for (auto it = adverts_.begin(); it != adverts_.end();) {
        if (it->read->ended.load(std::memory_order_acquire)) {
            ready.push_back(std::move(*it));
            it = adverts_.erase(it);
        } else {
            ++it;
        }
    }
    for (AdvertAsk& a : ready) a.done(std::move(a.read->advert));
}

// As upstream's companion exports itself (Q481), with what this device's adverts carry: its name, and the
// position exactly when they do, as Settings rounds it. Not sent, so not under sendable(); but only with the
// device's own key and the time known, as each of its adverts is: one stamped seconds since start would be
// taken as the oldest of all.
std::string MeshService::selfAdvert(std::vector<uint8_t>& raw) {
    if (!node_) return "the mesh is off";
    if (!keyed_) return "no key yet";
    if (utc() == 0) return "waiting for the time (Wi-Fi or a GNSS fix)";
    double lat = 0, lon = 0;
    bool hasPosition = advertPosition(lat, lon);
    std::string why;
    if (!node_->exportSelf(settings_.getString(Setting::LongName), hasPosition, lat, lon, raw, &why))
        return why.empty() ? "not made" : why;
    return "";
}

// A transmission, zero hop: as every send, only while sendable() (Mesh Sending, the time, the airtime cap).
std::string MeshService::shareAdvert(const std::vector<uint8_t>& raw) {
    std::string why = sendable();
    if (why.empty() && !node_->shareAdvert(raw.data(), raw.size(), &why) && why.empty()) why = "not sent";
    return why;
}

// Nothing on air: only the mesh running is needed. Its line goes to the card as any advert's (onAdvert).
std::string MeshService::importAdvert(const uint8_t* raw, size_t len) {
    if (!node_) return "the mesh is off";
    std::string why;
    if (!node_->importAdvert(raw, len, &why)) return why.empty() ? "not taken" : why;
    return "";
}

// Q488: the device's own key, the node's while it runs with it, otherwise Settings'.
bool MeshService::sign(const uint8_t* data, size_t len, uint8_t signature[64]) {
    ::mesh::LocalIdentity own;
    const ::mesh::LocalIdentity* id = nullptr;
    if (node_ && keyed_) id = &node_->identity();
    else if (storedIdentity(own)) id = &own;
    if (!id) return false;
    // The port's ed25519_sign hashes a copy of the data, and on no room for it leaves the signature unwritten
    // without saying so (port/ed_25519.h).
    if (sys::largestBlock() < len + 64 + 1024) return false;
    id->sign(signature, data, static_cast<int>(len));
    return true;
}

// Q490: arbitrary bytes on air, so each under sendable() as every send, the hour's airtime cap included.
std::string MeshService::sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len) {
    std::string why = sendable();
    if (why.empty() && !node_->sendRawData(pathLen, path, payload, len, &why) && why.empty()) why = "not sent";
    return why;
}

std::string MeshService::sendRawPacket(const uint8_t* raw, size_t len) {
    std::string why = sendable();
    if (why.empty() && !node_->sendRawPacket(raw, len, &why) && why.empty()) why = "not sent";
    return why;
}

// Kept in Settings, so it holds after a restart, and given to the node now and at each start (tick, enable).
std::string MeshService::setPathHashMode(uint8_t mode) {
    if (mode > 2) return "the path hash mode is 0, 1 or 2";
    if (!settings_.setInt(Setting::MeshPathHash, mode)) return "it couldn't be kept";
    if (node_) node_->setPathHashMode(mode);
    return "";
}

uint8_t MeshService::pathHashMode() const { return static_cast<uint8_t>(settings_.getInt(Setting::MeshPathHash)); }

}  // namespace roro
