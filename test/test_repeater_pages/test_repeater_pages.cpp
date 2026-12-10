#include <unity.h>

#include <string>
#include <vector>

#include "repeater_pages.h"

using namespace roro::rpt;

namespace {

uint8_t repeaterKey[32] = {0xab, 0xcd, 0xef};

}  // namespace

void setUp() {}
void tearDown() {}

// A neighbour (no route, or an empty one): the repeater alone, which hears it and sends it back.
void test_a_trace_to_a_neighbour() {
    std::vector<uint8_t> hashes;
    uint8_t flags = 9;
    TEST_ASSERT_TRUE(traceRoute(nullptr, 0xFF, repeaterKey, hashes, flags));
    TEST_ASSERT_EQUAL(0, flags);
    TEST_ASSERT_EQUAL(1, hashes.size());
    TEST_ASSERT_EQUAL_HEX8(0xab, hashes[0]);
    TEST_ASSERT_TRUE(traceRoute(nullptr, 0, repeaterKey, hashes, flags));
    TEST_ASSERT_EQUAL(1, hashes.size());
}

// Out by the route, through the repeater, and back the same way (Q479).
void test_a_trace_out_and_back_by_the_route() {
    const uint8_t path[] = {0x11, 0x22};
    std::vector<uint8_t> hashes;
    uint8_t flags = 0;
    TEST_ASSERT_TRUE(traceRoute(path, 2, repeaterKey, hashes, flags));
    const uint8_t want[] = {0x11, 0x22, 0xab, 0x22, 0x11};
    TEST_ASSERT_EQUAL(sizeof want, hashes.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, hashes.data(), sizeof want);
}

// 2-byte hashes go as 2 (flags 1); 3-byte ones as their first 2.
void test_a_trace_with_longer_hashes() {
    const uint8_t two[] = {0x11, 0x12, 0x21, 0x22};
    std::vector<uint8_t> hashes;
    uint8_t flags = 0;
    TEST_ASSERT_TRUE(traceRoute(two, (1 << 6) | 2, repeaterKey, hashes, flags));
    TEST_ASSERT_EQUAL(1, flags);
    const uint8_t want2[] = {0x11, 0x12, 0x21, 0x22, 0xab, 0xcd, 0x21, 0x22, 0x11, 0x12};
    TEST_ASSERT_EQUAL(sizeof want2, hashes.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want2, hashes.data(), sizeof want2);
    const uint8_t three[] = {0x11, 0x12, 0x13};
    TEST_ASSERT_TRUE(traceRoute(three, (2 << 6) | 1, repeaterKey, hashes, flags));
    TEST_ASSERT_EQUAL(1, flags);
    const uint8_t want3[] = {0x11, 0x12, 0xab, 0xcd, 0x11, 0x12};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want3, hashes.data(), sizeof want3);
}

// More than 64 bytes out and back can't come back whole (MeshNode::sendTrace refuses it).
void test_a_trace_too_long() {
    uint8_t path[40] = {};
    std::vector<uint8_t> hashes;
    uint8_t flags = 0;
    TEST_ASSERT_TRUE(traceRoute(path, 31, repeaterKey, hashes, flags));  // 63 bytes
    TEST_ASSERT_EQUAL(63, hashes.size());
    TEST_ASSERT_FALSE(traceRoute(path, 32, repeaterKey, hashes, flags));
}

