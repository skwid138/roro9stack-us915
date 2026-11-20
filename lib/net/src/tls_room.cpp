#include "tls_room.h"

namespace roro::net {

std::string tlsShortfall(size_t freeBytes, size_t largestBlock, size_t needFree) {
    if (freeBytes < needFree)
        return std::to_string(freeBytes / 1024) + " KB free, " + std::to_string(needFree / 1024) + " needed";
    if (largestBlock < kTlsRecordBlock)
        return "the largest free block is " + std::to_string(largestBlock / 1024) + " KB, " +
               std::to_string(kTlsRecordBlock / 1024) + " needed";
    return "";
}

}  // namespace roro::net
