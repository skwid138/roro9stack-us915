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

std::string roomBesideIrc(size_t freeBytes, size_t need, bool ircConnected) {
    size_t want = needBesideIrc(need, ircConnected);
    if (freeBytes >= want) return "";
    std::string counts = std::to_string(freeBytes / 1024) + " KB free, " + std::to_string(want / 1024) + " needed";
    if (ircConnected && freeBytes >= need) return "Not enough memory beside IRC (" + counts + "): close IRC first";
    return "Not enough memory (" + counts + "): close " + (ircConnected ? "IRC or a Gemini page" : "a Gemini page or the Scanner");
}

}  // namespace roro::net