void test_trace_lines() {
    const uint8_t hashes[] = {0x11, 0xab, 0x11};
    const int8_t snrs[] = {25, -10, 4};
    auto lines = traceLines(hashes, 3, 0, snrs, 3, 5.5f);
    TEST_ASSERT_EQUAL(5, lines.size());
    TEST_ASSERT_EQUAL_STRING("3 hops, out and back", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("1. 11 heard it at 6.25 dB", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("2. ab heard it at -2.50 dB", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("This device heard it back at 5.50 dB", lines[4].c_str());
}

// Base telemetry, as a repeater gives it: the battery and the chip's temperature on channel 1, the cipher's zeros
// after them left out.
void test_telemetry_lines() {
    const uint8_t lpp[] = {0x01, 0x74, 0x01, 0x8b, 0x01, 0x67, 0x00, 0xeb, 0x00, 0x00, 0x00, 0x00};
    auto lines = telemetryLines(lpp, sizeof lpp);
    TEST_ASSERT_EQUAL(2, lines.size());
    TEST_ASSERT_EQUAL_STRING("Battery: 3.95 V", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Chip temperature: 23.5 C", lines[1].c_str());
    const uint8_t other[] = {0x02, 0x74, 0x04, 0xb0, 0x03, 0x68, 0x50};  // 12 V on channel 2, then a humidity
    lines = telemetryLines(other, sizeof other);
    TEST_ASSERT_EQUAL(2, lines.size());
    TEST_ASSERT_EQUAL_STRING("Voltage (channel 2): 12.00 V", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Other sensors: not read here", lines[1].c_str());
    lines = telemetryLines(lpp, 0);
    TEST_ASSERT_EQUAL_STRING("Nothing in the answer", lines[0].c_str());
}

void test_access_and_owner_lines() {
    std::vector<AccessEntry> list(2);
    const uint8_t own[6] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05};
    std::copy(own, own + 6, list[0].prefix);
    list[0].permissions = 3;
    list[1].prefix[0] = 0x99;
    list[1].permissions = 1;
    auto lines = accessLines(list, "000102030405060708");
    TEST_ASSERT_EQUAL(3, lines.size());
    TEST_ASSERT_EQUAL_STRING("2 nodes, guests left out", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("000102030405  admin  (this device)", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("990000000000  read-only", lines[2].c_str());
    OwnerInfo o{"v1.19.0", "Hill", "Ana\nana@example.org"};
    lines = ownerLines(o);
    TEST_ASSERT_EQUAL(5, lines.size());
    TEST_ASSERT_EQUAL_STRING("  ana@example.org", lines[4].c_str());
    lines = ownerLines(OwnerInfo{"v1", "R", ""});
    TEST_ASSERT_EQUAL_STRING("  (none)", lines[3].c_str());
}

void test_neighbour_lines() {
    Neighbours n;
    n.total = 3;
    n.list.resize(1);
    n.list[0].prefixLength = 2;
    n.list[0].prefix[0] = 0xaa;
    n.list[0].prefix[1] = 0xbb;
    n.list[0].heardSecsAgo = 300;
    n.list[0].snrX4 = 24;
    auto lines = neighbourLines(n);
    TEST_ASSERT_EQUAL(2, lines.size());
    TEST_ASSERT_EQUAL_STRING("1 of 3 heard directly", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING(("aabb  " + n.list[0].snr() + "  " + n.list[0].heard()).c_str(), lines[1].c_str());
}

// Seen on the device (2026-12-10): `neighbors` answered three lines, drawn in one row over its label.
void test_a_reply_of_several_lines() {
    std::string reply = "B16516:1652:-40\nEC8F0C:684:12\r\nAABBCC:96423:-7\n";
    TEST_ASSERT_EQUAL_STRING("3 lines, i", rowSummary(reply).c_str());
    auto lines = replyLines(reply);
    TEST_ASSERT_EQUAL(3, lines.size());
    TEST_ASSERT_EQUAL_STRING("EC8F0C:684:12", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("868.0,62.5,8,8", rowSummary("868.0,62.5,8,8").c_str());
    TEST_ASSERT_EQUAL_STRING("on", rowSummary("on\n").c_str());
    TEST_ASSERT_EQUAL_STRING("", rowSummary("").c_str());
    TEST_ASSERT_EQUAL(0, replyLines("\n \n").size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_trace_to_a_neighbour);
    RUN_TEST(test_a_trace_out_and_back_by_the_route);
    RUN_TEST(test_a_trace_with_longer_hashes);
    RUN_TEST(test_a_trace_too_long);
    RUN_TEST(test_trace_lines);
    RUN_TEST(test_telemetry_lines);
    RUN_TEST(test_access_and_owner_lines);
    RUN_TEST(test_neighbour_lines);
    RUN_TEST(test_a_reply_of_several_lines);
    return UNITY_END();
}
