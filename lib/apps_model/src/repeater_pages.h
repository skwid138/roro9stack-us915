#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "repeater_answers.h"

// The Repeater Admin App's pages (M7 step 2, Q468, Q479), as lines of text: what the App draws, kept here so
// it is host-tested. The answers are parsed by repeater_answers.h; this only words them.
namespace roro::rpt {

// A trace to the repeater and back (Q479): out by the route known to it (upstream's encoded path length and
// its bytes; 0xFF for none, as a neighbour), through the repeater, then back the same way, a hash a hop. Each
// hash is the first byte of a node's key, or the first 2 when the route has longer hashes (`flags` bits 0-1
// say which, as MeshNode::sendTrace takes them). False when it would pass 64 bytes.
bool traceRoute(const uint8_t* path, uint8_t encodedLen, const uint8_t* repeaterKey, std::vector<uint8_t>& hashes,
                uint8_t& flags);

// A trace that came back: a line a hop, the hash that heard it and its SNR, then this device's. `snrs` x4, one
// per hop, as upstream adds them.
std::vector<std::string> traceLines(const uint8_t* hashes, size_t hashLen, uint8_t flags, const int8_t* snrs,
                                    size_t snrCount, float lastSnr);

// Telemetry, CayenneLPP (Q468): the voltage, the temperature and the position the companion's decoder reads,
// zeros after the last record (the cipher's padding) left out; anything else said in bytes.
std::vector<std::string> telemetryLines(const uint8_t* lpp, size_t len);

// The other pages: neighbours (key prefix, SNR, when heard), the access list (`ownKeyHex` marks this device),
// the owner.
std::vector<std::string> neighbourLines(const Neighbours& n);
std::vector<std::string> accessLines(const std::vector<AccessEntry>& list, const std::string& ownKeyHex);
std::vector<std::string> ownerLines(const OwnerInfo& o);

// A CLI reply as its row shows it: one line as it is; several (`neighbors`, `get acl`...) counted, RptAdmHelp
// (`i`) showing them in full. replyLines splits a reply on its line ends, `\r` dropped, blank lines left out.
std::string rowSummary(const std::string& reply);
std::vector<std::string> replyLines(const std::string& reply);

}  // namespace roro::rpt
