#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace roro::mesh {

// A node, as the device knows it from its last verified advert (M4, Q296).
struct NodeRecord {
    uint8_t key[32] = {};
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
std::string formatNodeLine(const NodeRecord& n);
bool parseNodeLine(const std::string& line, NodeRecord& out);
// Two lines of one node in nodes.log, `later` read after `kept`: the line of the newer advert wins (on a
// tie the later line), with its favourite, as one cleared on purpose stays cleared; a room's "since" is
// the larger of the two, as a line written from an advert alone (the room overwritten, or not given to
// the table at start) says 0 and must not carry it away (Q342).
NodeRecord mergeNodeLines(const NodeRecord& kept, const NodeRecord& later);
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
std::string directFileName(const uint8_t peer[32]);  // "dm-43b6ef3e.log"

// Messages kept in RAM, per channel (Q299): the newest `perChannel` of each, and no more than
// `maxBytes` of text across all of them, the oldest anywhere going first. With a card they are what
// the Mesh App shows first; without one, all there is.
class MessageHistory {
   public:
    MessageHistory(size_t channels, size_t perChannel, size_t maxBytes);
    void add(const ChannelMessage& m);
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
        uint8_t peer[32];
        std::string name;
        std::deque<ChannelMessage> messages;
        int unread = 0;
    };
    static constexpr size_t kThreads = 8;
    DirectHistory(size_t perThread, size_t maxBytes) : perThread_(perThread), maxBytes_(maxBytes) {}
    // Adds to the peer's thread, which becomes the most recent; a new one may push out the oldest.
    void add(const uint8_t peer[32], const std::string& name, const ChannelMessage& m, bool unread);
    // The peer's conversation as read back from the card (Q337), `older` oldest first: it goes before the
    // messages kept already (those heard live, newer), and only as many of its newest as there is room
    // for, so that no live message goes for one of them. One kept already (same own, timestamps and
    // text) isn't added twice. A conversation not kept yet comes after the others (the least recent),
    // and none when 8 are kept: give them most recent first. Not unread. The number added.
    size_t restore(const uint8_t peer[32], const std::string& name, const std::vector<ChannelMessage>& older);
    // This device's message `id`, still on its way (sending or sent), now `state`: the newest with that
    // id, never one already delivered or failed (the node's ids start at 1 again with each start).
    bool update(uint32_t id, MessageState state, const ChannelMessage** found = nullptr, const Thread** thread = nullptr);
    const std::deque<Thread>& threads() const { return threads_; }  // most recent first
    const Thread* find(const uint8_t peer[32]) const;
    void markRead(const uint8_t peer[32]);
    int totalUnread() const;
    size_t bytes() const { return bytes_; }

   private:
    std::deque<Thread> threads_;
    size_t perThread_, maxBytes_, bytes_ = 0;
};

}  // namespace roro::mesh
