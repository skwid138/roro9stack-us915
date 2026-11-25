// The device's telemetry in CayenneLPP (lib/companion/src/cayenne_lpp.h, M7 Q424): the bytes upstream's
// companion sends at our pin with electroniccats/CayenneLPP 1.6.1 (lib/companion/PROTOCOL.md, "Telemetry"),
// and read back. All values are made up.
#include <unity.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "cayenne_lpp.h"

using namespace roro::companion;

void setUp() {}
void tearDown() {}

namespace {

using Bytes = std::vector<uint8_t>;

Bytes hex(const char* s) {
    Bytes out;
    auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (; *s; ++s) {
        if (*s == ' ') continue;
        out.push_back(static_cast<uint8_t>(nib(s[0]) << 4 | nib(s[1])));
        ++s;
    }
    return out;
}

// PROTOCOL.md's worked example: 3950 mV; 12.345678, -7.654321, 100 m; the chip at 41 C.
Telemetry example() {
    Telemetry t;
    t.batteryMv = 3950;
    t.chipTempC = 41.0f;
    t.fix = GnssPosition{12.345678, -7.654321, 100.0f};
    return t;
}

Bytes encode(const Telemetry& t, uint8_t allowed, size_t max = 180) {
    Bytes out(max + 8, 0xEE);  // room past max: nothing may be written there
    size_t n = encodeTelemetry(t, allowed, out.data(), max);
    for (size_t i = max; i < out.size(); ++i) TEST_ASSERT_EQUAL_HEX8(0xEE, out[i]);
    out.resize(n);
    return out;
}

void assertBytes(const char* expected, const Bytes& actual) {
    Bytes e = hex(expected);
    TEST_ASSERT_EQUAL_MESSAGE(e.size(), actual.size(), expected);
    if (!e.empty()) TEST_ASSERT_EQUAL_HEX8_ARRAY(e.data(), actual.data(), e.size());
}

// Unity's checks of doubles are off in this build.
void assertNear(double expected, double actual) {
    char message[64];
    snprintf(message, sizeof(message), "expected %.9f, was %.9f", expected, actual);
    TEST_ASSERT_TRUE_MESSAGE(fabs(expected - actual) < 1e-9, message);
}

}  // namespace

void test_worked_example_exactly() {
    assertBytes("01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a",
                encode(example(), kTelemBase | kTelemLocation));
}

void test_base_only_has_no_position() {
    assertBytes("01 74 01 8b 01 67 01 9a", encode(example(), kTelemBase));
}

void test_environment_adds_nothing() {
    assertBytes("01 74 01 8b 01 67 01 9a", encode(example(), kTelemBase | kTelemEnvironment));
}

void test_location_without_a_fix_has_no_position() {
    Telemetry t = example();
    t.fix.reset();
    assertBytes("01 74 01 8b 01 67 01 9a", encode(t, kTelemBase | kTelemLocation));
}

void test_nothing_at_all_without_base() {
    TEST_ASSERT_EQUAL(0, encode(example(), 0).size());
    TEST_ASSERT_EQUAL(0, encode(example(), kTelemLocation).size());
    TEST_ASSERT_EQUAL(0, encode(example(), kTelemLocation | kTelemEnvironment).size());
}

void test_parts_not_known_are_left_out() {
    Telemetry t = example();
    t.chipTempC.reset();
    assertBytes("01 74 01 8b", encode(t, kTelemBase));
    t = example();
    t.batteryMv.reset();
    assertBytes("01 67 01 9a", encode(t, kTelemBase));
    TEST_ASSERT_EQUAL(0, encode(Telemetry{}, kTelemBase | kTelemLocation).size());
}

void test_negatives_in_twos_complement() {
    Telemetry t;
    t.chipTempC = -5.5f;  // -55: ff c9
    t.fix = GnssPosition{-33.8688, -151.2093, -12.34f};  // -338688, -1512093, -1234
    assertBytes("01 88 fa d5 00 e8 ed 63 ff fb 2e 01 67 ff c9", encode(t, kTelemBase | kTelemLocation));
}

void test_values_are_truncated_not_rounded() {
    Telemetry t;
    t.batteryMv = 3999;  // 3.99 V, not 4.00
    t.chipTempC = 41.97f;  // 41.9, not 42.0
    t.fix = GnssPosition{12.34569, -7.65439, 99.999f};  // 123456, -76543 (towards zero), 9999
    assertBytes("01 74 01 8f 01 88 01 e2 40 fe d5 01 00 27 0f 01 67 01 a3", encode(t, kTelemBase | kTelemLocation));
    t.chipTempC = -0.05f;  // towards zero: 0
    t.fix.reset();
    assertBytes("01 74 01 8f 01 67 00 00", encode(t, kTelemBase));
}

