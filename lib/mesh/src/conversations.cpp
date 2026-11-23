#include "conversations.h"

#include <cstring>

namespace roro::mesh {

std::string channelPath(const ChannelSpec& channel) { return std::string(kFolder) + "/" + channelFileName(channel); }

std::string directPath(const uint8_t peer[32]) { return std::string(kFolder) + "/" + directFileName(peer); }

std::string directFilePrefix(const std::string& name) {
    if (name.size() != 15 || name.compare(0, 3, "dm-") != 0 || name.compare(11, 4, ".log") != 0) return "";
    for (size_t i = 3; i < 11; ++i)
        if (!std::strchr("0123456789abcdef", name[i]) || !name[i]) return "";
    return name.substr(3, 8);
}

void Conversations::setChannels(const std::vector<ChannelSpec>& list) {
    std::vector<int> from(list.size(), -1);
    std::vector<int> unread(list.size(), 0);
    for (size_t i = 0; i < list.size(); ++i)
        for (size_t j = 0; j < channels_.size(); ++j)
            if (channels_[j].name == list[i].name) {
                from[i] = static_cast<int>(j);
                if (j < unread_.size()) unread[i] = unread_[j];
            }
    history_.remap(from);
    unread_ = std::move(unread);
    channels_ = list;
}

std::string Conversations::heard(const ChannelMessage& message) {
    if (message.channel >= channels_.size()) return "";
    const ChannelSpec& channel = channels_[message.channel];
    history_.add(message);
    write(channelPath(channel), formatMessageLine(message));
    ++heardOnChannels_;
    if (channel.name == viewing_) return "";
    ++unread_[message.channel];
    return channel.name + ": " + message.text;
}

std::string Conversations::heard(const DirectMessage& message, const std::string& author) {
    ChannelMessage m;
    m.senderTimestamp = message.senderTimestamp;
    m.heardUtc = message.heardUtc;
    m.rssi = message.rssi;
    m.snr = message.snr;
    m.hops = message.hops;
    m.text = message.roomPost ? author + ": " + message.text : message.text;  // Q340
    bool open = viewingDirect_ && std::memcmp(viewingPeer_, message.peer, 32) == 0;
    direct_.add(message.peer, message.peerName, m, !open);
    write(directPath(message.peer), formatMessageLine(m));
    return open ? "" : message.peerName + " (private): " + message.text;
}

void Conversations::sentChannel(size_t channel, uint32_t id, const std::string& text, uint32_t utc) {
    ChannelMessage m;
    m.channel = static_cast<uint8_t>(channel);
    m.own = true;
    m.id = id;
    m.state = MessageState::Sent;
    m.senderTimestamp = m.heardUtc = utc;
    m.text = text;
    history_.add(m);
    if (channel < channels_.size()) write(channelPath(channels_[channel]), formatMessageLine(m));
}

void Conversations::sentDirect(const uint8_t peer[32], const std::string& name, uint32_t id, const std::string& text,
                               uint32_t utc) {
    ChannelMessage m;
    m.own = true;
    m.id = id;
    m.state = MessageState::Sending;  // queued: it goes at the node's next loop()
    m.senderTimestamp = m.heardUtc = utc;
    m.text = text;
    direct_.add(peer, name, m, false);
    write(directPath(peer), formatMessageLine(m));
}

bool Conversations::update(const SendUpdate& update, uint32_t utc) {
    MessageState s = update.state == SendState::Sent        ? MessageState::Sent
                     : update.state == SendState::Delivered ? MessageState::Delivered
                     : update.state == SendState::Failed    ? MessageState::Failed
                                                            : MessageState::Repeated;
    const ChannelMessage* m = nullptr;
    size_t channel = 0;
    const DirectHistory::Thread* thread = nullptr;
    if (history_.update(update.id, s, &m, &channel)) {
        if (channel < channels_.size()) write(channelPath(channels_[channel]), formatStatusLine(*m, utc));
        return true;
    }
    if (direct_.update(update.id, s, &m, &thread)) {
        write(directPath(thread->peer), formatStatusLine(*m, utc));
        return true;
    }
    return false;
}

size_t Conversations::restore(std::vector<Restored>& messages) {
    size_t n = history_.restore([&](auto put) {
        for (Restored& r : messages) {
            if (r.channel.empty()) continue;
            for (size_t i = 0; i < channels_.size() && i < history_.channels(); ++i)
                if (channels_[i].name == r.channel) {
                    r.message.channel = static_cast<uint8_t>(i);
                    put(r.message);
                    break;
                }
        }
    });
    n += direct_.restore([&](auto put) {
        for (Restored& r : messages)
            if (r.channel.empty()) put(r.peer, r.peerName, r.message);
    });
    return n;
}

bool Conversations::viewing(int channel) {
    viewing_ = channel >= 0 && static_cast<size_t>(channel) < channels_.size() ? channels_[channel].name : "";
    if (viewing_.empty() || !unread_[channel]) return false;
    unread_[channel] = 0;
    return true;
}

bool Conversations::viewingDirect(const uint8_t* peer) {
    viewingDirect_ = peer != nullptr;
    if (!peer) return false;
    std::memcpy(viewingPeer_, peer, 32);
    const DirectHistory::Thread* t = direct_.find(peer);
    if (!t || !t->unread) return false;
    direct_.markRead(peer);
    return true;
}

void Conversations::stop() {
    channels_.clear();
    history_.reset(0);
    unread_.clear();
}

int Conversations::totalUnread() const {
    int n = direct_.totalUnread();
    for (int u : unread_) n += u;
    return n;
}

}  // namespace roro::mesh
