#pragma once

#include "memory_room.h"
#include "platform/tls.h"

#include <memory>
#include <string>

#include "http_head.h"
#include "platform/counted_client.h"

namespace roro {

// One HTTPS GET, read as a stream: the connection checks the server's chain and name against the
// roots in ca_roots.h, the head is parsed, and the body comes out whole whether the server sent it
// with a length or in chunks. Used by the Update Service to read Gitea's answers and to download a
// release. Redirects aren't followed: the device only goes where it was told to (Q163).
class HttpsGet {
   public:
    // A download, for an install: with dynamic TLS buffers (ADR 0006) an install took 65 KB in its task at the
    // lowest (memory::cost::kInstall), the TLS connection, the install's buffers and full 16 KB records together.
    // It starts with at least this much free: 80 KB, kept (ADR 0006), 5 above that cost less the update task's
    // 7 KB stack, and the margin; Q86's 20 KB to spare would want 85.
    static constexpr size_t kNeedFree = memory::inTask(memory::cost::kInstall, 7168) + 5 * 1024;
    // A short answer (a check, a list, a probe): a check took 31.4 KB in its task (2026-11-20), 35.3 with its
    // stack measured from rest (2026-11-23): less the update task's 7 KB stack, and the margin (memory_room.h),
    // 38 KB in the task (it was 64).
    static constexpr size_t kNeedFreeForAnswer = memory::inTask(memory::cost::kUpdateCheck, 7168);

    // Carrying on a download (issue #54) happens in the middle of an install, whose own buffers
    // (about 8 KB, measured: 78 KB free between two connections) are already taken out of what is
    // free, and with the screen taken over nothing else will ask for memory: a TLS connection's peak as it was
    // before dynamic buffers (memory::cost::kTlsStatic, not measured again for this) and 12 KB, 64 KB.
    static constexpr size_t kNeedFreeToCarryOn = memory::cost::kTlsStatic + 12 * 1024;

    explicit HttpsGet(net::User user) : tls_(user) {}
    ~HttpsGet() { close(); }

    // Connects and reads the head. "" when a 200 is on its way, or why not, in words for the screen.
    std::string open(const std::string& host, const std::string& path, const char* accept, size_t needFree = kNeedFree);
    // The same, for the rest of a file from byte `from` (issue #54): asks for that range, with
    // `ifRange` (an ETag, or "") so that a file that changed comes whole. The answer, a 206 or
    // not, is for the caller to judge with head(): "" here only says a head was read.
    std::string openFrom(const std::string& host, const std::string& path, const char* accept, long from, const std::string& ifRange);
    long contentLength() const { return head_.contentLength; }  // -1: not known
    const release::HttpHead& head() const { return head_; }

    // Body bytes into `buf`: how many, 0 at the end, -1 when the connection broke or stalled
    // before the end.
    int read(uint8_t* buf, size_t len);
    void close();

   private:
    static constexpr size_t kRaw = 1024;
    static constexpr uint32_t kStallMs = 10000;

    int readRaw(uint8_t* into, size_t len);  // from the connection, waiting up to kStallMs
    std::string request(const std::string& host, const std::string& path, const char* accept, const std::string& more, size_t needFree);

    Counted<net::TlsClient> tls_;
    release::HttpHead head_;
    release::ChunkedDecoder chunks_;
    std::unique_ptr<uint8_t[]> raw_;
    std::string early_;  // body bytes that arrived with the head
    size_t earlyAt_ = 0;
    long left_ = -1;  // body bytes still to come, if the server said how many
    bool done_ = false;
};

}  // namespace roro