// The position is exact (Q424): nothing rounded but LPP's own 0.0001 degree, and a value that is a whole
// number of those is not lost to its binary form (12.3456 x 10000 is 123455.99999... in a double).
void test_position_exactly_at_lpps_step() {
    Telemetry t;
    t.fix = GnssPosition{12.3456, 0.3, 0.29f};
    t.batteryMv = 3950;
    assertBytes("01 74 01 8b 01 88 01 e2 40 00 0b b8 00 00 1d", encode(t, kTelemBase | kTelemLocation));
}

// Upstream's library leaves out a record that doesn't fit what is left, and goes on with the next.
void test_a_buffer_too_small() {
    const uint8_t all = kTelemBase | kTelemLocation;
    TEST_ASSERT_EQUAL(0, encode(example(), all, 0).size());
    TEST_ASSERT_EQUAL(0, encode(example(), all, 3).size());
    assertBytes("01 74 01 8b", encode(example(), all, 4));
    assertBytes("01 74 01 8b", encode(example(), all, 7));
    assertBytes("01 74 01 8b 01 67 01 9a", encode(example(), all, 8));  // no room for the position
    assertBytes("01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10", encode(example(), all, 15));
    assertBytes("01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10", encode(example(), all, 18));
    TEST_ASSERT_EQUAL(19, encode(example(), all, 19).size());
}

void test_decode_the_worked_example() {
    Bytes b = hex("01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a");
    std::vector<LppRecord> r;
    TEST_ASSERT_TRUE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_EQUAL(3, r.size());
    TEST_ASSERT_EQUAL(1, r[0].channel);
    TEST_ASSERT_EQUAL_HEX8(kLppVoltage, r[0].type);
    assertNear(3.95, r[0].value);
    TEST_ASSERT_EQUAL_HEX8(kLppGps, r[1].type);
    assertNear(12.3456, r[1].latitude);
    assertNear(-7.6543, r[1].longitude);
    assertNear(100.0, r[1].altitudeM);
    TEST_ASSERT_EQUAL_HEX8(kLppTemperature, r[2].type);
    assertNear(41.0, r[2].value);
}

void test_decode_negatives_and_other_channels() {
    Bytes b = hex("01 88 fa d5 00 e8 ed 63 ff fb 2e 03 67 ff c9");
    std::vector<LppRecord> r;
    TEST_ASSERT_TRUE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_EQUAL(2, r.size());
    assertNear(-33.8688, r[0].latitude);
    assertNear(-151.2093, r[0].longitude);
    assertNear(-12.34, r[0].altitudeM);
    TEST_ASSERT_EQUAL(3, r[1].channel);
    assertNear(-5.5, r[1].value);
}

void test_decode_stops_at_an_unknown_type_or_a_cut_record() {
    std::vector<LppRecord> r;
    Bytes b = hex("01 74 01 8b 02 68 50");  // humidity: not one of ours
    TEST_ASSERT_FALSE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_EQUAL(1, r.size());
    r.clear();
    b = hex("01 74 01 8b 01 88 01 e2 40");
    TEST_ASSERT_FALSE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_EQUAL(1, r.size());
    r.clear();
    b = hex("01");
    TEST_ASSERT_FALSE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_TRUE(decodeLpp(b.data(), 0, r));
    TEST_ASSERT_EQUAL(0, r.size());
}

void test_round_trip() {
    Telemetry t;
    t.batteryMv = 4123;
    t.chipTempC = 27.0f;
    t.fix = GnssPosition{-0.0001, 179.9999, 8848.86f};
    Bytes b = encode(t, kTelemBase | kTelemLocation);
    std::vector<LppRecord> r;
    TEST_ASSERT_TRUE(decodeLpp(b.data(), b.size(), r));
    TEST_ASSERT_EQUAL(3, r.size());
    assertNear(4.12, r[0].value);
    assertNear(-0.0001, r[1].latitude);
    assertNear(179.9999, r[1].longitude);
    assertNear(8848.86, r[1].altitudeM);
    assertNear(27.0, r[2].value);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_worked_example_exactly);
    RUN_TEST(test_base_only_has_no_position);
    RUN_TEST(test_environment_adds_nothing);
    RUN_TEST(test_location_without_a_fix_has_no_position);
    RUN_TEST(test_nothing_at_all_without_base);
    RUN_TEST(test_parts_not_known_are_left_out);
    RUN_TEST(test_negatives_in_twos_complement);
    RUN_TEST(test_values_are_truncated_not_rounded);
    RUN_TEST(test_position_exactly_at_lpps_step);
    RUN_TEST(test_a_buffer_too_small);
    RUN_TEST(test_decode_the_worked_example);
    RUN_TEST(test_decode_negatives_and_other_channels);
    RUN_TEST(test_decode_stops_at_an_unknown_type_or_a_cut_record);
    RUN_TEST(test_round_trip);
    return UNITY_END();
}
