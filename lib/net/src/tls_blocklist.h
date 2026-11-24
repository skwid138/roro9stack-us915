#pragma once

#include <string>

// TLS servers this device can't connect to (ADR 0006, 2026-11-20): they send their handshake in
// 512-byte records, a message split over several. ESP-IDF 5.5's dynamic TLS buffers overflowed the heap
// on that, and restarted the device; with the fixes of idf/patches/esp-idf (2026-11-24) they refuse the
// record instead, and the handshake fails all the same (ServerHello and Certificate share a record). So
// they're refused by name, with words that say why. They were found by a scan of 2,808 Gemini capsules
// (no IRC network or large website does it).
namespace roro::net {

// True for a listed host: any case, a trailing dot ignored, its subdomains not included.
bool tlsBlocked(const std::string& host);

// What to tell the user, for a blocked host.
std::string tlsBlockedReason(const std::string& host);

}  // namespace roro::net
