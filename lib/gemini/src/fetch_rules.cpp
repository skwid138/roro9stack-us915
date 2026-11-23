#include "fetch_rules.h"

#include <cstring>

#include "gemini_url.h"

namespace roro::gemini {

namespace {
constexpr const char* kSavedMark = "> Saved from ";
}

std::string whyCut(size_t bytes, size_t lines, size_t incoming, size_t freeBefore, size_t freeNow) {
    if (bytes + incoming > kMaxBody) return "longer than 64 KB";
    // Once the connection closes its ~50 KB comes back: the page may then use what was free before, less the
    // steady floor. Meanwhile the heap must stay above the transient floor. Both with the next chunk.
    if (freeBefore < kSteadyFloor + pageCost(bytes, lines) + TextBuffer::kChunk + incoming) return "not enough memory to keep it";
    if (freeNow < kTransientFloor + TextBuffer::kChunk + incoming) return "not enough memory while receiving";
    return "";
}

size_t HeaderReader::feed(const char* data, size_t len) {
    size_t i = 0;
    while (!done_ && !tooLong_ && i < len) {
        char c = data[i++];
        if (c == '\n') done_ = true;
        else if (c != '\r') line_ += c;
        if (line_.size() > kMaxLength) tooLong_ = true;
    }
    return i;
}

Pin checkPin(KeyValueStore& store, const std::string& key, const std::string& presented, std::string& pinned) {
    if (!store.getString(key.c_str(), pinned) || pinned.empty()) {
        store.putString(key.c_str(), presented);
        pinned = presented;
        return Pin::First;
    }
    return pinned == presented ? Pin::Same : Pin::Changed;
}

Hop nextHop(const std::string& url, const std::string& meta, int hop) {
    std::string next = resolve(url, meta);
    if (!isGemini(next)) return {"", "Redirect to another protocol: " + next};
    if (hop + 1 > kMaxRedirects) return {"", "Too many redirects"};
    return {next, ""};
}

std::string savedMark(const std::string& url, const std::string& date) { return std::string(kSavedMark) + url + " on " + date; }

bool parseSavedMark(const std::string& raw, std::string& url, std::string& date) {
    std::string line = raw;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    url.clear();
    date.clear();
    if (line.rfind(kSavedMark, 0) != 0) return false;
    std::string rest = line.substr(std::strlen(kSavedMark));
    size_t on = rest.find(" on ");
    url = rest.substr(0, on);
    if (on != std::string::npos) date = rest.substr(on + 4);
    return true;
}

}  // namespace roro::gemini
