// The device's CLI (lib/companion/src/cli.h, M7 Q428, Q430, Q431): upstream's handleCommand parsing and
// reply strings at our pin (lib/companion/PROTOCOL.md), the read-only set for an allowed node, the owner's
// few changes, and everything else refused.
#include <unity.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "cli.h"

using namespace roro::companion;

void setUp() {}
void tearDown() {}

namespace {

// Made-up values throughout.
struct FakeDevice : CliDevice {
    std::string name = "roro";
    CliRadio radioNow{869618, 62500, 8, 8};
    int tx = 22;
    CliStatus facts;
    std::string nameError, zoneError;
    std::vector<std::string> namesSet, zonesSet;
    int offsetMinutes = 60;

    FakeDevice() {
        facts.upSeconds = 3 * 3600 + 12 * 60 + 5;
        facts.batteryPercent = 87;
        facts.batteryMv = 4012;
        facts.sending = true;
        facts.airtimeUsedMs = 14400;  // 4% of 360 s
        facts.airtimeShareMs = 360000;
    }
    std::string version() override { return "v0.36.0"; }
    std::string buildDate() override { return "25 Nov 2026"; }
    std::string board() override { return "M5Stack Cardputer ADV (roro9stack)"; }
    std::string meshName() override { return name; }
    CliRadio radio() override { return radioNow; }
    int txPowerDbm() override { return tx; }
    CliStatus status() override { return facts; }
    std::string setMeshName(std::string_view n) override {
        namesSet.emplace_back(n);
        if (nameError.empty()) name = n;
        return nameError;
    }
    int utcOffsetMinutes() override { return offsetMinutes; }
    std::string setTimeZone(std::string_view rule) override {
        zonesSet.emplace_back(rule);
        return zoneError;
    }
};

std::string run(const char* command, CliCaller caller = CliCaller::Node) {
    FakeDevice d;
    return runCli(command, caller, d).text;
}

void bothSay(const char* command, const char* expected) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expected, run(command, CliCaller::Node).c_str(), command);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expected, run(command, CliCaller::Owner).c_str(), command);
}

}  // namespace

// --- The read-only set: the same for a node and for the owner (Q428) ---

void test_ver_is_upstreams_form_with_our_version() { bothSay("ver", "v0.36.0 (Build: 25 Nov 2026)"); }

void test_board() { bothSay("board", "M5Stack Cardputer ADV (roro9stack)"); }

void test_get_name() { bothSay("get name", "> roro"); }

// The numbers as upstream's CommonRadioPrefs writes them: the frequency by StrHelper::ftoa from a float
// (seven digits, the float's own), the bandwidth by ftoa3.
void test_get_radio_as_upstream_formats_it() { bothSay("get radio", "> 869.6179809,62.5,8,8"); }

void test_get_radio_whole_numbers() {
    FakeDevice d;
    d.radioNow = {433000, 125000, 12, 5};
    TEST_ASSERT_EQUAL_STRING("> 433.0,125,12,5", runCli("get radio", CliCaller::Node, d).text.c_str());
    d.radioNow = {869525, 250000, 11, 5};
    TEST_ASSERT_EQUAL_STRING("> 869.5250244,250,11,5", runCli("get radio", CliCaller::Node, d).text.c_str());
}

void test_get_freq() { bothSay("get freq", "> 869.6179809"); }

void test_get_tx_and_anything_after_a_space() {
    bothSay("get tx", "> 22");
    bothSay("get tx please", "> 22");
    FakeDevice d;
    d.tx = -3;
    TEST_ASSERT_EQUAL_STRING("> -3", runCli("get tx", CliCaller::Node, d).text.c_str());
}

void test_get_tx_is_not_a_prefix_of_other_words() { bothSay("get txx", "Unknown command"); }

// --- status (Q430) ---

void test_status_one_line_in_plain_words() {
    bothSay("status", "> roro9stack v0.36.0, up 3h12m, battery 87%, sending, airtime 4% of the hour's share");
}

