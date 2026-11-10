#pragma once

#include <cstddef>
#include <cstdint>

#include "airtime_cap.h"

namespace roro::lora {

// How long a LoRa packet is on the air, in milliseconds: Semtech's formula (SX1261/2 datasheet,
// section 6.1.4), explicit header and CRC on, low data rate optimisation when a symbol lasts more
// than 16 ms. `cr` is the coding rate's denominator, 5 to 8 (4/5 to 4/8).
uint32_t airtimeMs(size_t payloadBytes, uint8_t sf, float bwKHz, uint8_t cr, uint16_t preamble);

// The cap (airtime_cap.h) as time: milliseconds of transmitting allowed in any hour.
constexpr uint32_t kAirtimeBudgetMs = 3600000u / 1000u * MESH_AIRTIME_CAP_PERMILLE;

// MeshCore's airtime factor, from the cap unless a development build set it.
float airtimeFactor();

// The time the device has transmitted in the last hour, in one-minute buckets: the minute under way
// and the 59 before it, so a whole minute too many may be counted, never too few (M5, Q305: the
// Radio Service refuses what would go past the cap). 240 bytes.
class AirtimeBudget {
   public:
    explicit AirtimeBudget(uint32_t budgetMs = kAirtimeBudgetMs) : budgetMs_(budgetMs) {}
    uint32_t budgetMs() const { return budgetMs_; }
    uint32_t usedMs(uint32_t nowMs) const;
    bool fits(uint32_t nowMs, uint32_t airtime) const { return usedMs(nowMs) + airtime <= budgetMs_; }
    // How long until `airtime` more fits; 0 when it does now. More than an hour: it never will.
    uint32_t waitMs(uint32_t nowMs, uint32_t airtime) const;
    void record(uint32_t nowMs, uint32_t airtime);

   private:
    static constexpr uint32_t kMinuteMs = 60000;
    static constexpr int kBuckets = 60;
    uint32_t sumSince(uint32_t firstMinute, uint32_t nowMinute) const;
    // millis() wraps after 49.7 days: minutes are counted from a 64-bit time, which notices it.
    uint64_t fullMs(uint32_t nowMs) const;
    static uint32_t minuteOf(uint64_t fullMs);
    uint32_t budgetMs_;
    uint32_t ms_[kBuckets] = {};
    uint32_t minute_[kBuckets] = {};  // which minute each bucket holds: nowMs / 60000
    bool used_[kBuckets] = {};
    uint32_t lastMs_ = 0, wraps_ = 0;
};

}  // namespace roro::lora
