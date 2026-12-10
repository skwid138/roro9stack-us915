#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// MeshCore's packets as they are on air (its docs/packet_format.md and docs/payloads.md): what is
// sent in clear, which is the header, the path, and a node's advertisement. meshcore_channel.h
// reads the public channel's messages.
namespace roro::meshcore {

// Radio settings: RadioLib's "private" sync word, and the preset its EU/UK networks use.
constexpr uint8_t kSyncWord = 0x12;
constexpr uint16_t kPreambleLength = 16;
constexpr const char* kPresetName = "MeshCore";  // "EU/UK (Narrow)" in its apps
constexpr uint32_t kEuNarrowHz = 869618000;
constexpr float kEuNarrowBwKHz = 62.5f;
constexpr uint8_t kEuNarrowSf = 8, kEuNarrowCr = 8;
// The preset its apps call "USA" (upstream's docs/faq.md 2.3, "USA/Canada (Recommended)"): narrow like EU/UK's,
// one spreading factor lower.
constexpr uint32_t kUsaHz = 910525000;
constexpr float kUsaBwKHz = 62.5f;
constexpr uint8_t kUsaSf = 7, kUsaCr = 5;

// The first byte of the SHA-256 of the public channel's key (izOH6cXN6mrJ5e26oRXNcg==): what a
// group message on the channel every node has starts with.
constexpr uint8_t kPublicChannelHash = 0x11;

enum class Route : uint8_t { TransportFlood = 0, Flood = 1, Direct = 2, TransportDirect = 3 };
enum class Payload : uint8_t {
    Request = 0x0, Response = 0x1, Text = 0x2, Ack = 0x3, Advert = 0x4, GroupText = 0x5, GroupData = 0x6,
    AnonRequest = 0x7, Path = 0x8, Trace = 0x9, Multipart = 0xA, Control = 0xB, RawCustom = 0xF,
};

struct Packet {
    Route route = Route::Flood;
    Payload type = Payload::Request;
    bool hasTransport = false;
    uint16_t transport[2] = {0, 0};  // the first is the region's; the second is reserved
    uint8_t hops = 0;       // entries in the path
    uint8_t hashSize = 1;   // bytes each
    const uint8_t* path = nullptr;  // hops * hashSize bytes
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;

    bool flood() const { return route == Route::Flood || route == Route::TransportFlood; }
    // Sent to one node from one node, each named by the first byte of its key.
    bool addressed() const { return type == Payload::Request || type == Payload::Response || type == Payload::Text || type == Payload::Path; }
    bool group() const { return type == Payload::GroupText || type == Payload::GroupData; }
};

// False when the bytes can't be a MeshCore packet: a version other than the first, a reserved
// type, or a path longer than what follows.
bool parsePacket(const uint8_t* data, size_t len, Packet& out);

// A node saying who it is, signed: never encrypted.
struct Advert {
    uint8_t key[32];
    uint32_t timestamp = 0;  // the node's clock, seconds since 1970
    uint8_t kind = 0;        // 1 chat, 2 repeater, 3 room server, 4 sensor
    bool hasLocation = false;
    int32_t latE6 = 0, lonE6 = 0;
    std::string name;  // printable ASCII kept, the rest as '?'
};
bool parseAdvert(const Packet& p, Advert& out);

// Control packets that look for nodes nearby, and the answers: sent in clear, to neighbours only.
struct Discover {
    bool response = false;
    uint8_t kinds = 0;     // a request: one bit per kind of node wanted (bit 2: repeaters)
    uint8_t kind = 0;      // a response: what answers, as in an advert
    float snr = 0;         // a response: how well it heard the request, dB
    uint32_t tag = 0;      // random in the request, repeated in its responses
    const uint8_t* id = nullptr;  // a response: the node's key, or its first 8 bytes
    size_t idLen = 0;
};
bool parseDiscover(const Packet& p, Discover& out);

const char* routeName(Route r);      // "flood", "direct", ...
const char* payloadName(Payload t);  // "advert", "text", ...
const char* payloadShort(Payload t); // for a list row: "adv", "txt", ...
const char* kindName(uint8_t kind);  // "Chat node", "Repeater", ...

}  // namespace roro::meshcore