void test_status_uptime_forms() {
    FakeDevice d;
    d.facts.upSeconds = 45;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", up 45s,"));
    d.facts.upSeconds = 12 * 60 + 59;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", up 12m,"));
    d.facts.upSeconds = 3600;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", up 1h0m,"));
    d.facts.upSeconds = 2 * 86400 + 3 * 3600 + 59 * 60;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", up 2d3h,"));
}

void test_status_battery_in_millivolts_without_a_percent() {
    FakeDevice d;
    d.facts.batteryPercent = -1;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", battery 4012 mV,"));
    d.facts.batteryMv = 0;
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), ", battery unknown,"));
}

void test_status_listening_and_airtime() {
    FakeDevice d;
    d.facts.sending = false;
    d.facts.airtimeUsedMs = 0;
    TEST_ASSERT_EQUAL_STRING("> roro9stack v0.36.0, up 3h12m, battery 87%, listening, airtime 0% of the hour's share",
                             runCli("status", CliCaller::Node, d).text.c_str());
    d.facts.airtimeUsedMs = 359999;  // truncated: not yet all of it
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), "airtime 99% of"));
    d.facts.airtimeShareMs = 0;  // no share known: nothing to divide by
    TEST_ASSERT_NOT_NULL(strstr(runCli("status", CliCaller::Node, d).text.c_str(), "airtime 0% of"));
}

// --- The owner's set (Q431) ---

void test_owner_sets_the_name_by_the_devices_rules() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set name Fennec", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL(1, d.namesSet.size());
    TEST_ASSERT_EQUAL_STRING("Fennec", d.namesSet[0].c_str());
    d.nameError = "Error, bad chars";
    TEST_ASSERT_EQUAL_STRING("Error, bad chars", runCli("set name a\x01", CliCaller::Owner, d).text.c_str());
}

void test_a_node_may_not_set_the_name() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("Not allowed here", runCli("set name Fennec", CliCaller::Node, d).text.c_str());
    TEST_ASSERT_EQUAL(0, d.namesSet.size());
}

void test_get_tz_offset_in_whole_hours() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("> 1", runCli("get tz.offset", CliCaller::Owner, d).text.c_str());
    d.offsetMinutes = -300;
    TEST_ASSERT_EQUAL_STRING("> -5", runCli("get tz.offset", CliCaller::Owner, d).text.c_str());
    d.offsetMinutes = 330;  // half an hour off: upstream's field is whole hours
    TEST_ASSERT_EQUAL_STRING("> 5", runCli("get tz.offset", CliCaller::Owner, d).text.c_str());
    d.offsetMinutes = -210;
    TEST_ASSERT_EQUAL_STRING("> -3", runCli("get tz.offset", CliCaller::Owner, d).text.c_str());
}

void test_set_tz_offset_keeps_a_zone_already_that_far_off() {
    FakeDevice d;  // one hour east now, as a summer-time zone may be
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset 1", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL(0, d.zonesSet.size());
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset +1", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL(0, d.zonesSet.size());
}

void test_set_tz_offset_sets_a_fixed_zone_otherwise() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset 3", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset -5", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset 14", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL_STRING("OK", runCli("set tz.offset -12", CliCaller::Owner, d).text.c_str());
    TEST_ASSERT_EQUAL(4, d.zonesSet.size());
    TEST_ASSERT_EQUAL_STRING("<+03>-3", d.zonesSet[0].c_str());
    TEST_ASSERT_EQUAL_STRING("<-05>5", d.zonesSet[1].c_str());
    TEST_ASSERT_EQUAL_STRING("<+14>-14", d.zonesSet[2].c_str());
    TEST_ASSERT_EQUAL_STRING("<-12>12", d.zonesSet[3].c_str());
}

