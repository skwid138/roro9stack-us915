#include <unity.h>

#include <map>
#include <string>

#include "update_ledger.h"

using namespace roro;
using namespace roro::release;

void setUp() {}
void tearDown() {}

// NVS, as a map.
class MapStore : public KeyValueStore {
   public:
    std::map<std::string, int32_t> ints;
    std::map<std::string, std::string> strings;
    bool getInt(const char* k, int32_t& out) override {
        auto i = ints.find(k);
        if (i == ints.end()) return false;
        out = i->second;
        return true;
    }
    bool getString(const char* k, std::string& out) override {
        auto i = strings.find(k);
        if (i == strings.end()) return false;
        out = i->second;
        return true;
    }
    void putInt(const char* k, int32_t v) override { ints[k] = v; }
    void putString(const char* k, const std::string& v) override { strings[k] = v; }
    void remove(const char* k) override {
        ints.erase(k);
        strings.erase(k);
    }
};

// The keys a device already has keep their names: an update to this firmware reads what the one before wrote.
void test_the_keys_are_the_ones_devices_have() {
    MapStore s;
    UpdateLedger l(s);
    l.installed("v0.31.0", "v0.30.0", true);
    TEST_ASSERT_EQUAL_STRING("v0.31.0", s.strings["ota_pending"].c_str());
    TEST_ASSERT_EQUAL_STRING("v0.30.0", s.strings["ota_from"].c_str());
    TEST_ASSERT_EQUAL_STRING("v0.31.0", s.strings["ota_auto"].c_str());
    l.checkedOn(20415);
    TEST_ASSERT_EQUAL(20415, s.ints["rel_day"]);
    l.setFound("v0.31.0");
    TEST_ASSERT_EQUAL_STRING("v0.31.0", s.strings["rel_found"].c_str());
}

void test_an_update_that_runs_and_is_confirmed() {
    MapStore s;
    UpdateLedger l(s);
    l.installed("v0.31.0", "v0.30.0", false);
    TEST_ASSERT_FALSE(l.countBoot(true));  // its first boot, on Probation
    TEST_ASSERT_EQUAL_STRING("", l.takeRollback("v0.31.0").c_str());  // it's the one running
    TEST_ASSERT_EQUAL_STRING("v0.31.0 installed, from v0.30.0", l.confirmed("v0.31.0").c_str());
    TEST_ASSERT_EQUAL_STRING("", s.strings["ota_pending"].c_str());
    TEST_ASSERT_EQUAL(0, s.ints["ota_attempts"]);
}

void test_by_itself_is_said_once() {
    MapStore s;
    UpdateLedger l(s);
    l.installed("v0.31.0", "v0.30.0", true);
    TEST_ASSERT_EQUAL_STRING("v0.31.0 installed by itself, from v0.30.0", l.confirmed("v0.31.0").c_str());
    l.installed("v0.32.0", "v0.31.0", false);  // the next one, asked for
    TEST_ASSERT_EQUAL_STRING("v0.32.0 installed, from v0.31.0", l.confirmed("v0.32.0").c_str());
}

// Review #3: "by itself" was written when the install was asked for; one that then failed left it, and a
// later install of that version by hand was recorded as "by itself". It's written with the image now.
void test_a_failed_install_leaves_no_mark() {
    MapStore s;
    UpdateLedger l(s);
    // nothing written for an install that never got its image
    l.installed("v0.31.0", "v0.30.0", false);  // later, by hand
    TEST_ASSERT_EQUAL_STRING("v0.31.0 installed, from v0.30.0", l.confirmed("v0.31.0").c_str());
}

void test_a_rollback_is_found_at_the_next_start() {
    MapStore s;
    UpdateLedger l(s);
    l.installed("v0.31.0", "v0.30.0", true);
    // the bootloader went back to v0.30.0
    TEST_ASSERT_EQUAL_STRING("v0.31.0", l.takeRollback("v0.30.0").c_str());
    TEST_ASSERT_EQUAL_STRING("v0.31.0", l.failed().c_str());
    TEST_ASSERT_EQUAL_STRING("", s.strings["ota_pending"].c_str());
    TEST_ASSERT_EQUAL_STRING("", s.strings["ota_auto"].c_str());
    TEST_ASSERT_EQUAL_STRING("", l.takeRollback("v0.30.0").c_str());  // said once
}

void test_a_second_boot_on_probation_rolls_back() {
    MapStore s;
    UpdateLedger l(s);
    TEST_ASSERT_FALSE(l.countBoot(true));   // first start of the new image
    TEST_ASSERT_TRUE(l.countBoot(true));    // it died before confirming: back
    TEST_ASSERT_EQUAL(0, s.ints["ota_attempts"]);
    TEST_ASSERT_FALSE(l.countBoot(false));  // a confirmed image counts nothing
    TEST_ASSERT_EQUAL(0, s.ints["ota_attempts"]);
}

void test_the_daily_check() {
    MapStore s;
    UpdateLedger l(s);
    TEST_ASSERT_EQUAL(0, l.lastCheckDay());
    TEST_ASSERT_EQUAL_STRING("", l.found().c_str());
    l.checkedOn(20415);
    l.setFound("v0.31.0");
    TEST_ASSERT_EQUAL(20415, l.lastCheckDay());
    TEST_ASSERT_EQUAL_STRING("v0.31.0", l.found().c_str());
    l.forgetToday();
    TEST_ASSERT_EQUAL(0, l.lastCheckDay());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_keys_are_the_ones_devices_have);
    RUN_TEST(test_an_update_that_runs_and_is_confirmed);
    RUN_TEST(test_by_itself_is_said_once);
    RUN_TEST(test_a_failed_install_leaves_no_mark);
    RUN_TEST(test_a_rollback_is_found_at_the_next_start);
    RUN_TEST(test_a_second_boot_on_probation_rolls_back);
    RUN_TEST(test_the_daily_check);
    return UNITY_END();
}
