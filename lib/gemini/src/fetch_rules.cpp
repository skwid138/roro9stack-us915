#include "fetch_rules.h"

#include <cstring>
#include <vector>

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

namespace {
// `key` used now: last in the order, and the oldest beyond kMaxPins removed.
void touchPin(KeyValueStore& store, const std::string& key) {
    std::string text;
    store.getString(kPinOrder, text);
    std::vector<std::string> order;
    for (size_t at = 0; at < text.size();) {
        size_t comma = text.find(',', at);
        std::string k = text.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        if (!k.empty() && k != key) order.push_back(k);
        at = comma == std::string::npos ? text.size() : comma + 1;
    }
    if (!text.empty() && text.size() >= key.size() && text.compare(text.size() - key.size(), key.size(), key) == 0 &&
        order.size() + 1 <= kMaxPins)
        return;  // already the last used: nothing to write
    order.push_back(key);
    while (order.size() > kMaxPins) {
        store.remove(order.front().c_str());
        order.erase(order.begin());
    }
    std::string out;
    for (const std::string& k : order) out += (out.empty() ? "" : ",") + k;
    store.putString(kPinOrder, out);
}
}  // namespace

Pin checkPin(KeyValueStore& store, const std::string& key, const std::string& presented, std::string& pinned) {
    Pin result;
    if (!store.getString(key.c_str(), pinned) || pinned.empty()) {
        store.putString(key.c_str(), presented);
        pinned = presented;
        result = Pin::First;
    } else {
        result = pinned == presented ? Pin::Same : Pin::Changed;
    }
    touchPin(store, key);
    return result;
}

void setPin(KeyValueStore& store, const std::string& key, const std::string& fingerprint) {
    store.putString(key.c_str(), fingerprint);
    touchPin(store, key);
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
