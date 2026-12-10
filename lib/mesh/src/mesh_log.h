#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "meshcore_key.h"

namespace roro::mesh {

using meshcore::PublicKey;

// What a node may ask of this device (M7, Q422): upstream's contact flags beside the favourite (0x01),
// set from the owner's phone and never sent on air.
constexpr uint8_t kPermTelemetry = 0x02;  // the battery and the chip's temperature
constexpr uint8_t kPermLocation = 0x04;  // the position too, with kPermTelemetry
constexpr uint8_t kPermEnvironment = 0x08;  // kept as given: the device has no environment sensor (Q423)
constexpr uint8_t kPermCli = 0x10;  // remote commands
constexpr uint8_t kPermissions = kPermTelemetry | kPermLocation | kPermEnvironment | kPermCli;

// A node, as the device knows it from its last verified advert (M4, Q296).
struct NodeRecord {
    PublicKey key;
    std::string name;
    uint8_t type = 0;  // ADV_TYPE_*: 1 chat, 2 repeater, 3 room server, 4 sensor
    bool hasLocation = false;
    int32_t lat = 0, lon = 0;  // degrees x 1e6, as adverts carry them
    uint32_t advertTimestamp = 0;  // by the node's clock: newer ones only (replays dropped)
    uint32_t heardUtc = 0;  // by ours, 0 when the time wasn't known
    int16_t rssi = 0;  // dBm
    float snr = 0;  // dB
    uint8_t hops = 0;  // repeaters it came through
    bool favourite = false;  // kept on the list when it's full (upstream's contact flag; the app sets it, Q336)
    uint32_t syncSince = 0;  // a room's: the time of its last post received, given at login (M6, Q342)
    uint8_t permissions = 0;  // kPerm* bits: what it may ask of this device (M7, Q422)

    std::string keyHex() const;
    std::string shortKey() const;  // the first 4 bytes, as hex: what the console shows
};

const char* nodeTypeName(uint8_t type);  // "chat", "repeater", "room", "sensor", "?"

// Where a message is (M5, Q311): heard from someone, or this device's own on its way.
enum class MessageState : uint8_t { Received, Sending, Sent, Delivered, Failed, Repeated };
const char* messageStateText(MessageState s);  // "", "sending", "sent", "delivered", "failed", "heard repeated"

// A message on a channel the device follows, or in a private conversation.
struct ChannelMessage {
    uint8_t channel = 0;  // its place in the channel list, Public first (unused in a conversation)
    bool own = false;  // sent by this device
    uint32_t id = 0;  // its id while it is on its way (MeshNode's)
    MessageState state = MessageState::Received;
    uint32_t senderTimestamp = 0;  // by the sender's clock
    uint32_t heardUtc = 0;  // by ours, 0 when the time wasn't known
    int16_t rssi = 0;
    float snr = 0;
    uint8_t hops = 0;
    std::string text;  // as sent: "Name: what they wrote", unverified (anyone can claim a name)
};

// The card's files, under /mesh/ (M4, Q299, Q300): plain text, one record a line, tab-separated,
// appended to and never rewritten. nodes.log has a line per verified advert, a key's lines brought
// together by mergeNodeLines; <channel>.log (mesh_channels.h) a line per message, and dm-<key's first 8 hex>.log a
// line per private message (M5). This device's own have "me" where the hops go; their state isn't
// written. Tabs and line breaks in names and messages become spaces.
// A node's line written for its advert carries the advert as received (M7 step 3, Q481), `advertLen` bytes
// of it in hex, before the name: what sharing and exporting it send again. Kept on the card only, never in
// RAM (NodeRecord doesn't hold it). A line written for anything else (a favourite, a room's "since") has none.
constexpr size_t kMaxAdvertBytes = 255;  // a LoRa packet's most: a longer advert field is refused
std::string formatNodeLine(const NodeRecord& n, const uint8_t* advert = nullptr, size_t advertLen = 0);
// A name or a message's text as the files keep it: tabs and line breaks as spaces.
std::string tidyText(const std::string& text);
// `card`, read back, is the card's line of `kept`, a message in RAM: the same own flag and timestamps,
// and kept's text as written (tidyText). Its state may differ: the card's is the last one written.
bool sameAsCard(const ChannelMessage& kept, const ChannelMessage& card);
// `advert`, when given, is set to the line's advert, or emptied when it has none (Q481).
bool parseNodeLine(const std::string& line, NodeRecord& out, std::vector<uint8_t>* advert = nullptr);
// A node's last advert kept on the card (Q481): feed it nodes.log's lines in order. Of that node's lines with
// an advert, the newest advert's wins, on a tie the later line, as mergeNodeLines takes a line: a line
// without one (a favourite marked since) leaves the advert found before it, and an older advert written later
// (a clock that was ahead) doesn't replace a newer one. Other nodes' lines aren't parsed.
class LastAdvert {
   public:
    explicit LastAdvert(const PublicKey& key) : keyHex_(key.hex()) {}
    void line(const std::string& line);
    std::vector<uint8_t>& advert() { return advert_; }  // empty: none found

