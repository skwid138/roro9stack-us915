#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "meshcore_packet.h"

// MeshCore's channel messages: encrypted with a key everyone on the channel has. The public
// channel's key is published, so what is said there can be read by anyone listening.
namespace roro::meshcore {

struct Channel {
    const char* name;
    uint8_t key[16];
};

// The channels whose key is known here: the public one, for now.
size_t channelCount();
const Channel& channel(size_t i);
// What a message on the channel starts with: the first byte of the SHA-256 of its key.
uint8_t channelHash(const Channel& c);

struct ChannelText {
    const char* channel = "";
    uint32_t timestamp = 0;  // the sender's clock, seconds since 1970
    std::string sender;      // what the sender calls itself: not signed, anyone can claim a name
    std::string text;        // printable ASCII kept, the rest as '?'
};

// True when the packet is a text on a known channel and its check (2 bytes of HMAC-SHA256) holds.
bool readChannelText(const Packet& p, ChannelText& out);

}  // namespace roro::meshcore