void test_set_tz_offset_out_of_range_or_not_a_number() {
    FakeDevice d;
    const char* bad[] = {"set tz.offset 15", "set tz.offset -13", "set tz.offset abc", "set tz.offset ",
                         "set tz.offset 2x", "set tz.offset 1.5", "set tz.offset 99999999999"};
    for (const char* c : bad)
        TEST_ASSERT_EQUAL_STRING_MESSAGE("Error, must be from -12 to +14", runCli(c, CliCaller::Owner, d).text.c_str(),
                                         c);
    TEST_ASSERT_EQUAL(0, d.zonesSet.size());
}

void test_set_tz_offset_the_devices_refusal() {
    FakeDevice d;
    d.zoneError = "Error, not saved";
    TEST_ASSERT_EQUAL_STRING("Error, not saved", runCli("set tz.offset 3", CliCaller::Owner, d).text.c_str());
}

void test_a_node_may_not_read_or_set_the_zone() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("Not allowed here", runCli("get tz.offset", CliCaller::Node, d).text.c_str());
    TEST_ASSERT_EQUAL_STRING("Not allowed here", runCli("set tz.offset 3", CliCaller::Node, d).text.c_str());
    TEST_ASSERT_EQUAL(0, d.zonesSet.size());
}

void test_owner_reboots_after_the_reply() {
    FakeDevice d;
    CliReply r = runCli("reboot", CliCaller::Owner, d);
    TEST_ASSERT_EQUAL_STRING("OK - rebooting", r.text.c_str());
    TEST_ASSERT_TRUE(r.reboot);
}

void test_a_node_may_not_reboot() {
    FakeDevice d;
    CliReply r = runCli("reboot", CliCaller::Node, d);
    TEST_ASSERT_EQUAL_STRING("Not allowed here", r.text.c_str());
    TEST_ASSERT_FALSE(r.reboot);
}

void test_only_reboot_reboots() {
    FakeDevice d;
    TEST_ASSERT_FALSE(runCli("ver", CliCaller::Owner, d).reboot);
    TEST_ASSERT_FALSE(runCli("reboot now", CliCaller::Owner, d).reboot);
    TEST_ASSERT_FALSE(runCli("poweroff", CliCaller::Owner, d).reboot);
}

// --- What upstream knows and the device won't run (Q428, Q431) ---

void test_upstreams_other_commands_are_not_allowed_for_either_caller() {
    const char* refused[] = {
        "set radio 869.618,62.5,8,8", "set tx 10", "set pin 123456", "set af 1", "get af", "poweroff", "shutdown",
        "get dutycycle", "set dutycycle 10", "get int.thresh", "set int.thresh 5", "get cad", "set cad on",
        "get radio.rxgain", "set radio.rxgain on", "get rxdelay", "set rxdelay 0", "get agc.reset.interval",
        "set agc.reset.interval 4", "get path.hash.mode", "set path.hash.mode 1", "get multi.acks", "set multi.acks 1",
        "get txdelay", "set txdelay 1", "get direct.txdelay", "set direct.txdelay 1", "set wifi.ssid x",
        "set wifi.pwd x", "set wifi.clear", "set wifi.enabled 1", "get wifi.ssid", "get wifi.pwd", "get wifi.enabled",
        "get wifi.status", "get wifi.ip"};
    for (const char* c : refused) bothSay(c, "Not allowed here");
}

void test_the_owners_commands_are_not_allowed_for_a_node() {
    const char* refused[] = {"set name x", "get tz.offset", "set tz.offset 1", "reboot"};
    for (const char* c : refused) TEST_ASSERT_EQUAL_STRING_MESSAGE("Not allowed here", run(c).c_str(), c);
}

void test_anything_else_is_unknown() {
    const char* unknown[] = {"", "help", "foo", "verx", "ver ", "get status", "clock", "advert", "neighbors",
                             "set tx", "set name", "get", "Ver", "get radio ", "set tz.offset", "get wifi.pwd2",
                             "reboot now", "gps fix"};
    for (const char* c : unknown) bothSay(c, "Unknown command");
}

