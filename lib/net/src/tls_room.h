#pragma once

#include <cstddef>
#include <string>

// Room for a TLS connection (ADR 0006, 2026-11-20). mbedTLS's buffers are dynamic: each record received takes
// a block of its own size, up to 16,749 bytes for a full one (16 KB of content and its overhead), so besides
// the free heap a connection needs one block that large. Without it the connection starts, then drops.
namespace roro::net {

constexpr size_t kTlsRecordBlock = 17 * 1024;  // a full record's receive buffer, with the allocator's overhead

// "" when `freeBytes` reaches `needFree` and `largestBlock` reaches kTlsRecordBlock; otherwise what is short,
// in KB: "38 KB free, 70 needed" or "the largest free block is 12 KB, 17 needed".
std::string tlsShortfall(size_t freeBytes, size_t largestBlock, size_t needFree);

}  // namespace roro::net
