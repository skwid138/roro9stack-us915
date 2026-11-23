#pragma once

#include <cstdint>
#include <string>

namespace roro {

// A line of text an App shows for a few seconds, at the foot of its screen: "Copied x", "Logging in...".
// Eleven Apps and pages each kept their own string, time and expiry test (re-check of 2026-11-19, item 13),
// and two never cleared theirs, so they redrew at every pass once it had expired. Here expired() is the
// only way to learn it has gone, and it says so once.
class Notice {
   public:
    static constexpr uint32_t kShownMs = 4000;

    explicit Notice(uint32_t shownMs = kShownMs) : shownMs_(shownMs) {}

    void say(std::string text, uint32_t nowMs) {
        text_ = std::move(text);
        sinceMs_ = nowMs;
    }
    void clear() { text_.clear(); }

    bool shown() const { return !text_.empty(); }
    const std::string& text() const { return text_; }

    // True once, when the text has been shown its time: it's gone then, and the App redraws. Compared signed:
    // an App's pass reads the time before its keys, and a key's say() is then "later" than the pass, which
    // an unsigned difference takes for 49 days.
    bool expired(uint32_t nowMs) {
        if (text_.empty() || static_cast<int32_t>(nowMs - sinceMs_) < static_cast<int32_t>(shownMs_)) return false;
        text_.clear();
        return true;
    }

   private:
    uint32_t shownMs_;
    std::string text_;
    uint32_t sinceMs_ = 0;
};

}  // namespace roro
