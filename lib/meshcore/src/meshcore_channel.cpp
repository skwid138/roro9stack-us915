#include "meshcore_channel.h"

#include <cstring>

#include "aes128.h"
#include "roro_sha256.h"

namespace roro::meshcore {

namespace {
// izOH6cXN6mrJ5e26oRXNcg== in base64, as the apps show it.
const Channel kChannels[] = {
    {"Public", {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72}},
};

void hmacSha256(const uint8_t key[16], const uint8_t* data, size_t len, uint8_t out[32]) {
    uint8_t pad[64], inner[32];
    std::memset(pad, 0x36, sizeof pad);
    for (int i = 0; i < 16; ++i) pad[i] ^= key[i];
    Sha256 in;
    in.update(pad, sizeof pad);
    in.update(data, len);
    in.finish(inner);
    std::memset(pad, 0x5C, sizeof pad);
    for (int i = 0; i < 16; ++i) pad[i] ^= key[i];
    Sha256 o;
    o.update(pad, sizeof pad);
    o.update(inner, sizeof inner);
    o.finish(out);
}

// Bytes that aren't printable ASCII become '?': one for a whole UTF-8 character.
std::string printable(const uint8_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] >= 0x20 && p[i] < 0x7F) out += static_cast<char>(p[i]);
        else if ((p[i] & 0xC0) != 0x80) out += '?';
    }
    return out;
}
}  // namespace

size_t channelCount() { return sizeof kChannels / sizeof kChannels[0]; }
const Channel& channel(size_t i) { return kChannels[i]; }

uint8_t channelHash(const Channel& c) {
    uint8_t h[32];
    Sha256::hash(c.key, sizeof c.key, h);
    return h[0];
}

bool readChannelText(const Packet& p, ChannelText& out) {
    // The channel's hash, 2 bytes of check, then whole AES blocks.
    if (p.type != Payload::GroupText || p.payloadLen < 3 + 16 || (p.payloadLen - 3) % 16) return false;
    const uint8_t* cipher = p.payload + 3;
    size_t len = p.payloadLen - 3;
    for (size_t i = 0; i < channelCount(); ++i) {
        const Channel& c = channel(i);
        if (channelHash(c) != p.payload[0]) continue;
        uint8_t mac[32];
        hmacSha256(c.key, cipher, len, mac);
        if (mac[0] != p.payload[1] || mac[1] != p.payload[2]) continue;
        uint8_t plain[192];
        Aes128 aes(c.key);
        for (size_t at = 0; at < len; at += 16) aes.decryptBlock(cipher + at, plain + at);
        // Timestamp, then a byte whose top 6 bits say what follows: 0 is plain text, "name: words".
        if (plain[4] >> 2) return false;
        ChannelText t;
        t.channel = c.name;
        t.timestamp = static_cast<uint32_t>(plain[0] | plain[1] << 8 | plain[2] << 16 | static_cast<uint32_t>(plain[3]) << 24);
        size_t end = 5;
        while (end < len && plain[end]) ++end;  // padded with zeros
        std::string all = printable(plain + 5, end - 5);
        size_t colon = all.find(": ");
        if (colon == std::string::npos) {
            t.text = all;
        } else {
            t.sender = all.substr(0, colon);
            t.text = all.substr(colon + 2);
        }
        out = t;
        return true;
    }
    return false;
}

}  // namespace roro::meshcore
