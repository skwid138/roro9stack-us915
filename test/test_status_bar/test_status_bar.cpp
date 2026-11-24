#include <unity.h>

#include <string>

#include "status_bar.h"

using namespace roro;
using namespace roro::status;

void setUp() {}
void tearDown() {}

static int small(const std::string& t) { return static_cast<int>(t.size()) * 5; }  // fonts::small: 5 px a character

static StatusInfo everything() {
    StatusInfo s;
    s.title = "Settings";
    s.clock = "18:42";
    s.unread = 3;
    s.batteryPercent = 85;
    s.sdPresent = true;
    s.wifi = StatusInfo::Wifi::Connected;
    s.wifiBars = 3;
    s.ble = StatusInfo::Ble::Connected;
    s.vpn = StatusInfo::Vpn::Up;
    s.ssh = true;
    s.debug = StatusInfo::Debug::Client;
    s.tracking = true;
    s.capturing = true;
    s.meshUnread = true;
    s.radio = StatusInfo::Radio::Listening;
    s.gnss = StatusInfo::Gnss::ThreeD;
    s.gnssSatellites = 9;
    s.compose = '\'';
    s.muted = true;
    return s;
}

void test_every_field_counts() {
    StatusInfo a, b;
    TEST_ASSERT_TRUE(a == b);
    b.meshUnread = true;  // the last field added by hand to the old ==; now nothing is
    TEST_ASSERT_FALSE(a == b);
}

void test_the_numbers() {
    TEST_ASSERT_EQUAL(3, wifiBars(-50));
    TEST_ASSERT_EQUAL(3, wifiBars(-60));
    TEST_ASSERT_EQUAL(2, wifiBars(-61));
    TEST_ASSERT_EQUAL(1, wifiBars(-80));
    TEST_ASSERT_EQUAL(0, wifiBars(-81));
    TEST_ASSERT_FALSE(packetFlash(0, 100));  // no packet yet
    TEST_ASSERT_TRUE(packetFlash(1000, 1399));
    TEST_ASSERT_FALSE(packetFlash(1000, 1400));
}

void test_a_quiet_bar_keeps_everything() {
    StatusInfo s;
    s.title = "Launcher";
    s.clock = "18:42";
    s.batteryPercent = 85;
    s.sdPresent = true;
    auto m = marks(s);
    Layout l = layout(m, 240, small);
    TEST_ASSERT_EQUAL(m.size(), l.marks.size());
    TEST_ASSERT_EQUAL_STRING("18:42", l.marks[0].mark.text.c_str());  // the clock at the right edge
    TEST_ASSERT_EQUAL(240 - kEdge, l.marks[0].right);
    TEST_ASSERT_TRUE(l.titleWidth > 100);
}

// Everything on came to 262 px of 237: the name vanished, the marks ran on (review #6).
void test_everything_on_fits_and_keeps_a_name() {
    Layout l = layout(marks(everything()), 240, small);
    TEST_ASSERT_TRUE(l.titleWidth >= kMinTitle);
    // What gave way is what is merely on: the card, then the console.
    for (const Placed& p : l.marks) {
        TEST_ASSERT_NOT_EQUAL_MESSAGE(0, p.mark.text.compare("SD"), "SD should give way first");
    }
    bool clock = false, rec = false, compose = false;
    for (const Placed& p : l.marks) {
        clock |= p.mark.text == "18:42";
        rec |= p.mark.text == "REC";
        compose |= p.mark.text.rfind("opt", 0) == 0;
    }
    TEST_ASSERT_TRUE(clock);
    TEST_ASSERT_TRUE(rec);
    TEST_ASSERT_TRUE(compose);
}

void test_a_full_card_is_kept_longer() {
    StatusInfo s = everything();
    s.sdLevel = 90;  // a warning, not just "on"
    bool sd = false;
    for (const Placed& p : layout(marks(s), 240, small).marks) sd |= p.mark.text == "SD";
    TEST_ASSERT_TRUE(sd);
}

void test_the_dot_goes_with_the_radio() {
    StatusInfo s;
    s.meshUnread = true;  // no radio: no dot
    for (const Mark& k : marks(s)) TEST_ASSERT_NOT_EQUAL((int)Shape::Dot, (int)k.shape);
}

// The Player: PLAY while it plays, kept long; PAUS while paused, given way sooner.
void test_the_player_shows_play_or_paus() {
    StatusInfo s;
    s.player = StatusInfo::Player::Playing;
    std::string seen;
    for (const Mark& k : marks(s)) seen += k.text + " ";
    TEST_ASSERT_NOT_EQUAL(std::string::npos, seen.find("PLAY"));
    s.player = StatusInfo::Player::Paused;
    seen.clear();
    for (const Mark& k : marks(s)) seen += k.text + " ";
    TEST_ASSERT_NOT_EQUAL(std::string::npos, seen.find("PAUS"));
    TEST_ASSERT_EQUAL(std::string::npos, seen.find("PLAY"));
}

// Notifications not seen yet: N and how many, giving way after the recordings and before the SD card.
void test_unseen_notifications_show_with_their_count() {
    StatusInfo s;
    std::string seen;
    for (const Mark& k : marks(s)) seen += k.text + " ";
    TEST_ASSERT_EQUAL(std::string::npos, seen.find("N"));
    s.notifications = 3;
    s.tracking = true;
    s.sdPresent = true;
    int n = -1, rec = -1, sd = -1;
    for (const Mark& k : marks(s)) {
        if (k.text == "N3") n = k.priority;
        if (k.text == "REC") rec = k.priority;
        if (k.text == "SD") sd = k.priority;
    }
    TEST_ASSERT_TRUE(n >= 0);
    TEST_ASSERT_TRUE(n < rec);
    TEST_ASSERT_TRUE(n > sd);
}

void test_muted_shows_when_nothing_else_is_on() {
    StatusInfo s;
    s.muted = true;
    bool mute = false;
    for (const Placed& p : layout(marks(s), 240, small).marks) mute |= p.mark.text == "MUTE";
    TEST_ASSERT_TRUE(mute);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_field_counts);
    RUN_TEST(test_the_numbers);
    RUN_TEST(test_muted_shows_when_nothing_else_is_on);
    RUN_TEST(test_the_player_shows_play_or_paus);
    RUN_TEST(test_unseen_notifications_show_with_their_count);
    RUN_TEST(test_a_quiet_bar_keeps_everything);
    RUN_TEST(test_everything_on_fits_and_keeps_a_name);
    RUN_TEST(test_a_full_card_is_kept_longer);
    RUN_TEST(test_the_dot_goes_with_the_radio);
    return UNITY_END();
}
