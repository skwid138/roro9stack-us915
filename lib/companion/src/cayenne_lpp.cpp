#include "cayenne_lpp.h"

namespace roro::companion {

namespace {

constexpr size_t kHeader = 2;  // channel, type
constexpr size_t kVoltageSize = 2, kTemperatureSize = 2, kGpsSize = 9;

// A field of `width` bytes, most significant first; a negative value in two's complement.
void putField(uint8_t* p, int32_t value, size_t width) {
    uint32_t v = static_cast<uint32_t>(value);
    for (size_t i = width; i-- > 0; v >>= 8) p[i] = v & 0xFF;
}

int32_t getField(const uint8_t* p, size_t width, bool isSigned) {
    uint32_t v = 0;
    for (size_t i = 0; i < width; ++i) v = v << 8 | p[i];
    uint32_t sign = 1u << (8 * width - 1);
    if (isSigned && (v & sign)) v |= ~(sign | (sign - 1));
    return static_cast<int32_t>(v);
}

// A float reading, scaled and truncated in float as upstream's library does it: the same reading gives
// the same field.
int32_t scaled(float value, float multiplier) { return static_cast<int32_t>(value * multiplier); }

// The position, from the GNSS's doubles: exact (Q424), that is truncated towards zero at LPP's own step of
// 0.0001 degree and rounded nowhere else. A millionth of a step more absorbs a decimal value's binary
// form (12.3456 x 10000 is 123455.99999... in a double) and is far below what a GNSS can tell.
int32_t scaledDegrees(double degrees) {
    double v = degrees * 10000.0;
    return static_cast<int32_t>(v < 0 ? v - 1e-6 : v + 1e-6);
}

// Records on channel 1, each left out when it doesn't fit what is left, as upstream's library does.
class Writer {
   public:
    Writer(uint8_t* out, size_t max) : out_(out), max_(max) {}
    // Where the value goes, or nullptr when the record doesn't fit.
    uint8_t* record(uint8_t type, size_t size) {
        if (used_ + kHeader + size > max_) return nullptr;
        uint8_t* p = out_ + used_;
        p[0] = kLppChannelSelf;
        p[1] = type;
        used_ += kHeader + size;
        return p + kHeader;
    }
    size_t used() const { return used_; }

   private:
    uint8_t* out_;
    size_t max_;
    size_t used_ = 0;
};

}  // namespace

size_t encodeTelemetry(const Telemetry& telemetry, uint8_t allowed, uint8_t* out, size_t max) {
    if (!(allowed & kTelemBase)) return 0;  // location is worth nothing without base, as upstream
    Writer w(out, max);
    if (telemetry.batteryMv) {
        if (uint8_t* p = w.record(kLppVoltage, kVoltageSize)) putField(p, *telemetry.batteryMv / 10, kVoltageSize);
    }
    if ((allowed & kTelemLocation) && telemetry.fix) {
        if (uint8_t* p = w.record(kLppGps, kGpsSize)) {
            putField(p, scaledDegrees(telemetry.fix->latitude), 3);
            putField(p + 3, scaledDegrees(telemetry.fix->longitude), 3);
            putField(p + 6, scaled(telemetry.fix->altitudeM, 100.0f), 3);
        }
    }
    if (telemetry.chipTempC) {
        if (uint8_t* p = w.record(kLppTemperature, kTemperatureSize))
            putField(p, scaled(*telemetry.chipTempC, 10.0f), kTemperatureSize);
    }
    return w.used();
}

bool decodeLpp(const uint8_t* data, size_t len, std::vector<LppRecord>& out) {
    size_t i = 0;
    while (i < len) {
        if (len - i < kHeader) return false;
        LppRecord r;
        r.channel = data[i];
        r.type = data[i + 1];
        size_t size = r.type == kLppVoltage       ? kVoltageSize
                      : r.type == kLppTemperature ? kTemperatureSize
                      : r.type == kLppGps         ? kGpsSize
                                                  : 0;
        if (size == 0 || len - i - kHeader < size) return false;
        const uint8_t* p = data + i + kHeader;
        if (r.type == kLppVoltage) r.value = getField(p, kVoltageSize, false) / 100.0;
        if (r.type == kLppTemperature) r.value = getField(p, kTemperatureSize, true) / 10.0;
        if (r.type == kLppGps) {
            r.latitude = getField(p, 3, true) / 10000.0;
            r.longitude = getField(p + 3, 3, true) / 10000.0;
            r.altitudeM = getField(p + 6, 3, true) / 100.0;
        }
        out.push_back(r);
        i += kHeader + size;
    }
    return true;
}

}  // namespace roro::companion
