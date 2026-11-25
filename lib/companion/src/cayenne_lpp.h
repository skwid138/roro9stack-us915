#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The device's telemetry (M7, Q424, Q425, Q432) in CayenneLPP, as upstream's companion writes it at our
// pin with electroniccats/CayenneLPP 1.6.1 (lib/companion/PROTOCOL.md, "Telemetry"): records of
// <channel> <type> <value, most significant byte first>, each value multiplied and truncated, a negative
// one in two's complement in the field's width. Read back for the tests, and for others' telemetry.
namespace roro::companion {

// What a node may have (upstream's SensorManager.h): the node's permission bits shifted down by one.
constexpr uint8_t kTelemBase = 0x01;  // the battery and the chip's temperature
constexpr uint8_t kTelemLocation = 0x02;  // the position, with base only
constexpr uint8_t kTelemEnvironment = 0x04;  // environment sensors: the device has none (Q423)

constexpr uint8_t kLppChannelSelf = 1;  // upstream's TELEM_CHANNEL_SELF
constexpr uint8_t kLppTemperature = 0x67;  // int16, 0.1 C
constexpr uint8_t kLppVoltage = 0x74;  // uint16, 0.01 V
constexpr uint8_t kLppGps = 0x88;  // int24 latitude and longitude, 0.0001 degree; int24 altitude, 0.01 m

struct GnssPosition {
    double latitude = 0, longitude = 0;  // degrees, south and west negative
    float altitudeM = 0;  // above mean sea level; 0 when the fix has none, as upstream
};

// What the device can tell now; each part only when it is known.
struct Telemetry {
    std::optional<uint16_t> batteryMv;
    std::optional<float> chipTempC;
    std::optional<GnssPosition> fix;  // only while the GNSS has a fix (Q424)
};

// The LPP bytes for what `allowed` (kTelem* bits) lets out, written to `out`: the voltage, then the
// position, then the temperature, all on channel 1. Nothing without base. A record that doesn't fit in
// what is left of `max` is left out, as upstream's library does, and a later smaller one may still go in.
// Returns the bytes written.
size_t encodeTelemetry(const Telemetry& telemetry, uint8_t allowed, uint8_t* out, size_t max);

struct LppRecord {
    uint8_t channel = 0;
    uint8_t type = 0;  // kLppVoltage, kLppTemperature or kLppGps
    double value = 0;  // volts or degrees C
    double latitude = 0, longitude = 0, altitudeM = 0;  // kLppGps
};

// The records of an LPP buffer, of the three types above; false at an unknown type or a record cut
// short, with the records before it in `out`.
bool decodeLpp(const uint8_t* data, size_t len, std::vector<LppRecord>& out);

}  // namespace roro::companion
