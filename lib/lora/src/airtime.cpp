#include "airtime.h"

#include <cmath>

namespace roro::lora {

uint32_t airtimeMs(size_t payloadBytes, uint8_t sf, float bwKHz, uint8_t cr, uint16_t preamble) {
    double symbolMs = std::ldexp(1.0, sf) / bwKHz;  // 2^SF / BW, BW in kHz gives ms
    int lowRate = symbolMs > 16.0 ? 1 : 0;
    double preambleMs = (preamble + 4.25) * symbolMs;
    double bits = 8.0 * payloadBytes - 4.0 * sf + 28 + 16;  // CRC on, explicit header
    double symbols = 8 + std::fmax(std::ceil(bits / (4.0 * (sf - 2 * lowRate))) * cr, 0.0);
    return static_cast<uint32_t>(std::ceil(preambleMs + symbols * symbolMs));
}

float airtimeFactor() {
#ifdef MESH_AIRTIME_FACTOR
    return static_cast<float>(MESH_AIRTIME_FACTOR);
#else
    return 1000.0f / MESH_AIRTIME_CAP_PERMILLE - 1.0f;
#endif
}

uint64_t AirtimeBudget::fullMs(uint32_t nowMs) const {
    uint64_t wraps = wraps_ + (nowMs < lastMs_ ? 1 : 0);
    return (wraps << 32) | nowMs;
}

// Minutes are numbered from an hour before start, so the hour before any moment, even just after
// boot, starts at minute 1 or later: nothing has to be clamped, and nothing leaves the hour early.
uint32_t AirtimeBudget::minuteOf(uint64_t fullMs) { return static_cast<uint32_t>(fullMs / kMinuteMs) + kBuckets; }

uint32_t AirtimeBudget::sumSince(uint32_t firstMinute, uint32_t nowMinute) const {
    uint32_t sum = 0;
    for (int i = 0; i < kBuckets; ++i)
        if (used_[i] && minute_[i] >= firstMinute && minute_[i] <= nowMinute) sum += ms_[i];
    return sum;
}

uint32_t AirtimeBudget::usedMs(uint32_t nowMs) const {
    uint32_t now = minuteOf(fullMs(nowMs));
    return sumSince(now - (kBuckets - 1), now);
}

uint32_t AirtimeBudget::waitMs(uint32_t nowMs, uint32_t airtime) const {
    if (airtime > budgetMs_) return 0xFFFFFFFFu;
    uint64_t full = fullMs(nowMs);
    uint32_t now = minuteOf(full);
    uint32_t first = now - (kBuckets - 1);
    // After k more minute boundaries, the k oldest buckets have left the hour; after 60, all of them.
    for (uint32_t k = 0; k <= kBuckets; ++k) {
        uint32_t left = k == kBuckets ? 0 : sumSince(first + k, now);
        if (left + airtime <= budgetMs_) return k == 0 ? 0 : k * kMinuteMs - static_cast<uint32_t>(full % kMinuteMs);
    }
    return 0xFFFFFFFFu;
}

void AirtimeBudget::record(uint32_t nowMs, uint32_t airtime) {
    uint64_t full = fullMs(nowMs);
    if (nowMs < lastMs_) ++wraps_;
    lastMs_ = nowMs;
    uint32_t now = minuteOf(full);
    int i = static_cast<int>(now % kBuckets);
    if (!used_[i] || minute_[i] != now) {
        ms_[i] = 0;
        minute_[i] = now;
        used_[i] = true;
    }
    ms_[i] += airtime;
}

}  // namespace roro::lora
