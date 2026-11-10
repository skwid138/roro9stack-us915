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

    std::string keyHex() const;
    std::string shortKey() const;  // the first 4 bytes, as hex: what the console shows
};

const char* nodeTypeName(uint8_t type);  // "chat", "repeater", "room", "sensor", "?"

// A message read on a channel the device follows.
struct ChannelMessage {
    uint8_t channel = 0;  // its place in the channel list, Public first
    uint32_t senderTimestamp = 0;  // by the sender's clock
    uint32_t heardUtc = 0;  // by ours, 0 when the time wasn't known
    int16_t rssi = 0;
    float snr = 0;
    uint8_t hops = 0;
    std::string text;  // as sent: "Name: what they wrote", unverified (anyone can claim a name)
};

// The card's files, under /mesh/ (M4, Q299, Q300): plain text, one record a line, tab-separated,
// appended to and never rewritten. nodes.log has a line per verified advert, the newest for a key
// winning; <channel>.log (mesh_channels.h) a line per message. Tabs and line breaks in names and
// messages become spaces.
std::string formatNodeLine(const NodeRecord& n);
bool parseNodeLine(const std::string& line, NodeRecord& out);
std::string formatMessageLine(const ChannelMessage& m);
bool parseMessageLine(const std::string& line, uint8_t channel, ChannelMessage& out);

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

   private:
    void dropOldest();
    std::vector<std::deque<ChannelMessage>> lists_;
    std::vector<std::deque<uint32_t>> serials_;  // when each was added: the oldest anywhere is the smallest front
    size_t perChannel_, maxBytes_, bytes_ = 0;
    uint32_t next_ = 0;
};

}  // namespace roro::mesh
