#include "meshcore_packet.h"

#include <cstring>

namespace roro::meshcore {

namespace {
int32_t le32(const uint8_t* p) { return static_cast<int32_t>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24); }
constexpr size_t kMaxPath = 64, kMaxPayload = 184;
}  // namespace

bool parsePacket(const uint8_t* data, size_t len, Packet& out) {
    if (!data || len < 2) return false;
    uint8_t header = data[0];
    if (header >> 6) return false;  // versions 1 to 3 are reserved
    uint8_t type = (header >> 2) & 0x0F;
    if (type >= 0xC && type <= 0xE) return false;  // reserved
    Packet p;
    p.route = static_cast<Route>(header & 0x03);
    p.type = static_cast<Payload>(type);
    size_t at = 1;
    p.hasTransport = p.route == Route::TransportFlood || p.route == Route::TransportDirect;
    if (p.hasTransport) {
        if (len < at + 5) return false;
        p.transport[0] = static_cast<uint16_t>(data[at] | data[at + 1] << 8);
        p.transport[1] = static_cast<uint16_t>(data[at + 2] | data[at + 3] << 8);
        at += 4;
    }
    uint8_t pathLen = data[at++];
    p.hops = pathLen & 0x3F;
    p.hashSize = static_cast<uint8_t>((pathLen >> 6) + 1);
    size_t pathBytes = static_cast<size_t>(p.hops) * p.hashSize;
    if (p.hashSize > 3 || pathBytes > kMaxPath || at + pathBytes > len) return false;
    p.path = data + at;
    at += pathBytes;
    p.payload = data + at;
    p.payloadLen = len - at;
    if (p.payloadLen > kMaxPayload) return false;
    out = p;
    return true;
}

bool parseAdvert(const Packet& p, Advert& out) {
    constexpr size_t kFixed = 32 + 4 + 64;  // key, timestamp, signature
    if (p.type != Payload::Advert || p.payloadLen < kFixed + 1) return false;
    Advert a;
    std::memcpy(a.key, p.payload, 32);
    a.timestamp = static_cast<uint32_t>(le32(p.payload + 32));
    const uint8_t* app = p.payload + kFixed;
    size_t left = p.payloadLen - kFixed;
    uint8_t flags = app[0];
    size_t at = 1;
    a.kind = flags & 0x0F;
    if (flags & 0x10) {
        if (left < at + 8) return false;
        a.hasLocation = true;
        a.latE6 = le32(app + at);
        a.lonE6 = le32(app + at + 4);
        at += 8;
    }
    if (flags & 0x20) at += 2;  // two reserved fields
    if (flags & 0x40) at += 2;
    if (at > left) return false;
    if (flags & 0x80)
        for (; at < left && app[at]; ++at) a.name += app[at] >= 0x20 && app[at] < 0x7F ? static_cast<char>(app[at]) : '?';
    out = a;
    return true;
}

bool parseDiscover(const Packet& p, Discover& out) {
    if (p.type != Payload::Control || p.payloadLen < 6) return false;
    uint8_t sub = p.payload[0] >> 4;
    Discover d;
    d.tag = static_cast<uint32_t>(le32(p.payload + 2));
    if (sub == 0x8) {
        d.kinds = p.payload[1];
    } else if (sub == 0x9) {
        d.response = true;
        d.kind = p.payload[0] & 0x0F;
        d.snr = static_cast<int8_t>(p.payload[1]) / 4.0f;
        d.id = p.payload + 6;
        d.idLen = p.payloadLen - 6;
        if (d.idLen != 8 && d.idLen != 32) return false;
    } else {
        return false;
    }
    out = d;
    return true;
}

const char* routeName(Route r) {
    switch (r) {
        case Route::TransportFlood: return "flood in a region";
        case Route::Flood: return "flood";
        case Route::Direct: return "direct";
        case Route::TransportDirect: return "direct in a region";
    }
    return "?";
}

const char* payloadName(Payload t) {
    switch (t) {
        case Payload::Request: return "request";
        case Payload::Response: return "response";
        case Payload::Text: return "text message";
        case Payload::Ack: return "ack";
        case Payload::Advert: return "advert";
        case Payload::GroupText: return "channel message";
        case Payload::GroupData: return "channel data";
        case Payload::AnonRequest: return "anonymous request";
        case Payload::Path: return "returned path";
        case Payload::Trace: return "trace";
        case Payload::Multipart: return "multipart";
        case Payload::Control: return "control";
        case Payload::RawCustom: return "custom";
    }
    return "?";
}

const char* payloadShort(Payload t) {
    switch (t) {
        case Payload::Request: return "req";
        case Payload::Response: return "rsp";
        case Payload::Text: return "txt";
        case Payload::Ack: return "ack";
        case Payload::Advert: return "adv";
        case Payload::GroupText: return "chan";
        case Payload::GroupData: return "cdat";
        case Payload::AnonRequest: return "anon";
        case Payload::Path: return "path";
        case Payload::Trace: return "trace";
        case Payload::Multipart: return "multi";
        case Payload::Control: return "ctl";
        case Payload::RawCustom: return "raw";
    }
    return "?";
}

const char* kindName(uint8_t kind) {
    switch (kind) {
        case 1: return "Chat node";
        case 2: return "Repeater";
        case 3: return "Room server";
        case 4: return "Sensor";
    }
    return "Node";
}

}  // namespace roro::meshcore
