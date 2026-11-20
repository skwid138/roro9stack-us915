#pragma once

#include <string>

// TLS servers this device must not connect to (ADR 0006, 2026-11-20). ESP-IDF 5.5's dynamic TLS
// buffers overflow the heap when a server splits a handshake message over several records, and
// these split theirs into 512-byte records: a handshake with one restarts the device. They were
// found by a scan of 2,808 Gemini capsules (no IRC network or large website does it).
namespace roro::net {

// True for a listed host: any case, a trailing dot ignored, its subdomains not included.
bool tlsBlocked(const std::string& host);

// What to tell the user, for a blocked host.
std::string tlsBlockedReason(const std::string& host);

}  // namespace roro::net