   private:
    std::string keyHex_;
    uint32_t timestamp_ = 0;
    std::vector<uint8_t> advert_;
};
// Two lines of one node in nodes.log, `later` read after `kept`: the line of the newer advert wins (on a
// tie the later line), with its favourite and permissions, as one cleared on purpose stays cleared; a room's "since" is
// the larger of the two, as a line written from an advert alone (the room overwritten, or not given to
// the table at start) says 0 and must not carry it away (Q342).
NodeRecord mergeNodeLines(const NodeRecord& kept, const NodeRecord& later);
// The same, as the card is read back after a start that began at `startUtc` (0: not known). A line heard
// since then was written by this start's node before the card was read: it can't know the node's own marks,
// so it doesn't clear a favourite or permissions the card holds (the node gets them back by restore()). Read
// all the same, not skipped: a clock that was ahead would otherwise hide a node, and its conversation, for good.
NodeRecord mergeCardNodeLines(const NodeRecord& kept, const NodeRecord& later, uint32_t startUtc);
// A message: own ones carry their state as written ("me:sending", "me:sent"; a bare "me" from before
// Q338 reads as sent). A later state of an own message is a status line: "=delivered" in that field,
// the message's own timestamp, no text (Q338).
std::string formatMessageLine(const ChannelMessage& m);
bool parseMessageLine(const std::string& line, uint8_t channel, ChannelMessage& out);
std::string formatStatusLine(const ChannelMessage& m, uint32_t nowUtc);
bool parseStatusLine(const std::string& line, uint32_t& senderTimestamp, MessageState& state);

// A conversation's file read back in order (Q337): the newest `keep` messages, own ones in their last
// state. Feed it every line; a status line goes to the newest own message with its timestamp. An own
// message last written "sending" comes back failed: the device stopped before it went, and it can't be
// on its way any more.
class HistoryReader {
   public:
    HistoryReader(uint8_t channel, size_t keep) : channel_(channel), keep_(keep) {}
    void line(const std::string& line);
    std::deque<ChannelMessage>& messages();  // once every line is in

   private:
    uint8_t channel_;
    size_t keep_;
    std::deque<ChannelMessage> messages_;
};
std::string directFileName(const PublicKey& node);  // "dm-43b6ef3e.log"

// Messages kept in RAM, per channel (Q299): the newest `perChannel` of each, and no more than
// `maxBytes` of text across all of them, the oldest anywhere going first. With a card they are what
// the Mesh App shows first; without one, all there is.
class MessageHistory {
   public:
    MessageHistory(size_t channels, size_t perChannel, size_t maxBytes);
    void add(ChannelMessage m);
    // The card's messages read back (Q337), "restored, then live": the messages kept are taken out, the
    // card's added by add() as at a cold boot (`card(put)` calls put(ChannelMessage&) with each, oldest
    // first, and may be moved from), leaving out each that is the card's line of one kept (sameAsCard),
    // then those kept added back after them, in their order, with their ids and states. So the caps
    // take the card's first, and a message shows once. The number taken from the card.
    template <class Card>
    size_t restore(Card&& card) {
        Kept kept = takeKept();
        size_t n = 0;
        card([&](ChannelMessage& m) { n += putRestored(kept, m); });
        putKept(kept);
        return n;
    }
    const std::deque<ChannelMessage>& of(size_t channel) const { return lists_[channel]; }
    size_t channels() const { return lists_.size(); }
    size_t bytes() const { return bytes_; }
    void reset(size_t channels);  // forget everything
    // The channel list changed: channel i of the new list keeps what channel from[i] of the old one
    // had (-1: a channel new to the list, empty). A channel no longer listed loses its messages here;
    // they stay on the card.
    void remap(const std::vector<int>& from);

