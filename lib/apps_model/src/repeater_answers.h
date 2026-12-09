#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// A repeater's binary answers (M7 step 2, Q468): the status, neighbours, access list and owner pages of
// the Repeater Admin App, and the requests that ask for them (lib/companion/PROTOCOL.md §2.4, §2.5). Each
// parser takes the answer after its 4-byte tag, as MeshNode's onResponse gives it: zeros may follow, up to
// the cipher's 16-byte block, and are told from the answer.
namespace roro::rpt {

// Request types, the first byte of a request (upstream's REQ_TYPE_*).
constexpr uint8_t kRequestStatus = 0x01;
constexpr uint8_t kRequestTelemetry = 0x03;
constexpr uint8_t kRequestAccessList = 0x05;
constexpr uint8_t kRequestNeighbours = 0x06;
constexpr uint8_t kRequestOwner = 0x07;

// RepeaterStats (§2.4): a repeater's 56 bytes, a room server's 52 (two counters of its own from offset
// 48), or an older repeater's 48 (meshcore.js reads the last two only when present).
constexpr size_t kStatsSize = 56;
constexpr size_t kRoomStatsSize = 52;
constexpr size_t kOldStatsSize = 48;

struct Stats {
    uint16_t battMilliVolts = 0;
    uint16_t txQueue = 0;  // packets waiting to go out
    int16_t noiseFloor = 0, lastRssi = 0;  // dBm
    uint32_t packetsRecv = 0, packetsSent = 0;
    uint32_t airTimeSecs = 0, upTimeSecs = 0;  // transmitting, and since its start
    uint32_t sentFlood = 0, sentDirect = 0, recvFlood = 0, recvDirect = 0;
    uint16_t errEvents = 0;  // 0x01 queue full, 0x02 CAD timeout, 0x04 start-RX timeout, 0x100 a bad CLI text
    int16_t lastSnrX4 = 0;
    uint16_t directDups = 0, floodDups = 0;
    bool room = false;
    bool hasRx = false;  // a repeater's last two fields came
    uint32_t rxAirTimeSecs = 0, recvErrors = 0;
    uint16_t posted = 0, postPushes = 0;  // a room server's

    // For the App's page: "3.95 V", "2d 03h", "1h 02m (2.1%)", "-116 dBm", "6.25 dB"...
    std::string battery() const;
    std::string uptime() const;
    std::string airtime() const;    // its share of the uptime after it
    std::string rxAirtime() const;  // "" when it didn't come
    std::string noise() const;
    std::string rssi() const;
    std::string snr() const;
    std::string errors() const;     // the flags in words, "none" without
    // Every field as (label, value), in the page's order.
    std::vector<std::pair<std::string, std::string>> lines() const;
};
// False when too short. `room`: a room server's layout (the App knows the node's type: an answer padded to
// the cipher's block is as long either way).
bool parseStats(const uint8_t* data, size_t len, Stats& out, bool room = false);

// Neighbours (§2.5, request 06): repeaters heard zero hop, `count` from `offset`, in an order, each with
// `prefixLength` bytes of its key. 10 with 8 bytes fit an answer, as meshcore.js asks.
enum class NeighbourOrder : uint8_t { Newest = 0, Oldest = 1, Strongest = 2, Weakest = 3 };
struct NeighboursQuery {
    uint8_t count = 10;
    uint16_t offset = 0;
    NeighbourOrder order = NeighbourOrder::Newest;
    uint8_t prefixLength = 8;
};
// `06 00 <count> <offset u16> <order> <prefix length> <random 4>`: the random bytes make each request
// unlike the last.
std::vector<uint8_t> neighboursRequest(const NeighboursQuery& q, uint32_t random);

struct Neighbour {
    uint8_t prefix[32] = {};
    uint8_t prefixLength = 0;
    uint32_t heardSecsAgo = 0;
    int8_t snrX4 = 0;
    std::string key() const;  // the prefix in hex
    std::string snr() const;  // "6.25 dB"
    std::string heard() const;  // "5m ago"
};
struct Neighbours {
    int total = 0;  // how many it has, beyond those returned
    std::vector<Neighbour> list;
};
// `prefixLength` as asked (the answer doesn't say). False when shorter than it says.
bool parseNeighbours(const uint8_t* data, size_t len, uint8_t prefixLength, Neighbours& out);

// The access list (§2.5, request 05, admin only): 6 bytes of each key and its permissions, guests left out.
std::vector<uint8_t> accessListRequest();
struct AccessEntry {
    uint8_t prefix[6] = {};
    uint8_t permissions = 0;
    int role() const { return permissions & 3; }
    const char* roleName() const;  // guest, read-only, read-write, admin
    std::string key() const;       // the prefix in hex: enough for `setperm <prefix> 0`
};
bool parseAccessList(const uint8_t* data, size_t len, std::vector<AccessEntry>& out);

// The owner (§2.5, request 07): "<firmware>\n<name>\n<owner info>", the owner info's own lines kept.
std::vector<uint8_t> ownerRequest();
struct OwnerInfo {
    std::string firmware, name, owner;
};
bool parseOwner(const uint8_t* data, size_t len, OwnerInfo& out);

// Display helpers shared with the App.
std::string formatDuration(uint32_t secs);  // "45s", "12m 05s", "5h 02m", "2d 03h"
std::string formatSnr(int snrX4);           // "-7.25 dB"
std::string toHex(const uint8_t* bytes, size_t len);

}  // namespace roro::rpt
