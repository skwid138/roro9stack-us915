// Airtime: how long a packet is on the air, and the 10% an hour the device may use (M5, Q305).
#include <unity.h>

#include "airtime.h"
#include "radio_plan.h"

using namespace roro::lora;

void setUp() {}
void tearDown() {}

// The figures LoRaWAN's tables give for EU868 (preamble 8, CR 4/5, CRC, explicit header):
// a 13-byte frame takes 46.3 ms at SF7/125 kHz and 1155.1 ms at SF12/125 kHz (low data rate on).
void test_known_airtimes() {
    TEST_ASSERT_UINT32_WITHIN(1, 47, airtimeMs(13, 7, 125, 5, 8));
    TEST_ASSERT_UINT32_WITHIN(1, 1156, airtimeMs(13, 12, 125, 5, 8));
}

// MeshCore's preset: SF8, 62.5 kHz, CR 4/8, preamble 16. An advert of about 125 bytes is near a
// second and a quarter, a short channel message under a second.
void test_meshcore_airtimes() {
    RadioSettings m = meshSettings();
    uint32_t advert = airtimeMs(125, m.sf, m.bwKHz, m.cr, m.preamble);
    uint32_t message = airtimeMs(40, m.sf, m.bwKHz, m.cr, m.preamble);
    TEST_ASSERT_UINT32_WITHIN(60, 1200, advert);
    TEST_ASSERT_TRUE(message < 700 && message > 300);
    TEST_ASSERT_TRUE(airtimeMs(41, m.sf, m.bwKHz, m.cr, m.preamble) >= message);
}

void test_the_cap_is_ten_percent() {
    TEST_ASSERT_EQUAL(100, MESH_AIRTIME_CAP_PERMILLE);
    TEST_ASSERT_EQUAL_UINT32(360000, kAirtimeBudgetMs);  // 360 s an hour
    TEST_ASSERT_EQUAL_FLOAT(9.0f, airtimeFactor());      // MeshCore: wait 9 T after sending for T
}

void test_budget_fills_and_refuses() {
    AirtimeBudget b(10000);  // 10 s an hour, to keep the numbers small
    uint32_t t = 5 * 3600000u;
    TEST_ASSERT_TRUE(b.fits(t, 10000));
    b.record(t, 6000);
    TEST_ASSERT_EQUAL_UINT32(6000, b.usedMs(t));
    TEST_ASSERT_TRUE(b.fits(t, 4000));
    TEST_ASSERT_FALSE(b.fits(t, 4001));
    b.record(t + 30 * 60000, 4000);  // half an hour later
    TEST_ASSERT_EQUAL_UINT32(10000, b.usedMs(t + 30 * 60000));
    TEST_ASSERT_FALSE(b.fits(t + 30 * 60000, 1));
}

void test_budget_frees_after_an_hour() {
    AirtimeBudget b(10000);
    uint32_t t = 7 * 3600000u + 15000;  // 15 s into a minute
    b.record(t, 10000);
    TEST_ASSERT_FALSE(b.fits(t + 59 * 60000, 1));  // still within the hour
    TEST_ASSERT_TRUE(b.fits(t + 60 * 60000, 10000));  // the minute it was in has left the hour
    uint32_t wait = b.waitMs(t, 1);
    TEST_ASSERT_EQUAL_UINT32(60 * 60000 - 15000, wait);  // never sooner than an hour after the minute began
    TEST_ASSERT_TRUE(b.fits(t + wait, 1));
}

void test_wait_for_part_of_the_budget() {
    AirtimeBudget b(10000);
    uint32_t t = 3600000u;  // a minute boundary
    b.record(t, 4000);
    b.record(t + 10 * 60000, 6000);
    TEST_ASSERT_EQUAL_UINT32(0, b.waitMs(t + 10 * 60000, 0));
    // 3 s more must wait for the first 4 s to leave: 60 minutes after the first minute began.
    TEST_ASSERT_EQUAL_UINT32(50 * 60000, b.waitMs(t + 10 * 60000, 3000));
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, b.waitMs(t, 10001));  // more than the whole budget: never
}

// Just after boot (found on the device): the hour before "now" reaches back past zero. Airtime used a
// minute ago must still count for the rest of the hour, not leave as soon as a minute goes by.
void test_wait_just_after_boot() {
    AirtimeBudget b(3600);
    uint32_t t = 50000;  // 50 s after boot
    for (int i = 0; i < 6; ++i, t += 2500) b.record(t, 590);  // into the second minute
    TEST_ASSERT_EQUAL_UINT32(3540, b.usedMs(t));
    TEST_ASSERT_FALSE(b.fits(t, 590));
    uint32_t wait = b.waitMs(t, 590);
    TEST_ASSERT_TRUE(wait > 58 * 60000);  // the first minute's sends leave the hour 60 minutes after it began
    TEST_ASSERT_FALSE(b.fits(t + 30 * 60000, 590));
    TEST_ASSERT_TRUE(b.fits(t + wait, 590));
}

void test_budget_across_the_millis_wrap() {
    AirtimeBudget b(10000);
    uint32_t t = 0xFFFFFFFFu - 30000;  // 30 s before millis() wraps, after 49.7 days
    b.record(t, 8000);
    TEST_ASSERT_FALSE(b.fits(t + 60000, 3000));  // a minute later, past the wrap
    TEST_ASSERT_EQUAL_UINT32(8000, b.usedMs(t + 60000));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_known_airtimes);
    RUN_TEST(test_meshcore_airtimes);
    RUN_TEST(test_the_cap_is_ten_percent);
    RUN_TEST(test_budget_fills_and_refuses);
    RUN_TEST(test_budget_frees_after_an_hour);
    RUN_TEST(test_wait_for_part_of_the_budget);
    RUN_TEST(test_budget_across_the_millis_wrap);
    RUN_TEST(test_wait_just_after_boot);
    return UNITY_END();
}