    // This device's message `id`, now `state`; false if it isn't kept any more. `found`: the message,
    // `channel`: its channel, for its file.
    bool update(uint32_t id, MessageState state, const ChannelMessage** found = nullptr, size_t* channel = nullptr);

   private:
    struct Kept {
        std::vector<std::deque<ChannelMessage>> lists;
        std::vector<std::deque<uint32_t>> serials;
    };
    Kept takeKept();
    bool putRestored(const Kept& kept, ChannelMessage& m);
    void putKept(Kept& kept);
    void dropOldest();
    std::vector<std::deque<ChannelMessage>> lists_;
    std::vector<std::deque<uint32_t>> serials_;  // when each was added: the oldest anywhere is the smallest front
    size_t perChannel_, maxBytes_, bytes_ = 0;
    uint32_t next_ = 0;
};

// Private conversations kept in RAM (M5): the 8 most recent, each its newest `perThread` messages,
// and `maxBytes` of text in all, as MessageHistory does for channels.
class DirectHistory {
   public:
    struct Thread {
        PublicKey node;
        std::string name;
        std::deque<ChannelMessage> messages;
        int unread = 0;
    };
    static constexpr size_t kThreads = 8;
    DirectHistory(size_t perThread, size_t maxBytes) : perThread_(perThread), maxBytes_(maxBytes) {}
    // Adds to the Node's thread, which becomes the most recent; a new one may push out the oldest.
    void add(const PublicKey& node, const std::string& name, ChannelMessage m, bool unread);
    // The private conversations read back from the card (Q337), "restored, then live", as
    // MessageHistory::restore: `card(put)` calls put(node, name, ChannelMessage&) with each message,
    // oldest first across them all. The card's are added by add(), not unread, in the room the
    // conversations kept leave (maxBytes less their text), so the caps take from the card's alone: the
    // least recent cut first, each keeping its newest. Those kept then come back after them as they were
    // (most recent first again, ids, states, unread counts): none is lost for a message from the card,
    // and one there is the card's line of (sameAsCard) shows once. The number taken from the card.
    template <class Card>
    size_t restore(Card&& card) {
        Kept kept = takeKept();
        size_t n = 0;
        card([&](const PublicKey& node, const std::string& name, ChannelMessage& m) {
            n += putRestored(kept, node, name, m);
        });
        putKept(kept);
        return n;
    }
    // This device's message `id`, still on its way (sending or sent), now `state`: the newest with that
    // id, never one already delivered or failed (the node's ids start at 1 again with each start).
    bool update(uint32_t id, MessageState state, const ChannelMessage** found = nullptr, const Thread** thread = nullptr);
    const std::deque<Thread>& threads() const { return threads_; }  // most recent first
    const Thread* find(const PublicKey& node) const;
    void markRead(const PublicKey& node);
    int totalUnread() const;
    size_t bytes() const { return bytes_; }

   private:
    struct Kept {
        std::deque<Thread> threads;
        size_t maxBytes;
    };
    Kept takeKept();
    bool putRestored(const Kept& kept, const PublicKey& node, const std::string& name, ChannelMessage& m);
    void putKept(Kept& kept);
    std::deque<Thread> threads_;
    size_t perThread_, maxBytes_, bytes_ = 0;
};

}  // namespace roro::mesh
