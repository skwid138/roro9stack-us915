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

// A job that isn't TLS but takes much of the heap (SSH and SCP: 75 KB for a 63 KB peak) beside a connected
// IRC: IRC's next record must still find its block, or IRC drops (2026-11-20: SSH beside IRC could leave
// about 5 KB). `need`, and that block too while IRC is connected.
constexpr size_t needBesideIrc(size_t need, bool ircConnected) { return need + (ircConnected ? kTlsRecordBlock : 0); }

// "" when `freeBytes` reaches needBesideIrc(); otherwise why not, and what to close: IRC alone when it
// would be enough without it, otherwise `advice` (memory::advice(): what holds the memory now).
std::string roomBesideIrc(size_t freeBytes, size_t need, bool ircConnected, const std::string& advice);

}  // namespace roro::net
