#pragma once

#include <cstdint>
#include <string>

namespace roro {

// Ordered by trust: a source can only replace the time set by an equal or less trusted one. The phone's
// is set by the MeshCore app (M6, Q325): good enough to send with, and Wi-Fi's or a GNSS fix replaces it.
enum class TimeSource : uint8_t { None, Mesh, Phone, Ntp, Gnss };

// Wall-clock time on a device with no battery-backed clock: unset until a TimeSource provides
// it, then advanced from uptime. Stored in UTC; local display uses the POSIX TZ applied globally.
class ClockModel {
   public:
    // Returns false if a more trusted source already set the time.
    bool set(int64_t utcSeconds, TimeSource source, uint32_t nowMs);

    bool isSet() const { return source_ != TimeSource::None; }
    TimeSource source() const { return source_; }
    int64_t utcNow(uint32_t nowMs) const;

    static void applyTimezone(const char* posixTz);
    static std::string formatLocalTime(int64_t utcSeconds);  // "HH:MM"
    static std::string formatLocalDate(int64_t utcSeconds);  // "YYYY-MM-DD"
    static std::string formatAge(int64_t seconds);           // "now", "5 min ago", "3 h ago", "2 d ago"
    // How far the time zone applied is ahead of UTC at that moment, in minutes, summer time included: what the
    // MeshCore app's `get tz.offset` asks (M7, Q431).
    static int utcOffsetMinutes(int64_t utcSeconds);

   private:
    TimeSource source_ = TimeSource::None;
    int64_t utcAtSet_ = 0;
    uint32_t msAtSet_ = 0;
};

}  // namespace roro
