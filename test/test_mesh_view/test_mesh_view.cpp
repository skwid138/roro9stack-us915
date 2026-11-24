// What the Mesh App shows, as text (lib/mesh/mesh_view, M4 Q301).
#include <unity.h>

#include <cstring>

#include "mesh_view.h"

using namespace roro::mesh;

void setUp() {}
void tearDown() {}

static NodeRecord brusselsRepeater() {
    NodeRecord n;
    for (int i = 0; i < 32; ++i) n.key.bytes[i] = static_cast<uint8_t>(0x50 + i);
    n.name = "Brussels R1";
    n.type = 2;
    n.hasLocation = true;
    n.lat = 50846600;  // Grand-Place
    n.lon = 4352800;
    n.heardUtc = 1791575000;
    n.rssi = -97;
    n.snr = 6.5f;
    n.hops = 2;
    return n;
}

void test_ago() {
    TEST_ASSERT_EQUAL_STRING("40s", ago(1000, 1040).c_str());
    TEST_ASSERT_EQUAL_STRING("12m", ago(1000, 1000 + 12 * 60).c_str());
    TEST_ASSERT_EQUAL_STRING("3h", ago(1000, 1000 + 3 * 3600).c_str());
    TEST_ASSERT_EQUAL_STRING("2d", ago(1000, 1000 + 2 * 86400).c_str());
    TEST_ASSERT_EQUAL_STRING("?", ago(0, 1000).c_str());   // heard before the time was known
    TEST_ASSERT_EQUAL_STRING("?", ago(1000, -1).c_str());  // the time isn't known now
    TEST_ASSERT_EQUAL_STRING("0s", ago(2000, 1000).c_str());
}

void test_node_rows() {
    NodeRecord n = brusselsRepeater();
    Here nowhere;
    TEST_ASSERT_EQUAL_STRING("Brussels R1", nodeLabel(n).c_str());
    TEST_ASSERT_EQUAL_STRING("rptr 5m", nodeValue(n, 1791575300, nowhere).c_str());
    Here station{true, 50.8357, 4.3367};  // Brussels-South: about 1.7 km away
    std::string v = nodeValue(n, 1791575300, station);
    TEST_ASSERT_EQUAL_STRING("rptr 5m 1.7 km", v.c_str());
    n.name.clear();
    TEST_ASSERT_EQUAL_STRING("50515253", nodeLabel(n).c_str());
}

void test_node_details() {
    NodeRecord n = brusselsRepeater();
    Here station{true, 50.8357, 4.3367};
    auto lines = nodeDetails(n, 1791575300, station, false);
    TEST_ASSERT_EQUAL_size_t(6, lines.size());
    TEST_ASSERT_EQUAL_STRING("Brussels R1", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Repeater, key 5051525354555657...", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("Heard 5 min ago, through 2 repeaters", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("-97 dBm, SNR 6.5 dB", lines[3].c_str());
    TEST_ASSERT_TRUE(lines[5].find("1.7 km away, NE") == 0);  // the Grand-Place is north-east of the station

    auto noFix = nodeDetails(n, 1791575300, Here{}, false);
    TEST_ASSERT_EQUAL_STRING("Distance: waiting for a GNSS position", noFix.back().c_str());
    n.hasLocation = false;
    n.hops = 0;
    auto none = nodeDetails(n, 1791575300, station, false);
    TEST_ASSERT_EQUAL_STRING("Heard 5 min ago, directly", none[2].c_str());
    TEST_ASSERT_EQUAL_STRING("It doesn't say where it is", none.back().c_str());
}

void test_channel_input() {
    ChannelSpec c;
    std::string why;
    TEST_ASSERT_TRUE(parseChannelInput(" #brussels ", c, &why));
    TEST_ASSERT_EQUAL_STRING("#brussels", c.name.c_str());
    TEST_ASSERT_TRUE(parseChannelInput("Our club 00112233445566778899aabbccddeeff", c, &why));
    TEST_ASSERT_EQUAL_STRING("Our club", c.name.c_str());
    TEST_ASSERT_EQUAL_HEX8(0xff, c.secret[15]);
    TEST_ASSERT_FALSE(parseChannelInput("friends", c, &why));
    TEST_ASSERT_EQUAL_STRING("A private channel: its name, a space, then 32 hex digits", why.c_str());
    TEST_ASSERT_FALSE(parseChannelInput("friends 1234", c, &why));
    TEST_ASSERT_FALSE(parseChannelInput("", c, &why));
}

void test_channel_value() {
    ChannelSpec tag;
    hashtagChannel("#test", tag);
    TEST_ASSERT_EQUAL_STRING("public", channelValue(publicChannel(), 0).c_str());
    TEST_ASSERT_EQUAL_STRING("hashtag", channelValue(tag, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("3 new", channelValue(tag, 3).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ago);
    RUN_TEST(test_node_rows);
    RUN_TEST(test_node_details);
    RUN_TEST(test_channel_input);
    RUN_TEST(test_channel_value);
    return UNITY_END();
}