// --- Parsing: spaces, the prefix, the limits ---

void test_leading_spaces_are_skipped() {
    bothSay("   ver", "v0.36.0 (Build: 25 Nov 2026)");
    bothSay("  set tx 10", "Not allowed here");
    bothSay(" ", "Unknown command");
}

void test_prefix_is_copied_to_the_reply() {
    bothSay("a1|ver", "a1|v0.36.0 (Build: 25 Nov 2026)");
    bothSay("a1|get name", "a1|> roro");
    bothSay("zz|set tx 10", "zz|Not allowed here");
    bothSay("a1|foo", "a1|Unknown command");
    bothSay("  b2|board", "b2|M5Stack Cardputer ADV (roro9stack)");
    TEST_ASSERT_EQUAL_STRING("c3|OK", run("c3|set name Fennec", CliCaller::Owner).c_str());
    TEST_ASSERT_EQUAL_STRING("c3|Not allowed here", run("c3|set name Fennec", CliCaller::Node).c_str());
}

void test_prefix_needs_more_than_four_bytes() {
    bothSay("a1|v", "Unknown command");
    bothSay("a1|", "Unknown command");
}

void test_spaces_after_the_prefix_are_not_skipped() { bothSay("a1| ver", "a1|Unknown command"); }

void test_owner_reboot_with_a_prefix() {
    FakeDevice d;
    CliReply r = runCli("r1|reboot", CliCaller::Owner, d);
    TEST_ASSERT_EQUAL_STRING("r1|OK - rebooting", r.text.c_str());
    TEST_ASSERT_TRUE(r.reboot);
}

void test_text_ends_at_a_nul_as_upstreams_c_string() {
    FakeDevice d;
    TEST_ASSERT_EQUAL_STRING("v0.36.0 (Build: 25 Nov 2026)",
                             runCli(std::string_view("ver\0junk", 8), CliCaller::Node, d).text.c_str());
}

void test_reply_is_cut_at_the_limit() {
    FakeDevice d;
    d.name = std::string(300, 'n');
    std::string r = runCli("get name", CliCaller::Node, d).text;
    TEST_ASSERT_EQUAL(kMaxCliReply, r.size());
    r = runCli("a1|get name", CliCaller::Node, d).text;
    TEST_ASSERT_EQUAL(kMaxCliReply, r.size());
    TEST_ASSERT_EQUAL_STRING("a1|> nnn", r.substr(0, 8).c_str());
}

void test_reply_is_never_cut_inside_a_character() {
    FakeDevice d;
    // "> " then two-byte characters: the limit falls in the middle of one (2 + 2k is never 165).
    d.name.clear();
    for (int i = 0; i < 100; ++i) d.name += "\xc3\xa9";
    std::string r = runCli("get name", CliCaller::Node, d).text;
    TEST_ASSERT_EQUAL(kMaxCliReply - 1, r.size());
    TEST_ASSERT_EQUAL_HEX8(0xa9, static_cast<uint8_t>(r.back()));
    // Four-byte ones.
    d.name.clear();
    for (int i = 0; i < 50; ++i) d.name += "\xf0\x9f\x93\xa1";
    r = runCli("get name", CliCaller::Node, d).text;
    TEST_ASSERT_EQUAL(2 + 40 * 4, r.size());
}

void test_a_short_reply_is_left_whole() {
    FakeDevice d;
    d.name = "caf\xc3\xa9";
    TEST_ASSERT_EQUAL_STRING("> caf\xc3\xa9", runCli("get name", CliCaller::Node, d).text.c_str());
}

// --- The zone rule ---

