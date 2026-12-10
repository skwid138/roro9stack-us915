#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "mesh_channels.h"
#include "mesh_log.h"
#include "mesh_node.h"

namespace roro::mesh {

// Where the card's files are (M4, Q299, Q300).
constexpr const char* kFolder = "/mesh";
constexpr const char* kNodesFile = "/mesh/nodes.log";
std::string channelPath(const ChannelSpec& channel);  // "/mesh/public-11.log"
std::string directPath(const PublicKey& node);  // "/mesh/dm-43b6ef3e.log"
// A file's name (no folder) as directFileName() makes it: the Node's first 8 hex digits, or "" for any other.
std::string directFilePrefix(const std::string& name);

// Where a conversation's lines go: StorageService::appendLine on the device, a list in the tests.
class CardSink {
   public:
    virtual ~CardSink() = default;
    virtual void append(const std::string& path, const std::string& line) = 0;
};

// A message read back from the card (Q337): a channel's, by the channel's name, or a private one's.
struct Restored {
    std::string channel;  // "" for a private conversation
    PublicKey node;
    std::string nodeName;
    ChannelMessage message;
};
// In pieces, not one block: a vector of them, doubling as the card was read, wanted a block of tens of KB.
using RestoredList = std::deque<Restored>;

// The card's messages, oldest first, cut to what restore() can keep: the newest whose text fits in
// `channelBytes` for the channels and `directBytes` for the private conversations (MessageHistory's and
// DirectHistory's caps), the rest dropped. Called as each file is read, so what is read back never holds more
// than the caps and one file: read whole, a conversation full of a repeater's CLI exchanges took the list past
// the largest free block with Bluetooth on, and the mesh's start aborted (2026-12-10).
void keepNewest(RestoredList& messages, size_t channelBytes, size_t directBytes);

// The mesh's conversations (re-check of 2026-11-19, item 9): the channels' messages and the private ones, their
// unread counts (Q301), and their lines on the card, which file each goes to. The Mesh Service gives it what the
// node hears and sends; the Mesh App, the Companion Service and the console read it. The main loop's alone.
class Conversations {
   public:
    static constexpr size_t kPerChannel = 50;          // Q299
    static constexpr size_t kHistoryBytes = 4 * 1024;  // all channels together, the oldest anywhere going first (Q313)
    static constexpr size_t kDirectBytes = 3 * 1024;   // private conversations together (M5)

    explicit Conversations(CardSink& card) : card_(card) {}

    // The channel list, as the node has it now: each channel keeps its messages and unread count by name, so
    // adding or removing one keeps the others'. One no longer listed loses them here; they stay on the card.
    void setChannels(const std::vector<ChannelSpec>& list);
    const std::vector<ChannelSpec>& channels() const { return channels_; }

    // A message heard: kept, and written to its file. The Notification's text, or "" when there is none:
    // the conversation is open in the App.
    std::string heard(const ChannelMessage& message);
    // A room's post reads "author: text" (Q340); `author` is the name the node list gives its writer.
    std::string heard(const DirectMessage& message, const std::string& author);

    // This device's own, on its way as `id` (MeshNode's): `text` as sent, the name before it on a channel.
    // The channel's: the message as kept, for whoever else is told of it (the phone's app).
    ChannelMessage sentChannel(size_t channel, uint32_t id, const std::string& text, uint32_t utc);
    void sentDirect(const PublicKey& node, const std::string& name, uint32_t id, const std::string& text, uint32_t utc);
    // Remote commands (M7, Q427): one sent to a node shows in its conversation as this device's own message,
    // "$ command", sent (nothing acknowledges a command); the node's reply as its message. Both are written to
    // its file. A reply is never unread and makes no Notification: it was asked for, from the phone.
    void commandSent(const PublicKey& node, const std::string& name, const std::string& command, uint32_t utc);
    void commandReply(const DirectMessage& reply);
    // What became of one (Q311, Q338): its new state, and a status line after its own on the card. False if
    // it isn't kept any more.
    bool update(const SendUpdate& update, uint32_t utc);

    // The read-back, "restored, then live" (MessageHistory::restore, DirectHistory::restore): each channel's by
    // its name. The number taken from the card.
    size_t restore(RestoredList& messages);

    // What the App has open: a channel (-1: none), or a private conversation (nullptr: none). Its messages
    // aren't unread and raise no Notification. True when an unread count went to 0.
    bool viewing(int channel);
    bool viewingDirect(const PublicKey* node);

    // The mesh stopped: the channels' messages go (the card's come back at the next start). The private
    // conversations stay: they're read back once a boot (MeshService::enable).
    void stop();

    const MessageHistory& history() const { return history_; }
    const DirectHistory& direct() const { return direct_; }
    int unread(size_t channel) const { return channel < unread_.size() ? unread_[channel] : 0; }
    int totalUnread() const;
    uint32_t heardOnChannels() const { return heardOnChannels_; }  // written to the card since the boot

   private:
    void write(const std::string& path, const std::string& line) { card_.append(path, line); }

    CardSink& card_;
    std::vector<ChannelSpec> channels_;
    MessageHistory history_{0, kPerChannel, kHistoryBytes};
    DirectHistory direct_{kPerChannel, kDirectBytes};
    std::vector<int> unread_;
    std::string viewing_;  // the open channel's name: kept by name, as the list may change under it
    bool viewingDirect_ = false;
    PublicKey viewingNode_;
    uint32_t heardOnChannels_ = 0;
};

}  // namespace roro::mesh