void test_fixed_zone_rule_inverts_the_sign_for_posix() {
    TEST_ASSERT_EQUAL_STRING("<+03>-3", fixedZoneRule(3).c_str());
    TEST_ASSERT_EQUAL_STRING("<-05>5", fixedZoneRule(-5).c_str());
    TEST_ASSERT_EQUAL_STRING("<+00>0", fixedZoneRule(0).c_str());
    TEST_ASSERT_EQUAL_STRING("<+14>-14", fixedZoneRule(14).c_str());
    TEST_ASSERT_EQUAL_STRING("<-12>12", fixedZoneRule(-12).c_str());
    TEST_ASSERT_EQUAL_STRING("<+10>-10", fixedZoneRule(10).c_str());
}

// The rule is read by the C library as meant: a zone 3 hours east has local noon at 09:00 UTC.
void test_fixed_zone_rule_as_the_c_library_reads_it() {
    setenv("TZ", fixedZoneRule(3).c_str(), 1);
    tzset();
    time_t t = 1763000000 - 1763000000 % 86400 + 9 * 3600;  // 09:00 UTC
    struct tm local;
    localtime_r(&t, &local);
    TEST_ASSERT_EQUAL(12, local.tm_hour);
    TEST_ASSERT_EQUAL(3 * 3600, local.tm_gmtoff);
    setenv("TZ", fixedZoneRule(-5).c_str(), 1);
    tzset();
    localtime_r(&t, &local);
    TEST_ASSERT_EQUAL(4, local.tm_hour);
    setenv("TZ", "UTC0", 1);
    tzset();
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ver_is_upstreams_form_with_our_version);
    RUN_TEST(test_board);
    RUN_TEST(test_get_name);
    RUN_TEST(test_get_radio_as_upstream_formats_it);
    RUN_TEST(test_get_radio_whole_numbers);
    RUN_TEST(test_get_freq);
    RUN_TEST(test_get_tx_and_anything_after_a_space);
    RUN_TEST(test_get_tx_is_not_a_prefix_of_other_words);
    RUN_TEST(test_status_one_line_in_plain_words);
    RUN_TEST(test_status_uptime_forms);
    RUN_TEST(test_status_battery_in_millivolts_without_a_percent);
    RUN_TEST(test_status_listening_and_airtime);
    RUN_TEST(test_owner_sets_the_name_by_the_devices_rules);
    RUN_TEST(test_a_node_may_not_set_the_name);
    RUN_TEST(test_get_tz_offset_in_whole_hours);
    RUN_TEST(test_set_tz_offset_keeps_a_zone_already_that_far_off);
    RUN_TEST(test_set_tz_offset_sets_a_fixed_zone_otherwise);
    RUN_TEST(test_set_tz_offset_out_of_range_or_not_a_number);
    RUN_TEST(test_set_tz_offset_the_devices_refusal);
    RUN_TEST(test_a_node_may_not_read_or_set_the_zone);
    RUN_TEST(test_owner_reboots_after_the_reply);
    RUN_TEST(test_a_node_may_not_reboot);
    RUN_TEST(test_only_reboot_reboots);
    RUN_TEST(test_upstreams_other_commands_are_not_allowed_for_either_caller);
    RUN_TEST(test_the_owners_commands_are_not_allowed_for_a_node);
    RUN_TEST(test_anything_else_is_unknown);
    RUN_TEST(test_leading_spaces_are_skipped);
    RUN_TEST(test_prefix_is_copied_to_the_reply);
    RUN_TEST(test_prefix_needs_more_than_four_bytes);
    RUN_TEST(test_spaces_after_the_prefix_are_not_skipped);
    RUN_TEST(test_owner_reboot_with_a_prefix);
    RUN_TEST(test_text_ends_at_a_nul_as_upstreams_c_string);
    RUN_TEST(test_reply_is_cut_at_the_limit);
    RUN_TEST(test_reply_is_never_cut_inside_a_character);
    RUN_TEST(test_a_short_reply_is_left_whole);
    RUN_TEST(test_fixed_zone_rule_inverts_the_sign_for_posix);
    RUN_TEST(test_fixed_zone_rule_as_the_c_library_reads_it);
    return UNITY_END();
}
